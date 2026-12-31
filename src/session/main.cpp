// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include "common/AppearanceUtils.hpp"
#include "common/AudioUtils.hpp"
#include "common/BacklightUtils.hpp"
#include "common/HardwareConfig.hpp"
#include "common/DBusNames.hpp"
#include "session/env_bootstrap.hpp"
#include "session/sleep_inhibitor.hpp"
#include "session/shutdown_inhibitor.hpp"
#include <array>
#include <iostream>
#include <fstream>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <csignal>
#include <filesystem>
#include <thread>
#include <chrono>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <libudev.h>
#include <systemd/sd-bus.h>
#include <systemd/sd-login.h>

using namespace tinexus;
namespace fs = std::filesystem;

struct ComponentState {
    std::string name;
    int restart_count{0};
    int backoff_ms{0};
    std::chrono::steady_clock::time_point last_crash;
};

static std::unordered_map<pid_t, ComponentState> g_managed_components;
static volatile sig_atomic_t g_shutdown_requested = 0;

static void session_signal_handler(int /*sig*/) {
    g_shutdown_requested = 1;
}

static pid_t launch_component(const std::string& name) {
    pid_t pid = fork();
    if (pid == 0) {
        const char* runtime_dir_env = std::getenv("XDG_RUNTIME_DIR");
        std::string fallback_runtime = "/run/user/" + std::to_string(::getuid());
        const char* runtime_dir = (runtime_dir_env && *runtime_dir_env) ? runtime_dir_env : fallback_runtime.c_str();
        const char* wayland_disp_env = std::getenv("WAYLAND_DISPLAY");
        const char* wayland_disp = (wayland_disp_env && *wayland_disp_env) ? wayland_disp_env : "wayland-0";

        setenv("WAYLAND_DISPLAY", wayland_disp, 1);
        setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
        setenv("QT_QPA_PLATFORM", "wayland", 1);
        setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);
        setenv("QT_QPA_PLATFORMTHEME", "qt5ct", 0);

        // Propagate Qt6 Wayland platform plugin and QML search paths
        setenv("QT_PLUGIN_PATH", "/usr/lib/x86_64-linux-gnu/qt6/plugins", 0);
        setenv("QML_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
        setenv("QML2_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);

        // Hardware GPU acceleration configuration based on active compositor renderer
        std::string rend_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/renderer";
        std::string active_renderer;
        if (fs::exists(rend_path)) {
            std::ifstream rf(rend_path);
            rf >> active_renderer;
        }
        if (active_renderer == "pixman") {
            setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
            setenv("QSG_RHI_BACKEND", "software", 1);
        } else {
            unsetenv("LIBGL_ALWAYS_SOFTWARE");
            setenv("QSG_RHI_BACKEND", "opengl", 1);
        }

        std::vector<std::string> search_paths = {
            "/usr/bin/tinexus-" + name,
            std::string(std::getenv("HOME") ? std::getenv("HOME") : "") + "/tinexus/build/debug/src/" + name + "/tinexus-" + name
        };
        
        for (const auto& path : search_paths) {
            if (fs::exists(path)) {
                if (name == "launcher") {
                    execl(path.c_str(), ("tinexus-" + name).c_str(), "--daemon", nullptr);
                } else {
                    execl(path.c_str(), ("tinexus-" + name).c_str(), nullptr);
                }
            }
        }
        
        // Fallback to PATH
        if (name == "launcher") {
            execlp(("tinexus-" + name).c_str(), ("tinexus-" + name).c_str(), "--daemon", nullptr);
        } else {
            execlp(("tinexus-" + name).c_str(), ("tinexus-" + name).c_str(), nullptr);
        }
        _exit(127);
    }
    log::info("[Session] Spawned component 'tinexus-{}' (PID={})", name, pid);
    
    // Default initialize or keep existing state
    bool found = false;
    for (auto& [p, state] : g_managed_components) {
        if (state.name == name) {
            ComponentState st = state;
            g_managed_components.erase(p);
            g_managed_components[pid] = st;
            found = true;
            break;
        }
    }
    if (!found) {
        g_managed_components[pid] = {name, 0, 0, {}};
    }
    return pid;
}

static bool wait_for_socket_ready(const fs::path& socket_path, int timeout_ms = 15000) {
    auto start = std::chrono::steady_clock::now();
    while (true) {
        if (fs::exists(socket_path)) {
            int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            if (fd >= 0) {
                struct sockaddr_un addr{};
                addr.sun_family = AF_UNIX;
                std::strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);
                if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                    ::close(fd);
                    return true;
                }
                ::close(fd);
            }
        }
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeout_ms) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

static bool is_user_systemd_unit_active(const char* unit_name) {
    if (!unit_name || !fs::exists("/usr/bin/systemctl")) return false;
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        execl("/usr/bin/systemctl", "systemctl", "--user", "is-active", "--quiet", unit_name, nullptr);
        _exit(127);
    }
    if (pid < 0) return false;
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool is_process_running_comm(const char* proc_name) {
    if (!proc_name) return false;
    const std::string_view target(proc_name);
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/proc", ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string fname = entry.path().filename().string();
        if (fname.empty() || !std::isdigit(static_cast<unsigned char>(fname[0]))) continue;
        std::ifstream comm(entry.path() / "comm");
        std::string line;
        if (std::getline(comm, line)) {
            if (line == target) return true;
            // Linux /proc/<pid>/comm truncates process names at 15 chars; verify cmdline basename
            if (target.size() > 15 && line == target.substr(0, 15)) {
                std::ifstream cmd(entry.path() / "cmdline");
                std::string arg0;
                if (std::getline(cmd, arg0, '\0')) {
                    auto base = fs::path(arg0).filename().string();
                    if (base == target) return true;
                }
            }
        }
    }
    return false;
}

