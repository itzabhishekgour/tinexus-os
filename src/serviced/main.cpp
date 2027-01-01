// SPDX-License-Identifier: GPL-2.0-or-later
// tinexus-serviced — Tinexus Platform Session Watchdog
//
// ARCHITECTURAL NOTE (arch-pivot-v2):
// tinexus-serviced is NO LONGER PID 1. It now runs as a standard systemd
// service under tinexus-session.target. All former PID-1 responsibilities
// have been migrated to native systemd units in data/systemd/:
//
//   Former responsibility              → Handled by
//   ─────────────────────────────────────────────────────────────────
//   mount /proc /sys /dev /run /tmp    → systemd (native, always)
//   systemd-udevd coldplug trigger     → systemd-udev.service
//   udevadm settle                     → systemd-udev-settle.service
//   modprobe Wi-Fi/audio/network       → systemd-udevd MODALIAS rules
//   rfkill unblock all                 → /etc/udev/rules.d/70-tinexus-rfkill.rules
//   insmod + ip link + udhcpc          → NetworkManager / systemd-networkd
//   serial console getty               → getty@ttyS0.service
//   GraphicsProbe env export           → tinexus-hardware-env.service (oneshot)
//   tinexus-splash fork/exec           → tinexus-splash.service
//   dbus-daemon supervision            → dbus.service (system)
//   PID-1 UID panic check              → not needed — systemd ensures user exists
//
// What serviced still owns (Tinexus-specific, not generic init):
//   - HeartbeatWatchdog: monitors tinexus-comp / tinexus-shell for liveness
//   - RuntimeControlSocket: tinexusctl command interface
//   - IpcdClient: connection to tinexus-ipcd for platform IPC bus
//   - LogindMimic: org.freedesktop.login1 D-Bus shim (PowerOff/Reboot/Suspend)
//   - restore_hardware_state(): brightness + ALSA volume from hardware.toml
//   - AppImage sweep: stale appimage_extract_* directory cleanup on session start

#include "common/logger.hpp"
#include "common/version.hpp"
#include "serviced/daemon_spec.hpp"
#include "serviced/dep_graph.hpp"
#include "serviced/process_manager.hpp"
#include "serviced/runtime_socket.hpp"
#include "serviced/heartbeat_watchdog.hpp"
#include "serviced/ipcd_client.hpp"
#include "serviced/logind_mimic.hpp"
#include "serviced/power_profile_service.hpp"
#include "common/HardwareConfig.hpp"
#include "common/AudioUtils.hpp"
#include "common/BacklightUtils.hpp"
#include "common/RuntimePaths.hpp"
#include <iostream>
#include <fstream>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <chrono>
#include <thread>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pwd.h>
#include <vector>
#include <filesystem>

