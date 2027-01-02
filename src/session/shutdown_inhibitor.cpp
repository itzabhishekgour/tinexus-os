// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/shutdown_inhibitor.hpp"
#include "common/RuntimePaths.hpp"
#include "common/ShutdownState.hpp"
#include "common/logger.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include "ipcd/protocol/header.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace tinexus::session {

namespace {

std::string read_trimmed_line(const fs::path& file_path) {
    std::ifstream f(file_path);
    if (!f.is_open()) return {};
    std::string line;
    if (!std::getline(f, line)) return {};
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) {
        line.pop_back();
    }
    size_t start = 0;
    while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) {
        ++start;
    }
    return line.substr(start);
}

int cb_prepare_for_shutdown(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/) {
    auto* self = static_cast<ShutdownInhibitor*>(userdata);
    if (!self) return 0;

    int shutting_down = 0;
    if (sd_bus_message_read(m, "b", &shutting_down) >= 0) {
        self->handle_prepare_for_shutdown(shutting_down != 0);
    }
    return 0;
}

} // namespace

bool is_critical_battery(const fs::path& power_supply_root) noexcept {
    try {
        std::error_code ec;
        if (!fs::exists(power_supply_root, ec) || !fs::is_directory(power_supply_root, ec)) {
            return false;
        }
        bool any_discharging_critical = false;
        for (const auto& entry : fs::directory_iterator(power_supply_root, ec)) {
            if (ec) break;
            if (!entry.is_directory(ec)) continue;
            const std::string type = read_trimmed_line(entry.path() / "type");
            if (type != "Battery") continue;
            const std::string status = read_trimmed_line(entry.path() / "status");
            if (status != "Discharging") continue;
            const std::string cap_str = read_trimmed_line(entry.path() / "capacity");
            if (cap_str.empty()) continue;
            char* endp = nullptr;
            const long cap = std::strtol(cap_str.c_str(), &endp, 10);
            if (endp == cap_str.c_str() || *endp != '\0') continue;
            if (cap >= 0 && cap <= 5) {
                any_discharging_critical = true;
                break;
            }
        }
        return any_discharging_critical;
    } catch (...) {
        return false;
    }
}

ShutdownInhibitor::~ShutdownInhibitor() {
    stop();
}

void ShutdownInhibitor::start(const fs::path& runtime_dir) {
    if (m_running.exchange(true)) return;
    m_runtime_dir = runtime_dir;
    m_thread = std::thread(&ShutdownInhibitor::run_loop, this);
}

void ShutdownInhibitor::set_runtime_dir(const fs::path& runtime_dir) {
    m_runtime_dir = runtime_dir;
    m_running.store(true);
}

void ShutdownInhibitor::stop() {
    m_running.store(false);
    if (m_thread.joinable()) {
        m_thread.join();
    }
    release_delay_inhibitor();
}

void ShutdownInhibitor::acquire_delay_inhibitor(sd_bus* bus) {
    if (!bus || m_inhibit_fd >= 0) return;

    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    int r = sd_bus_call_method(
        bus,
        "org.freedesktop.login1",
        "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager",
        "Inhibit",
        &err,
        &reply,
        "ssss",
        "shutdown",
        "Tinexus Session",
        "Ask open applications to close before shutdown",
        "delay"
    );
    if (r < 0) {
        log::debug("[ShutdownInhibitor] logind Inhibit('shutdown', 'delay') unavailable: {}",
                   err.message ? err.message : std::strerror(-r));
        sd_bus_error_free(&err);
        return;
    }

    int raw_fd = -1;
    if (sd_bus_message_read(reply, "h", &raw_fd) >= 0 && raw_fd >= 0) {
        m_inhibit_fd = ::fcntl(raw_fd, F_DUPFD_CLOEXEC, 0);
        if (m_inhibit_fd >= 0) {
            log::info("[ShutdownInhibitor] Acquired systemd-logind shutdown delay inhibitor (fd={}).",
                      m_inhibit_fd);
        }
    }
    sd_bus_message_unref(reply);
}

void ShutdownInhibitor::release_delay_inhibitor() {
    if (m_inhibit_fd >= 0) {
        ::close(m_inhibit_fd);
        m_inhibit_fd = -1;
        log::info("[ShutdownInhibitor] Released shutdown delay inhibitor fd.");
    }
}