static void load_compositor_env_vars(const fs::path& runtime_dir) {
    auto apply_file = [](const fs::path& env_file) {
        std::error_code ec;
        if (!fs::exists(env_file, ec)) return;
        std::ifstream in(env_file);
        if (!in.is_open()) return;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("WAYLAND_DISPLAY=", 0) == 0) {
                std::string val = line.substr(16);
                if (!val.empty()) setenv("WAYLAND_DISPLAY", val.c_str(), 1);
            } else if (line.rfind("DISPLAY=", 0) == 0) {
                std::string val = line.substr(8);
                if (!val.empty()) setenv("DISPLAY", val.c_str(), 1);
            }
        }
    };
    apply_file("/run/tinexus/hardware.env");
    apply_file(runtime_dir / "env");
}

static void load_system_proxy_env_vars() {
    const fs::path env_file("/etc/environment.d/95-tinexus-proxy.conf");
    struct stat st{};
    if (::lstat(env_file.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        return;
    }
    int fd = ::open(env_file.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    std::string content;
    char buf[1024];
    ssize_t n = 0;
    while ((n = ::read(fd, buf, sizeof(buf))) > 0) {
        if (content.size() + static_cast<size_t>(n) > 16384) {
            ::close(fd);
            return;
        }
        content.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);

    std::istringstream in(content);
    std::string line;
    if (!std::getline(in, line)) return;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != "# Managed by Tinexus Settings (tinexus-proxy-admin)") return;

    auto is_allowed_key = [](const std::string& k) {
        return k == "http_proxy" || k == "HTTP_PROXY" ||
               k == "https_proxy" || k == "HTTPS_PROXY" ||
               k == "no_proxy" || k == "NO_PROXY";
    };
    auto is_safe_value = [](const std::string& v) {
        if (v.empty() || v.size() > 2048) return false;
        for (char ch : v) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c <= 0x20 || c == 0x7f) return false;
            if (c == '"' || c == '\'' || c == '\\' || c == '$' ||
                c == '`' || c == ';' || c == '&' || c == '|' || c == '@') {
                return false;
            }
        }
        return true;
    };

    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        if (is_allowed_key(key) && is_safe_value(val)) {
            setenv(key.c_str(), val.c_str(), 1);
        }
    }
}