namespace {
int g_sig_pipe[2]{-1, -1};
volatile sig_atomic_t g_sigchld_pending{0};
volatile sig_atomic_t g_shutdown_requested{0};

// ── AppImage Cleanup Sweep ────────────────────────────────────────────────
// If a previous session was SIGKILLed, AppImage extraction dirs may linger.
// Sweep on session start to prevent OOM accumulation across reboots.
void sweep_stale_appimage_dirs() {
    std::string user_run = tinexus::common::RuntimePaths::get_user_runtime_dir();
    if (user_run.empty() || !std::filesystem::exists(user_run)) return;
    try {
        for (const auto& entry : std::filesystem::directory_iterator(user_run)) {
            if (entry.is_directory() &&
                entry.path().filename().string().starts_with("appimage_extract_")) {
                tinexus::log::warn("Sweeping stale AppImage extract dir: {}",
                                   entry.path().string());
                std::filesystem::remove_all(entry.path());
            }
        }
    } catch (const std::exception& e) {
        tinexus::log::error("AppImage sweep error at {}: {}", user_run, e.what());
    }
}

// Bounded non-shell subprocess helper (fork/execv + SIGKILL on timeout)
// so a hung hardware tool cannot block pm.start_all_services().
bool run_command_with_timeout(const std::vector<const char*>& candidates,
                              const std::vector<const char*>& args,
                              int timeout_ms) {
    const char* resolved_bin = nullptr;
    for (const char* cand : candidates) {
        if (cand && ::access(cand, X_OK) == 0) {
            resolved_bin = cand;
            break;
        }
    }
    if (!resolved_bin) {
        return false;
    }

    std::vector<char*> c_args;
    c_args.reserve(args.size() + 2);
    c_args.push_back(const_cast<char*>(resolved_bin));
    for (const char* a : args) {
        c_args.push_back(const_cast<char*>(a));
    }
    c_args.push_back(nullptr);

    pid_t pid = ::fork();
    if (pid < 0) {
        tinexus::log::warn("fork() failed for {}: errno={}", resolved_bin, errno);
        return false;
    }
    if (pid == 0) {
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        ::execv(resolved_bin, c_args.data());
        _exit(127);
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        int status = 0;
        pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
        if (r < 0) {
            if (errno == EINTR) continue;
            // SIGCHLD signal_handler() may reap short-lived children via waitpid(-1, ..., WNOHANG).
            if (errno == ECHILD) return true;
            return false;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            tinexus::log::warn("{} timed out after {} ms (pid={}); sending SIGKILL",
                               resolved_bin, timeout_ms, pid);
            ::kill(pid, SIGKILL);
            const auto kill_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            while (std::chrono::steady_clock::now() < kill_deadline) {
                pid_t kr = ::waitpid(pid, &status, WNOHANG);
                if (kr == pid || (kr < 0 && errno == ECHILD)) break;
                if (kr < 0 && errno != EINTR) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// ── Hardware State Restore ────────────────────────────────────────────────
// Restore brightness and ALSA volume from hardware.toml.
// ALSA routing setup is kept here because it reads the persisted config
// and applies it once at session start — not a kernel-init concern.
void setup_default_audio_routing() {
    auto cards = tinexus::hardware::AudioUtils::get_sound_cards();
    for (int retry = 0; retry < 15 && cards.empty(); ++retry) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        cards = tinexus::hardware::AudioUtils::get_sound_cards();
    }

    if (cards.empty()) {
        tinexus::log::info("No sound cards detected — skipping ALSA routing.");
        return;
    }

    int card_id = tinexus::hardware::AudioUtils::detect_primary_card_id();
    tinexus::log::info("Configuring default ALSA sound routing to Card {}", card_id);

    if (::access("/etc/asound.conf", W_OK) == 0 ||
        (!std::filesystem::exists("/etc/asound.conf") && ::access("/etc", W_OK) == 0)) {
        std::ofstream ofs("/etc/asound.conf");
        if (ofs.is_open()) {
            ofs << "# Tinexus Universal Audio Configuration\n"
                << "defaults.pcm.card " << card_id << "\n"
                << "defaults.ctl.card " << card_id << "\n\n"
                << "# 1. Primary Default: Route ALSA applications through PipeWire-Pulse\n"
                << "pcm.!default {\n"
                << "    type pulse\n"
                << "    fallback \"tinexus_hw\"\n"
                << "    hint {\n"
                << "        show on\n"
                << "        description \"Default Audio Device (PipeWire-Pulse)\"\n"
                << "    }\n"
                << "}\n\n"
                << "ctl.!default {\n"
                << "    type pulse\n"
                << "    fallback \"tinexus_hw\"\n"
                << "}\n\n"
                << "# 2. Hardware Fallback: Direct ALSA with dmix multi-stream mixing\n"
                << "pcm.tinexus_hw {\n"
                << "    type plug\n"
                << "    slave.pcm \"dmix:" << card_id << ",0\"\n"
                << "}\n\n"
                << "ctl.tinexus_hw {\n"
                << "    type hw\n"
                << "    card " << card_id << "\n"
                << "}\n";
            ofs.close();
            tinexus::log::info("Generated /etc/asound.conf with pulse + dmix fallback for Card {}", card_id);
        }
    } else {
        tinexus::log::debug("/etc/asound.conf managed by root package; skipping non-root rewrite.");
    }

    // alsactl init — initialize hardware codecs (hard timeout so a hung driver cannot block boot)
    (void)run_command_with_timeout({"/usr/sbin/alsactl", "/sbin/alsactl"},
                                   {"init", "-q"},
                                   5000);

    std::string cid_str = std::to_string(card_id);
    for (const char* ctrl : {"Master", "Speaker", "Headphone", "PCM", "Front", "Line Out"}) {
        (void)run_command_with_timeout({"/usr/bin/amixer", "/bin/amixer"},
                                       {"-c", cid_str.c_str(), "sset", ctrl, "unmute", "-q"},
                                       2000);
        if (std::string(ctrl) != "Master") {
            (void)run_command_with_timeout({"/usr/bin/amixer", "/bin/amixer"},
                                           {"-c", cid_str.c_str(), "sset", ctrl, "100%", "unmute", "-q"},
                                           2000);
        }
    }
}

void restore_hardware_state() {
    tinexus::log::info("Restoring hardware configuration from hardware.toml...");
    setup_default_audio_routing();

    auto cfg = tinexus::hardware::HardwareConfig::load();

    // Brightness
    int b_pct = cfg.brightness;
    tinexus::hardware::BacklightUtils::set_brightness_percent(b_pct, /*persist=*/false, /*throttle=*/false);
    tinexus::log::info("Applied display brightness: {}%", b_pct);

    // Audio volume
    auto cards = tinexus::hardware::AudioUtils::get_sound_cards();
    if (!cards.empty()) {
        int v_pct = cfg.volume;
        bool is_muted = cfg.muted;
        int card_id = tinexus::hardware::AudioUtils::detect_primary_card_id();
        std::string card_str = std::to_string(card_id);
        std::string ctrl = tinexus::hardware::AudioUtils::detect_primary_control();
        tinexus::hardware::AudioUtils::set_volume_percent(v_pct, /*persist=*/false, /*throttle=*/false);

        const char* mute_arg = is_muted ? "mute" : "unmute";
        (void)run_command_with_timeout({"/usr/bin/amixer", "/bin/amixer"},
                                       {"-c", card_str.c_str(), "sset", ctrl.c_str(), mute_arg, "-q"},
                                       2000);
        tinexus::log::info("Applied audio volume: {}% on card {} (muted={})",
                           v_pct, card_id, is_muted);
    }
}

// ── Signal Handling ───────────────────────────────────────────────────────
// Strictly async-signal-safe: only set sig_atomic_t flags and wake the main
// loop via the non-blocking self-pipe.
void signal_handler(int signal) {
    const int saved_errno = errno;
    if (signal == SIGCHLD) {
        g_sigchld_pending = 1;
    } else if (signal == SIGTERM || signal == SIGINT) {
        g_shutdown_requested = 1;
    }
    if (g_sig_pipe[1] >= 0) {
        const unsigned char byte = static_cast<unsigned char>(signal);
        (void)::write(g_sig_pipe[1], &byte, 1);
    }
    errno = saved_errno;
}
} // namespace

int main(int argc, char** argv) {
    tinexus::log::set_component_name("tinexus-serviced");
    tinexus::log::info("Starting Tinexus Platform Watchdog v{} (systemd session service)...",
                       tinexus::VERSION_STRING);

    // ── Signal Handlers (self-pipe to main loop) ──────────────────────────
    if (::pipe2(g_sig_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        tinexus::log::error("FATAL: Failed to create signal self-pipe: {}", std::strerror(errno));
        return 1;
    }

    struct sigaction sa{};
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (::sigaction(SIGINT, &sa, nullptr) != 0 ||
        ::sigaction(SIGTERM, &sa, nullptr) != 0) {
        tinexus::log::error("FATAL: Failed to install SIGINT/SIGTERM handler: {}", std::strerror(errno));
        return 1;
    }
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    if (::sigaction(SIGCHLD, &sa, nullptr) != 0) {
        tinexus::log::error("FATAL: Failed to install SIGCHLD handler: {}", std::strerror(errno));
        return 1;
    }

    // Apply persisted display brightness immediately (<1ms) without delaying session launch
    {
        auto cfg = tinexus::hardware::HardwareConfig::load();
        tinexus::hardware::BacklightUtils::set_brightness_percent(cfg.brightness, /*persist=*/false, /*throttle=*/false);
    }

    tinexus::serviced::DependencyGraph graph;

    tinexus::serviced::DaemonSpec ipcd;
    ipcd.id         = "ipcd";
    ipcd.executable = "tinexus-ipcd";
    ipcd.critical   = true;
    graph.add_service(ipcd);

    tinexus::serviced::DaemonSpec session;
    session.id                = "session";
    session.executable        = "tinexus-session";
    session.hard_dependencies = {"ipcd"};
    session.critical          = true;
    graph.add_service(session);

    if (graph.has_cycle()) {
        tinexus::log::error("FATAL: Circular dependency detected in supervision tree!");
        return 1;
    }

    tinexus::serviced::ProcessManager pm(graph);

    tinexus::serviced::RuntimeControlSocket runtime_sock(pm);

    runtime_sock.set_signal_fd(g_sig_pipe[0], [&]() {
        unsigned char buf[64];
        while (::read(g_sig_pipe[0], buf, sizeof(buf)) > 0) {
        }

        if (g_shutdown_requested) {
            g_shutdown_requested = 0;
            pm.set_shutting_down(true);
            runtime_sock.stop();
            return;
        }

        if (g_sigchld_pending) {
            g_sigchld_pending = 0;
            int status = 0;
            pid_t pid = 0;
            while ((pid = ::waitpid(-1, &status, WNOHANG)) > 0) {
                int exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
                int term_sig  = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
                pm.handle_child_exit(pid, exit_code, term_sig);
            }
        }
    });

    if (!runtime_sock.start()) {
        tinexus::log::error("Failed to start Runtime Control Socket");
        return 1;
    }

    // ── LogindMimic ───────────────────────────────────────────────────────
    // Claim org.freedesktop.login1 on the system bus so that Tinexus UI
    // components can call PowerOff/Reboot/Suspend without real logind.
    // When systemd-logind is present (production), this service will fail
    // to claim the name — that is expected and non-fatal on systems with a
    // full systemd-logind. On the minimal Tinexus rootfs it provides the shim.
    if (::geteuid() == 0) {
        if (!tinexus::serviced::LogindMimic::instance().start()) {
            tinexus::log::warn("LogindMimic: Failed to claim org.freedesktop.login1 — "
                               "either logind is running (OK) or system bus is unavailable.");
        }
    } else {
        tinexus::log::info("LogindMimic: Running as non-root uid={}; leaving org.freedesktop.login1 to systemd-logind.",
                           ::geteuid());
    }

    tinexus::serviced::PowerProfileService::instance().start();

    sweep_stale_appimage_dirs();
    restore_hardware_state();

    tinexus::log::info("Platform Watchdog ready. Starting supervised session tree...");
    pm.start_all_services();

    tinexus::serviced::IpcdClient::instance().start();

    runtime_sock.run_accept_loop();
    tinexus::log::info("Stopping supervised services for clean shutdown...");
    pm.stop_all_services();
    tinexus::serviced::IpcdClient::instance().stop();
    tinexus::serviced::PowerProfileService::instance().stop();
    tinexus::serviced::LogindMimic::instance().stop();
    if (g_sig_pipe[0] >= 0) { ::close(g_sig_pipe[0]); g_sig_pipe[0] = -1; }
    if (g_sig_pipe[1] >= 0) { ::close(g_sig_pipe[1]); g_sig_pipe[1] = -1; }
    return 0;
}