void ShutdownInhibitor::notify_shell_graceful_shutdown() const {
    const std::string sock_path = (m_runtime_dir / "tinexus" / "ipc.sock").string();
    const std::string fallback_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
    const std::string& target = fs::exists(sock_path) ? sock_path : fallback_path;

    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (target.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return;
    }
    std::memcpy(addr.sun_path, target.c_str(), target.size() + 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return;
    }

    struct __attribute__((packed)) Frame {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::PowerActionRequestPayload pld;
    } frame{};
    frame.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    frame.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    frame.hdr.msg_type = static_cast<uint16_t>(
        tinexus::ipcd::protocol::DisplayMessageType::POWER_ACTION_REQUEST);
    frame.hdr.payload_len = sizeof(frame.pld);
    std::memcpy(frame.pld.action, "shutdown", 8);
    frame.pld.skip_confirm = 1;

    const char* raw = reinterpret_cast<const char*>(&frame);
    size_t sent = 0;
    while (sent < sizeof(frame)) {
        const ssize_t n = ::send(fd, raw + sent, sizeof(frame) - sent, MSG_NOSIGNAL);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
    ::close(fd);
}

void ShutdownInhibitor::handle_prepare_for_shutdown(bool shutting_down) {
    if (!shutting_down) {
        log::info("[ShutdownInhibitor] Received PrepareForShutdown(false).");
        return;
    }
    if (is_critical_battery()) {
        log::warn("[ShutdownInhibitor] Critical battery (<=5%% discharging) — releasing inhibitor immediately.");
        release_delay_inhibitor();
        return;
    }
    if (tinexus::common::shutdown_state::is_ui_power_action_active(m_runtime_dir)) {
        log::info("[ShutdownInhibitor] UI-initiated power action already completed graceful close — skipping duplicate POWER_ACTION_REQUEST and extra delay.");
        tinexus::common::shutdown_state::clear_ui_power_action_marker(m_runtime_dir);
        release_delay_inhibitor();
        return;
    }

    log::info("[ShutdownInhibitor] Received PrepareForShutdown(true) — triggering graceful close flow.");
    notify_shell_graceful_shutdown();

    // Hold the cooperative delay (strictly below systemd InhibitDelayMaxSec=5s)
    // so open apps receive xdg_toplevel.close and tinexus-edit flushes unsaved recovery copies.
    // Only exit early once fresh telemetry confirms zero open windows; slow or
    // save-prompt apps (or missing/stale telemetry) always keep the full 3600 ms grace period.
    constexpr int kGraceSliceMs = 100;
    constexpr int kMaxWaitMs = 3600;
    for (int waited = 0; waited < kMaxWaitMs && m_running.load(); waited += kGraceSliceMs) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kGraceSliceMs));
        if (tinexus::common::shutdown_state::read_open_window_count(m_runtime_dir) == 0) {
            log::info("[ShutdownInhibitor] All windows closed after {} ms — releasing delay inhibitor early.",
                      waited + kGraceSliceMs);
            break;
        }
    }
    release_delay_inhibitor();
}

void ShutdownInhibitor::run_loop() {
    log::set_component_name("session");

    sd_bus* bus = nullptr;
    for (int attempt = 0; attempt < 10 && m_running.load(); ++attempt) {
        int r = sd_bus_open_system(&bus);
        if (r >= 0 && bus) break;
        bus = nullptr;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (!bus) {
        log::warn("[ShutdownInhibitor] System D-Bus unavailable; shutdown delay inhibitor disabled.");
        return;
    }

    int r_sig = sd_bus_match_signal(
        bus,
        &m_shutdown_slot,
        "org.freedesktop.login1",
        "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager",
        "PrepareForShutdown",
        cb_prepare_for_shutdown,
        this
    );
    if (r_sig < 0) {
        log::warn("[ShutdownInhibitor] Failed to match PrepareForShutdown: {}", std::strerror(-r_sig));
    }

    acquire_delay_inhibitor(bus);

    while (m_running.load()) {
        if (m_inhibit_fd < 0) {
            acquire_delay_inhibitor(bus);
        }
        while (sd_bus_process(bus, nullptr) > 0) {}

        int fd = sd_bus_get_fd(bus);
        if (fd < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }
        int events = sd_bus_get_events(bus);
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = static_cast<short>(events);
        ::poll(&pfd, 1, 500);
    }

    if (m_shutdown_slot) {
        sd_bus_slot_unref(m_shutdown_slot);
        m_shutdown_slot = nullptr;
    }
    sd_bus_flush_close_unref(bus);
}

} // namespace tinexus::session