static bool wait_for_display_ready(const fs::path& runtime_dir, int timeout_ms = 5000) {
    auto start = std::chrono::steady_clock::now();
    const fs::path user_display = runtime_dir / "tinexus" / "display";
    while (true) {
        std::error_code ec;
        if (fs::exists(user_display, ec) && fs::file_size(user_display, ec) > 0) {
            return true;
        }
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeout_ms) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

static int perform_session_logout() {
    const char* runtime_dir_env = std::getenv("XDG_RUNTIME_DIR");
    std::string fallback_runtime = "/run/user/" + std::to_string(::getuid());
    fs::path runtime_dir = (runtime_dir_env && *runtime_dir_env) ? runtime_dir_env : fallback_runtime;

    // Preferred path under SDDM/DM: ask tinexus-session-start to cleanly shut down
    // tinexus-comp (releasing DRM master and libseat) BEFORE exiting to sddm-helper.
    // Calling logind TerminateSession directly kills sddm-helper and tinexus-comp
    // simultaneously, causing SDDM to spawn the next greeter while DRM is still held.
    const fs::path session_start_pid_path = runtime_dir / "tinexus" / "session-start.pid";
    {
        std::ifstream pid_in(session_start_pid_path);
        pid_t session_start_pid = 0;
        if (pid_in.is_open() && (pid_in >> session_start_pid) &&
            session_start_pid > 1 && session_start_pid != ::getpid() &&
            ::kill(session_start_pid, 0) == 0) {
            log::info("[Session] Requesting clean compositor-first logout via tinexus-session-start (PID={}).",
                      session_start_pid);
            ::kill(session_start_pid, SIGTERM);
            for (int i = 0; i < 70; ++i) {
                std::error_code ec;
                const bool pid_gone = (::kill(session_start_pid, 0) != 0 && errno == ESRCH);
                if (pid_gone || !fs::exists(session_start_pid_path, ec)) {
                    log::info("[Session] tinexus-session-start exited cleanly; DRM/VT released for SDDM.");
                    return 0;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            log::warn("[Session] Timed out waiting for tinexus-session-start exit; falling back to logind TerminateSession.");
        }
    }

    std::string session_id;
    if (const char* env_sid = std::getenv("XDG_SESSION_ID"); env_sid && env_sid[0] != '\0') {
        session_id = env_sid;
    } else {
        char* raw_sid = nullptr;
        if (::sd_pid_get_session(::getpid(), &raw_sid) >= 0 && raw_sid) {
            session_id = raw_sid;
            std::free(raw_sid);
        }
    }

    if (!session_id.empty()) {
        sd_bus* bus = nullptr;
        sd_bus_error error = SD_BUS_ERROR_NULL;
        int r = ::sd_bus_open_system(&bus);
        if (r >= 0 && bus) {
            r = ::sd_bus_call_method(bus,
                                     "org.freedesktop.login1",
                                     "/org/freedesktop/login1",
                                     "org.freedesktop.login1.Manager",
                                     "TerminateSession",
                                     &error,
                                     nullptr,
                                     "s",
                                     session_id.c_str());
            if (r >= 0) {
                log::info("[Session] Terminated logind session '{}' via D-Bus.", session_id);
                ::sd_bus_error_free(&error);
                ::sd_bus_unref(bus);
                return 0;
            }
            log::warn("[Session] logind TerminateSession('{}') failed: {}",
                      session_id, error.message ? error.message : "unknown error");
            ::sd_bus_error_free(&error);
            ::sd_bus_unref(bus);
        } else if (bus) {
            ::sd_bus_unref(bus);
        }

        // Safe direct execv fallback to loginctl (no shell)
        pid_t child = ::fork();
        if (child == 0) {
            char* const args[] = {
                const_cast<char*>("/usr/bin/loginctl"),
                const_cast<char*>("terminate-session"),
                const_cast<char*>(session_id.c_str()),
                nullptr
            };
            ::execv("/usr/bin/loginctl", args);
            ::_exit(127);
        }
        if (child > 0) {
            int st = 0;
            ::waitpid(child, &st, 0);
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
                return 0;
            }
        }
    }

    // Last-resort fallback for non-logind test/embedded sessions: signal session compositor/serviced
    std::ifstream pid_in(runtime_dir / "tinexus" / "serviced.pid");
    pid_t serviced_pid = 0;
    if (pid_in.is_open() && (pid_in >> serviced_pid) && serviced_pid > 1) {
        ::kill(serviced_pid, SIGTERM);
    }
    return 0;
}

int main(int argc, char* argv[]) {
    log::set_component_name("session");
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "logout") == 0 || std::strcmp(argv[i], "--logout") == 0) {
            return perform_session_logout();
        }
    }
    log::info("[Session] Tinexus Desktop Session Supervisor starting...");

    tinexus::session::EnvBootstrap::apply_environment();

    const char* runtime_dir_env = std::getenv("XDG_RUNTIME_DIR");
    std::string fallback_runtime = "/run/user/" + std::to_string(::getuid());
    fs::path runtime_dir = (runtime_dir_env && *runtime_dir_env) ? runtime_dir_env : fallback_runtime;
    load_compositor_env_vars(runtime_dir);
    const char* wayland_disp_env = std::getenv("WAYLAND_DISPLAY");
    std::string wayland_disp = (wayland_disp_env && *wayland_disp_env) ? wayland_disp_env : "wayland-0";

    setenv("WAYLAND_DISPLAY", wayland_disp.c_str(), 1);
    setenv("XDG_RUNTIME_DIR", runtime_dir.c_str(), 1);
    setenv("QT_QPA_PLATFORM", "wayland", 1);
    setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);

    // 1. Wait for Wayland display socket to be created and connectable
    fs::path socket_path = runtime_dir / wayland_disp;
    log::info("[Session] Waiting for Wayland display socket at {}...", socket_path.string());

    if (wait_for_socket_ready(socket_path, 20000)) {
        log::info("[Session] Wayland display socket '{}' is ready!", socket_path.string());
    } else {
        log::error("[Session] Timeout waiting for Wayland socket '{}'!", socket_path.string());
    }

    // 1b. Wait for TinexusOutput mode/renderer initialization before mapping fullscreen lock overlay
    if (wait_for_display_ready(runtime_dir, 5000)) {
        log::info("[Session] Compositor output mode is ready ({}/tinexus/display).", runtime_dir.string());
    } else {
        log::warn("[Session] Timeout waiting for {}/tinexus/display; proceeding with session startup.", runtime_dir.string());
    }

    // 1c. Refresh WAYLAND_DISPLAY and XWayland DISPLAY once compositor has propagated user runtime env
    for (int i = 0; i < 40; ++i) {
        load_compositor_env_vars(runtime_dir);
        const char* xdisp = std::getenv("DISPLAY");
        if (xdisp && *xdisp) {
            log::info("[Session] Imported XWayland DISPLAY='{}'", xdisp);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }

    // 2. Launch background infrastructure daemons (non-blocking initial socket checks avoid wasted pre-waits)
    fs::path session_bus_sock = runtime_dir / "bus";
    std::string dbus_addr = "unix:path=" + session_bus_sock.string();
    if (fs::exists(session_bus_sock)) {
        log::info("[Session] D-Bus session socket already active at {}", session_bus_sock.string());
    } else {
        log::info("[Session] Starting D-Bus Session Bus...");
        pid_t dbus_pid = fork();
        if (dbus_pid == 0) {
            execl("/usr/bin/dbus-daemon", "dbus-daemon", "--session", "--nofork", "--nopidfile",
                  ("--address=" + dbus_addr).c_str(), nullptr);
            _exit(127);
        }
        if (dbus_pid > 0) {
            g_managed_components[dbus_pid] = {"dbus-session", 0, 0, {}};
        }
        if (wait_for_socket_ready(session_bus_sock, 3000)) {
            log::info("[Session] D-Bus session socket is ready at {}", session_bus_sock.string());
        }
    }
    setenv("DBUS_SESSION_BUS_ADDRESS", dbus_addr.c_str(), 1);

    // Wait for tinexus-serviced-owned ipcd socket, while kicking off searchd/settings in parallel
    launch_component("searchd");
    launch_component("settings");
    fs::path ipcd_sock = runtime_dir / "tinexus" / "ipc.sock";
    if (wait_for_socket_ready(ipcd_sock, 8000)) {
        log::info("[Session] IPC daemon socket ready at {}", ipcd_sock.string());
    }

    // Launch Universal PipeWire / WirePlumber Audio Daemons without wasted 400ms pre-sleep
    if (fs::exists("/usr/bin/pipewire")) {
        fs::path pw_sock = runtime_dir / "pipewire-0";
        fs::path pulse_dir = runtime_dir / "pulse";
        fs::path pulse_sock = pulse_dir / "native";
        std::error_code ec;
        fs::create_directories(pulse_dir, ec);
        std::string pulse_server = "unix:" + pulse_sock.string();
        setenv("PULSE_SERVER", pulse_server.c_str(), 1);

        const bool user_pw_active = fs::exists(pw_sock) || is_process_running_comm("pipewire");
        if (!user_pw_active) {
            log::info("[Session] Starting PipeWire daemon (PULSE_SERVER={})...", pulse_server);
            pid_t pw_pid = fork();
            if (pw_pid == 0) {
                execl("/usr/bin/pipewire", "pipewire", nullptr);
                _exit(127);
            }
            if (pw_pid > 0) {
                g_managed_components[pw_pid] = {"pipewire", 0, 0, {}};
            }
        }

        const bool user_pwp_active = fs::exists(pulse_sock) || is_process_running_comm("pipewire-pulse");
        if (fs::exists("/usr/bin/pipewire-pulse") && !user_pwp_active) {
            log::info("[Session] Starting PipeWire-Pulse compatibility daemon...");
            pid_t pwp_pid = fork();
            if (pwp_pid == 0) {
                execl("/usr/bin/pipewire-pulse", "pipewire-pulse", nullptr);
                _exit(127);
            }
            if (pwp_pid > 0) {
                g_managed_components[pwp_pid] = {"pipewire-pulse", 0, 0, {}};
            }
        }

        if (fs::exists("/usr/bin/wireplumber") && !is_process_running_comm("wireplumber")) {
            log::info("[Session] Starting WirePlumber session manager...");
            pid_t wp_pid = fork();
            if (wp_pid == 0) {
                execl("/usr/bin/wireplumber", "wireplumber", nullptr);
                _exit(127);
            }
            if (wp_pid > 0) {
                g_managed_components[wp_pid] = {"wireplumber", 0, 0, {}};
            }
        }
    }

    // Export Wayland/XWayland/XDG/Audio/Proxy environment to D-Bus activation & systemd --user for Portals / Firefox / Chrome
    load_compositor_env_vars(runtime_dir);
    load_system_proxy_env_vars();
    if (fs::exists("/usr/bin/dbus-update-activation-environment")) {
        auto sync_activation_env = [](bool with_systemd) {
            std::vector<const char*> args;
            args.push_back("dbus-update-activation-environment");
            if (with_systemd) {
                args.push_back("--systemd");
            }
            args.push_back("WAYLAND_DISPLAY");
            const char* disp = std::getenv("DISPLAY");
            if (disp && *disp) {
                args.push_back("DISPLAY");
            }
            args.push_back("XDG_CURRENT_DESKTOP");
            args.push_back("XDG_SESSION_TYPE");
            args.push_back("XDG_RUNTIME_DIR");
            args.push_back("DBUS_SESSION_BUS_ADDRESS");
            args.push_back("PULSE_SERVER");
            if (tinexus::session::is_overlayfs_root() && std::getenv("GLYCIN_NO_SANDBOX")) {
                args.push_back("GLYCIN_NO_SANDBOX");
            }
            args.push_back("QT_QPA_PLATFORMTHEME");
            const char* gk_ctrl = std::getenv("GNOME_KEYRING_CONTROL");
            if (gk_ctrl && *gk_ctrl) args.push_back("GNOME_KEYRING_CONTROL");
            const char* ssh_sock = std::getenv("SSH_AUTH_SOCK");
            if (ssh_sock && *ssh_sock) args.push_back("SSH_AUTH_SOCK");
            for (const char* pvar : {"http_proxy", "HTTP_PROXY", "https_proxy", "HTTPS_PROXY", "no_proxy", "NO_PROXY"}) {
                const char* pv = std::getenv(pvar);
                if (pv && *pv) args.push_back(pvar);
            }
            args.push_back(nullptr);

            pid_t pid = fork();
            if (pid == 0) {
                int devnull = ::open("/dev/null", O_RDWR);
                if (devnull >= 0) {
                    ::dup2(devnull, STDIN_FILENO);
                    ::dup2(devnull, STDOUT_FILENO);
                    ::dup2(devnull, STDERR_FILENO);
                    if (devnull > 2) ::close(devnull);
                }
                execv("/usr/bin/dbus-update-activation-environment",
                      const_cast<char* const*>(args.data()));
                _exit(127);
            }
            if (pid > 0) {
                int st = 0;
                while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
                return WIFEXITED(st) && WEXITSTATUS(st) == 0;
            }
            return false;
        };
        if (!sync_activation_env(true)) {
            sync_activation_env(false);
        }
        log::info("[Session] Synced WAYLAND_DISPLAY, DISPLAY='{}', and XDG_CURRENT_DESKTOP to D-Bus activation environment.",
                  std::getenv("DISPLAY") ? std::getenv("DISPLAY") : "");
    }

    // Sync initial XDG Portal (color-scheme) & GTK dark/light preference before launching portals/apps
    tinexus::common::sync_system_portal_theme(tinexus::common::load_appearance_settings().dark_mode);

    // Apply initial/persisted display brightness immediately (without overwriting user config)
    {
        const auto hw_cfg = tinexus::hardware::HardwareConfig::load();
        tinexus::hardware::BacklightUtils::set_brightness_percent(hw_cfg.brightness, /*persist=*/false, /*throttle=*/false);
        log::info("[Session] Applied initial display brightness: {}%", hw_cfg.brightness);
    }

    // Ensure GVfs daemon is warmed up for MTP phone / removable volume mounting in tinexus-files
    if (fs::exists("/usr/libexec/gvfsd") && !is_process_running_comm("gvfsd")) {
        pid_t gvfs_pid = fork();
        if (gvfs_pid == 0) {
            ::setsid();
            execl("/usr/libexec/gvfsd", "gvfsd", nullptr);
            _exit(127);
        }
        if (gvfs_pid > 0) {
            log::info("[Session] Started gvfsd (PID={})", gvfs_pid);
        }
    }

    // Restore persisted power_profile_idx (0=Power Saver, 1=Balanced, 2=Performance) on login
    std::thread([]() {
        int saved_idx = -1;
        for (const auto& cfg_p : {
                 fs::path(tinexus::common::settings_toml_path()),
                 fs::path("/etc/tinexus/settings.toml")}) {
            std::error_code ec;
            if (!fs::exists(cfg_p, ec)) continue;
            std::ifstream in(cfg_p);
            std::string line;
            while (in.is_open() && std::getline(in, line)) {
                auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                std::string k = line.substr(0, eq);
                auto a = k.find_first_not_of(" \t");
                auto b = k.find_last_not_of(" \t");
                if (a == std::string::npos) continue;
                k = k.substr(a, b - a + 1);
                if (k == "power_profile_idx") {
                    try {
                        saved_idx = std::clamp(std::stoi(line.substr(eq + 1)), 0, 2);
                    } catch (...) {}
                    break;
                }
            }
            if (saved_idx >= 0) break;
        }
        if (saved_idx < 0) return;

        const char* mode = (saved_idx == 0) ? "power-saver" : (saved_idx == 2 ? "performance" : "balanced");
        bool applied = false;
        sd_bus* sbus = nullptr;
        if (::sd_bus_open_system(&sbus) >= 0 && sbus) {
            sd_bus_error err = SD_BUS_ERROR_NULL;
            int r = ::sd_bus_call_method(
                sbus,
                "net.hadess.PowerProfiles",
                "/net/hadess/PowerProfiles",
                "org.freedesktop.DBus.Properties",
                "Set",
                &err,
                nullptr,
                "ssv",
                "net.hadess.PowerProfiles",
                "ActiveProfile",
                "s",
                mode);
            applied = (r >= 0);
            ::sd_bus_error_free(&err);
            if (!applied) {
                sd_bus_error err2 = SD_BUS_ERROR_NULL;
                r = ::sd_bus_call_method(
                    sbus,
                    tinexus::common::dbus::service::Supervisor,
                    tinexus::common::dbus::path::Supervisor,
                    tinexus::common::dbus::interface::Supervisor,
                    "SetPowerProfile",
                    &err2,
                    nullptr,
                    "s",
                    mode);
                applied = (r >= 0);
                ::sd_bus_error_free(&err2);
            }
            ::sd_bus_unref(sbus);
        }
        if (!applied && fs::exists("/usr/bin/powerprofilesctl")) {
            pid_t p = ::fork();
            if (p == 0) {
                ::execl("/usr/bin/powerprofilesctl", "powerprofilesctl", "set", mode, nullptr);
                ::_exit(127);
            }
            if (p > 0) {
                int st = 0;
                while (::waitpid(p, &st, 0) < 0 && errno == EINTR) {}
            }
        }
        log::info("[Session] Restored power profile '{}' (idx={})", mode, saved_idx);
    }).detach();

    // Ensure xdg-desktop-portal-gtk, xdg-desktop-portal-wlr, xdg-desktop-portal & Polkit authentication agent are running
    // Wait for PipeWire + WirePlumber readiness first so ScreenCast portal binds and initial master volume applies cleanly.
    if (fs::exists("/usr/bin/pipewire")) {
        if (wait_for_socket_ready(runtime_dir / "pipewire-0", 3000)) {
            log::info("[Session] PipeWire socket ready at {}", (runtime_dir / "pipewire-0").string());
        } else {
            log::warn("[Session] Timed out waiting for PipeWire socket; continuing portal launch.");
        }
        wait_for_socket_ready(runtime_dir / "pulse" / "native", 1500);

        // Apply saved/default master audio volume now that PipeWire + WirePlumber default sink is registering
        std::thread([]() {
            const auto hw_cfg = tinexus::hardware::HardwareConfig::load();
            if (!hw_cfg.muted && fs::exists("/usr/bin/amixer")) {
                const auto cards = tinexus::hardware::AudioUtils::get_sound_cards();
                if (!cards.empty()) {
                    const std::string cid = std::to_string(tinexus::hardware::AudioUtils::detect_primary_card_id());
                    const std::string ctrl = tinexus::hardware::AudioUtils::detect_primary_control();
                    for (const char* c : {ctrl.c_str(), "Master", "Speaker", "Headphone", "PCM"}) {
                        pid_t ap = ::fork();
                        if (ap == 0) {
                            ::execl("/usr/bin/amixer", "amixer", "-c", cid.c_str(), "sset", c, "unmute", "-q", nullptr);
                            ::_exit(127);
                        }
                        if (ap > 0) {
                            int st = 0;
                            while (::waitpid(ap, &st, 0) < 0 && errno == EINTR) {}
                        }
                    }
                }
            }

            for (int attempt = 0; attempt < 20; ++attempt) {
                if (fs::exists("/usr/bin/wpctl")) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(150));
                }
                const auto devs = tinexus::hardware::AudioUtils::get_output_devices();
                if (!devs.empty() && devs[0] != "No Audio Output Devices Available" &&
                    devs[0].find("Dummy Output") == std::string::npos) {
                    break;
                }
            }
            tinexus::hardware::AudioUtils::set_volume_percent(hw_cfg.volume, /*persist=*/false, /*throttle=*/false);
            if (hw_cfg.muted && !tinexus::hardware::AudioUtils::is_muted()) {
                tinexus::hardware::AudioUtils::toggle_mute(/*persist=*/false);
            }
            log::info("[Session] Applied PipeWire master volume: {}% (muted={})", hw_cfg.volume, hw_cfg.muted);
        }).detach();
    }

    auto dbus_has_name = [](const char* bus_name) -> bool {
        sd_bus* sbus = nullptr;
        if (::sd_bus_open_user(&sbus) < 0 || !sbus) {
            if (sbus) ::sd_bus_unref(sbus);
            return false;
        }
        sd_bus_message* reply = nullptr;
        int has_owner = 0;
        int r = ::sd_bus_call_method(
            sbus,
            "org.freedesktop.DBus",
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "NameHasOwner",
            nullptr,
            &reply,
            "s",
            bus_name);
        if (r >= 0 && reply) {
            ::sd_bus_message_read(reply, "b", &has_owner);
        }
        if (reply) ::sd_bus_message_unref(reply);
        ::sd_bus_unref(sbus);
        return has_owner != 0;
    };

    std::vector<pid_t> aux_bg_pids;
    auto launch_bg_if_absent = [&aux_bg_pids](const char* comm, const char* bin_path) {
        if (!fs::exists(bin_path) || is_process_running_comm(comm)) return;
        pid_t pid = fork();
        if (pid == 0) {
            ::setsid();
            execl(bin_path, comm, nullptr);
            _exit(127);
        }
        if (pid > 0) {
            aux_bg_pids.push_back(pid);
            log::info("[Session] Started {} (PID={})", comm, pid);
        }
    };
    launch_bg_if_absent("xdg-desktop-portal-gtk", "/usr/libexec/xdg-desktop-portal-gtk");
    launch_bg_if_absent("xdg-desktop-portal-wlr", "/usr/libexec/xdg-desktop-portal-wlr");
    for (int i = 0; i < 30; ++i) {
        if (dbus_has_name("org.freedesktop.impl.portal.desktop.wlr")) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    launch_bg_if_absent("xdg-desktop-portal", "/usr/libexec/xdg-desktop-portal");
    launch_bg_if_absent("tinexus-polkit-agent", "/usr/bin/tinexus-polkit-agent");

    // Start gnome-keyring-daemon with pkcs11, secrets and SSH components; parse exported
    // environment variables from its stdout so GNOME_KEYRING_CONTROL and SSH_AUTH_SOCK
    // are propagated to child processes (Firefox, SSH, libsecret applications).
    if (fs::exists("/usr/bin/gnome-keyring-daemon") && !is_process_running_comm("gnome-keyring-daemon")) {
        int pipefd[2];
        if (::pipe2(pipefd, O_CLOEXEC) == 0) {
            pid_t gk_pid = fork();
            if (gk_pid == 0) {
                ::dup2(pipefd[1], STDOUT_FILENO);
                ::close(pipefd[0]);
                ::close(pipefd[1]);
                execl("/usr/bin/gnome-keyring-daemon", "gnome-keyring-daemon",
                      "--start", "--components=pkcs11,secrets,ssh", nullptr);
                _exit(127);
            }
            ::close(pipefd[1]);
            if (gk_pid > 0) {
                g_managed_components[gk_pid] = {"gnome-keyring-daemon", 0, 0, {}};
                char buf[512] = {};
                ssize_t n = ::read(pipefd[0], buf, sizeof(buf) - 1);
                ::close(pipefd[0]);
                if (n > 0) {
                    std::istringstream ss(std::string(buf, static_cast<size_t>(n)));
                    std::string kv_line;
                    while (std::getline(ss, kv_line)) {
                        auto eq = kv_line.find('=');
                        if (eq == std::string::npos) continue;
                        std::string key = kv_line.substr(0, eq);
                        std::string val = kv_line.substr(eq + 1);
                        if (!key.empty() && !val.empty()) {
                            ::setenv(key.c_str(), val.c_str(), 1);
                            log::info("[Session] gnome-keyring: {}={}", key, val);
                        }
                    }
                }
                log::info("[Session] Started gnome-keyring-daemon (PID={})", gk_pid);
            } else {
                ::close(pipefd[0]);
            }
        }
    }

    // Auto-mount removable media via udiskie — no GTK AppIndicator tray, no libnotify
    if (fs::exists("/usr/bin/udiskie") && !is_process_running_comm("udiskie")) {
        pid_t uid_pid = fork();
        if (uid_pid == 0) {
            ::setsid();
            execl("/usr/bin/udiskie", "udiskie",
                  "--no-tray", "--automount", "--no-notify", nullptr);
            _exit(127);
        }
        if (uid_pid > 0) {
            g_managed_components[uid_pid] = {"udiskie", 0, 0, {}};
            log::info("[Session] Started udiskie auto-mount daemon (PID={})", uid_pid);
        }
    }

    // Start systemd-logind delay sleep inhibitor so lid close / suspend locks screen first
    tinexus::session::SleepInhibitor sleep_inhibitor;
    sleep_inhibitor.start(runtime_dir);

    // Start systemd-logind delay shutdown inhibitor so power button / systemctl still
    // trigger the shared graceful close flow (never blocks critical battery <= 5%).
    tinexus::session::ShutdownInhibitor shutdown_inhibitor;
    shutdown_inhibitor.start(runtime_dir);

    // 3. Pre-warm wallpaper + hidden launcher right alongside lock screen so unlock is instantaneous
    launch_component("wallpaper");
    launch_component("launcher");

    // 4. Present lock screen on startup (skip when session was already authenticated via DM)
    const char* greetd_auth = std::getenv("TINEXUS_GREETD_AUTHENTICATED");
    const char* dm_auth = std::getenv("TINEXUS_DM_AUTHENTICATED");
    const char* xdg_sess_path = std::getenv("XDG_SESSION_PATH");
    const bool skip_initial_lock =
        (greetd_auth && std::strcmp(greetd_auth, "1") == 0) ||
        (dm_auth && std::strcmp(dm_auth, "1") == 0) ||
        (xdg_sess_path && xdg_sess_path[0] != '\0');
    if (skip_initial_lock) {
        log::info("[Session] Session started via Display Manager — launching desktop UI directly.");
    } else {
        log::info("[Session] Requesting initial fail-closed lock from compositor...");
        bool lock_requested = false;
        for (int attempt = 0; attempt < 25; ++attempt) {
            if (tinexus::common::RuntimePaths::request_compositor_lock()) {
                lock_requested = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }

        if (!lock_requested) {
            log::error("[Session] CRITICAL: Failed to request initial session lock from compositor; "
                       "refusing to start an unlocked desktop.");
            try {
                tinexus::common::RuntimePaths::ensure_runtime_dir();
                std::ofstream warn_file(runtime_dir / "tinexus" / "lock_failure.warning");
                warn_file << "Compositor lock request failed. Session refused unlocked desktop startup.\n";
            } catch (...) {}
            shutdown_inhibitor.stop();
            sleep_inhibitor.stop();
            return 1;
        }
    }

    // 5. Spawn desktop UI components without delay (wallpaper already warmed up)
    log::info("[Session] Spawning desktop components...");
    launch_component("shell");
    launch_component("dock");
    launch_component("desktop");
    launch_component("notifications");
    launch_component("clipd");

    log::info("[Session] All desktop shell components launched.");

    // USB storage & MTP phone hotplug monitor (auto-mount MTP via GVfs + play connect/disconnect chimes)
    std::thread usb_monitor_thread([runtime_dir]() {
        struct udev* udev = ::udev_new();
        if (!udev) return;
        struct udev_monitor* mon = ::udev_monitor_new_from_netlink(udev, "udev");
        if (!mon) {
            ::udev_unref(udev);
            return;
        }
        ::udev_monitor_filter_add_match_subsystem_devtype(mon, "usb", "usb_device");
        ::udev_monitor_filter_add_match_subsystem_devtype(mon, "block", "partition");
        ::udev_monitor_enable_receiving(mon);
        const int mon_fd = ::udev_monitor_get_fd(mon);
        const auto start_tp = std::chrono::steady_clock::now();
        auto last_add_chime = start_tp - std::chrono::seconds(5);
        auto last_rem_chime = start_tp - std::chrono::seconds(5);
        std::unordered_set<std::string> connected_phones;

        auto try_mount_mtp_uris = []() {
            if (!fs::exists("/usr/bin/gio")) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            int pfd[2]{-1, -1};
            if (::pipe2(pfd, O_CLOEXEC) != 0) return;
            pid_t p = ::fork();
            if (p == 0) {
                ::close(pfd[0]);
                ::dup2(pfd[1], STDOUT_FILENO);
                ::close(pfd[1]);
                ::execl("/usr/bin/gio", "gio", "mount", "-li", nullptr);
                ::_exit(127);
            }
            ::close(pfd[1]);
            std::string listing;
            if (p > 0) {
                std::array<char, 512> buf{};
                for (;;) {
                    ssize_t n = ::read(pfd[0], buf.data(), buf.size());
                    if (n > 0) listing.append(buf.data(), static_cast<size_t>(n));
                    else if (n < 0 && errno == EINTR) continue;
                    else break;
                }
                int st = 0;
                while (::waitpid(p, &st, 0) < 0 && errno == EINTR) {}
            }
            ::close(pfd[0]);

            std::istringstream iss(listing);
            std::string line;
            while (std::getline(iss, line)) {
                size_t pos = line.find("mtp://");
                if (pos == std::string::npos) pos = line.find("gphoto2://");
                if (pos == std::string::npos) continue;
                size_t end = line.find_first_of(" \t\r\n'", pos);
                std::string uri = (end == std::string::npos) ? line.substr(pos) : line.substr(pos, end - pos);
                if (uri.empty()) continue;
                pid_t mp = ::fork();
                if (mp == 0) {
                    int devnull = ::open("/dev/null", O_RDWR);
                    if (devnull >= 0) {
                        ::dup2(devnull, STDIN_FILENO);
                        ::dup2(devnull, STDOUT_FILENO);
                        ::dup2(devnull, STDERR_FILENO);
                        if (devnull > 2) ::close(devnull);
                    }
                    ::execl("/usr/bin/gio", "gio", "mount", uri.c_str(), nullptr);
                    ::_exit(127);
                }
                if (mp > 0) {
                    int mst = 0;
                    while (::waitpid(mp, &mst, 0) < 0 && errno == EINTR) {}
                }
            }
        };

        while (!g_shutdown_requested) {
            struct pollfd pfd{};
            pfd.fd = mon_fd;
            pfd.events = POLLIN;
            int pr = ::poll(&pfd, 1, 300);
            if (pr <= 0) continue;
            struct udev_device* dev = ::udev_monitor_receive_device(mon);
            if (!dev) continue;
            const char* action = ::udev_device_get_action(dev);
            const char* subsys = ::udev_device_get_subsystem(dev);
            const char* syspath_c = ::udev_device_get_syspath(dev);
            const std::string syspath = syspath_c ? syspath_c : "";
            const auto now = std::chrono::steady_clock::now();
            const bool past_boot_grace = (now - start_tp) > std::chrono::seconds(3);

            if (action && past_boot_grace) {
                const char* id_mtp = ::udev_device_get_property_value(dev, "ID_MTP_DEVICE");
                const char* id_media = ::udev_device_get_property_value(dev, "ID_MEDIA_PLAYER");
                const bool is_phone = (id_mtp && std::strcmp(id_mtp, "1") == 0) ||
                                      (id_media && *id_media != '\0');
                if (std::strcmp(action, "add") == 0) {
                    if (subsys && std::strcmp(subsys, "usb") == 0) {
                        const char* devnum = ::udev_device_get_property_value(dev, "DEVNUM");
                        const bool maybe_phone = is_phone || (devnum && *devnum != '\0');
                        if (is_phone && !syspath.empty()) {
                            connected_phones.insert(syspath);
                        }
                        if (maybe_phone) {
                            std::thread(try_mount_mtp_uris).detach();
                        }
                    }
                    if ((now - last_add_chime) > std::chrono::milliseconds(650) &&
                        !tinexus::hardware::AudioUtils::is_muted()) {
                        last_add_chime = now;
                        tinexus::hardware::AudioUtils::play_chime(
                            is_phone ? "phone_connected.wav" : "device_connected.wav");
                    }
                } else if (std::strcmp(action, "remove") == 0) {
                    const bool was_phone = is_phone ||
                        (!syspath.empty() && connected_phones.erase(syspath) > 0);
                    if ((now - last_rem_chime) > std::chrono::milliseconds(650) &&
                        !tinexus::hardware::AudioUtils::is_muted()) {
                        last_rem_chime = now;
                        tinexus::hardware::AudioUtils::play_chime(
                            was_phone ? "phone_disconnected.wav" : "device_disconnected.wav");
                    }
                }
            }
            ::udev_device_unref(dev);
        }
        ::udev_monitor_unref(mon);
        ::udev_unref(udev);
    });


    // Supervision loop: reap zombies & monitor daemons until shutdown signal
    struct sigaction sa{};
    sa.sa_handler = session_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // Do NOT set SA_RESTART so waitpid wakes immediately on SIGTERM/SIGINT
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);

    while (!g_shutdown_requested) {
        int status = 0;
        pid_t p = waitpid(-1, &status, 0);
        if (g_shutdown_requested) {
            break;
        }
        if (p > 0) {
            log::warn("[Session] A shell component process (PID={}) exited with status {}.", p, WEXITSTATUS(status));
            
            auto it = g_managed_components.find(p);
            if (it != g_managed_components.end()) {
                ComponentState state = it->second;
                g_managed_components.erase(it);
                
                auto now = std::chrono::steady_clock::now();
                if (state.restart_count > 0 && std::chrono::duration_cast<std::chrono::seconds>(now - state.last_crash).count() > 30) {
                    // Stable for 30 seconds -> reset backoff
                    state.restart_count = 0;
                    state.backoff_ms = 0;
                }
                
                state.restart_count++;
                state.last_crash = now;
                
                if (state.restart_count > 5) {
                    log::error("[Session] Component '{}' crashed {} times rapidly. ABORTING RESTART to prevent crash loop.", state.name, state.restart_count);
                } else {
                    state.backoff_ms = state.restart_count == 1 ? 500 : state.backoff_ms * 2;
                    if (state.backoff_ms > 8000) state.backoff_ms = 8000;
                    
                    log::info("[Session] Restarting component '{}' in {} ms (attempt {})...", state.name, state.backoff_ms, state.restart_count);
                    for (int slept = 0; slept < state.backoff_ms && !g_shutdown_requested; slept += 50) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    }
                    if (g_shutdown_requested) break;
                    
                    pid_t new_pid = -1;
                    if (state.name == "dbus-session") {
                        if (!wait_for_socket_ready(runtime_dir / "bus", 100)) {
                            new_pid = fork();
                            if (new_pid == 0) {
                                execl("/usr/bin/dbus-daemon", "dbus-daemon", "--session", "--nofork", "--nopidfile",
                                      ("--address=" + dbus_addr).c_str(), nullptr);
                                _exit(127);
                            }
                        }
                    } else if (state.name == "pipewire") {
                        if (!wait_for_socket_ready(runtime_dir / "pipewire-0", 150) && !is_process_running_comm("pipewire")) {
                            new_pid = fork();
                            if (new_pid == 0) {
                                execl("/usr/bin/pipewire", "pipewire", nullptr);
                                _exit(127);
                            }
                        }
                    } else if (state.name == "pipewire-pulse") {
                        if (!wait_for_socket_ready(runtime_dir / "pulse" / "native", 150) && !is_process_running_comm("pipewire-pulse")) {
                            new_pid = fork();
                            if (new_pid == 0) {
                                execl("/usr/bin/pipewire-pulse", "pipewire-pulse", nullptr);
                                _exit(127);
                            }
                        }
                    } else if (state.name == "wireplumber") {
                        if (!is_user_systemd_unit_active("wireplumber.service") && !is_process_running_comm("wireplumber")) {
                            new_pid = fork();
                            if (new_pid == 0) {
                                execl("/usr/bin/wireplumber", "wireplumber", nullptr);
                                _exit(127);
                            }
                        }
                    } else {
                        new_pid = launch_component(state.name);
                    }
                    if (new_pid > 0) {
                        g_managed_components[new_pid] = state;
                    }
                }
            }
        } else if (p == -1) {
            if (errno == EINTR && g_shutdown_requested) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            if (errno == ECHILD) {
                log::info("[Session] All shell components have exited. Session supervisor terminating cleanly.");
                break;
            }
            log::error("[Session] waitpid() returned unexpected error (errno={}). Terminating.", errno);
            break;
        }
    }

    // Terminate all managed session components & auxiliary portals cleanly without respawning
    if (g_shutdown_requested && (!g_managed_components.empty() || !aux_bg_pids.empty())) {
        log::info("[Session] Shutdown signal received — terminating {} managed children and {} portals/agents...",
                  g_managed_components.size(), aux_bg_pids.size());
        for (const auto& [cpid, _] : g_managed_components) {
            if (cpid > 0) ::kill(cpid, SIGTERM);
        }
        for (pid_t apid : aux_bg_pids) {
            if (apid > 0) ::kill(apid, SIGTERM);
        }
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
        while (!g_managed_components.empty() && std::chrono::steady_clock::now() < deadline) {
            int st = 0;
            pid_t reaped = ::waitpid(-1, &st, WNOHANG);
            if (reaped > 0) {
                g_managed_components.erase(reaped);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        }
        for (const auto& [cpid, _] : g_managed_components) {
            if (cpid > 0) ::kill(cpid, SIGKILL);
        }
        for (pid_t apid : aux_bg_pids) {
            if (apid > 0) ::kill(apid, SIGKILL);
        }
        for (const auto& [cpid, _] : g_managed_components) {
            if (cpid > 0) ::waitpid(cpid, nullptr, WNOHANG);
        }
        for (pid_t apid : aux_bg_pids) {
            if (apid > 0) ::waitpid(apid, nullptr, WNOHANG);
        }
    }
    shutdown_inhibitor.stop();
    sleep_inhibitor.stop();
    g_shutdown_requested = 1;
    if (usb_monitor_thread.joinable()) {
        usb_monitor_thread.join();
    }

    return 0;
}
