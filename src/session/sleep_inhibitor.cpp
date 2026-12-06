// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/sleep_inhibitor.hpp"
#include "common/RuntimePaths.hpp"
#include "common/dbus_power.hpp"
#include "common/logger.hpp"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <string>
#include <sys/file.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace tinexus::session {

namespace {

int cb_prepare_for_sleep(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/) {
    auto* self = static_cast<SleepInhibitor*>(userdata);
    if (!self) return 0;

    int suspending = 0;
    if (sd_bus_message_read(m, "b", &suspending) >= 0) {
        self->handle_prepare_for_sleep(suspending != 0);
    }
    return 0;
}

int cb_session_lock(sd_bus_message* /*m*/, void* userdata, sd_bus_error* /*ret_error*/) {
    auto* self = static_cast<SleepInhibitor*>(userdata);
    if (self) {
        self->handle_session_lock_signal();
    }
    return 0;
}

bool is_tinexus_lock_held(const fs::path& runtime_dir) {
    fs::path lock_file = runtime_dir / "tinexus" / "tinexus-lock.lock";
    std::error_code ec;
    if (!fs::exists(lock_file, ec)) {
        lock_file = tinexus::common::RuntimePaths::get_app_lock_path("tinexus-lock");
    }
    int fd = ::open(lock_file.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    int rc = ::flock(fd, LOCK_EX | LOCK_NB);
    if (rc == 0) {
        // Lock was NOT held; release immediately
        ::flock(fd, LOCK_UN);
        ::close(fd);
        return false;
    }
    bool held = (errno == EWOULDBLOCK || errno == EAGAIN);
    ::close(fd);
    return held;
}

} // namespace

SleepInhibitor::~SleepInhibitor() {
    stop();
}

void SleepInhibitor::start(const fs::path& runtime_dir) {
    if (m_running.exchange(true)) return;
    m_runtime_dir = runtime_dir;
    m_thread = std::thread(&SleepInhibitor::run_loop, this);
}

void SleepInhibitor::stop() {
    m_running.store(false);
    if (m_thread.joinable()) {
        m_thread.join();
    }
    release_delay_inhibitor();
}

bool SleepInhibitor::is_lock_on_sleep_enabled() const {
    return tinexus::common::dbus_power::is_lock_on_sleep_enabled();
}

void SleepInhibitor::acquire_delay_inhibitor(sd_bus* bus) {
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
        "sleep",
        "Tinexus Session",
        "Lock screen before suspend",
        "delay"
    );
    if (r < 0) {
        log::debug("[SleepInhibitor] logind Inhibit('sleep', 'delay') unavailable: {}",
                   err.message ? err.message : std::strerror(-r));
        sd_bus_error_free(&err);
        return;
    }

    int raw_fd = -1;
    if (sd_bus_message_read(reply, "h", &raw_fd) >= 0 && raw_fd >= 0) {
        m_inhibit_fd = ::fcntl(raw_fd, F_DUPFD_CLOEXEC, 0);
        if (m_inhibit_fd >= 0) {
            log::info("[SleepInhibitor] Acquired systemd-logind sleep delay inhibitor (fd={}).", m_inhibit_fd);
        }
    }
    sd_bus_message_unref(reply);
}

void SleepInhibitor::release_delay_inhibitor() {
    if (m_inhibit_fd >= 0) {
        ::close(m_inhibit_fd);
        m_inhibit_fd = -1;
        log::info("[SleepInhibitor] Released sleep delay inhibitor fd.");
    }
}

void SleepInhibitor::ensure_lock_screen_active() {
    if (is_tinexus_lock_held(m_runtime_dir)) {
        log::info("[SleepInhibitor] tinexus-lock is already active.");
        return;
    }

    log::info("[SleepInhibitor] Launching tinexus-lock prior to suspend...");
    pid_t pid = ::fork();
    if (pid == 0) {
        ::setsid();
        ::setenv("QT_QPA_PLATFORM", "wayland", 1);
        ::setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);
        ::setenv("QT_PLUGIN_PATH", "/usr/lib/x86_64-linux-gnu/qt6/plugins", 0);
        ::setenv("QML_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
        ::setenv("QML2_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
        ::execl("/usr/bin/tinexus-lock", "tinexus-lock", nullptr);
        ::execlp("tinexus-lock", "tinexus-lock", nullptr);
        _exit(127);
    }

    if (pid < 0) {
        log::error("[SleepInhibitor] fork() failed for tinexus-lock");
        return;
    }

    // Wait up to 1500 ms for tinexus-lock to acquire its lock file and map its Wayland overlay frame
    for (int i = 0; i < 60; ++i) {
        if (is_tinexus_lock_held(m_runtime_dir)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    log::warn("[SleepInhibitor] Timed out waiting for tinexus-lock startup prior to suspend.");
}

void SleepInhibitor::handle_prepare_for_sleep(bool suspending) {
    if (suspending) {
        log::info("[SleepInhibitor] Received PrepareForSleep(true).");
        if (is_lock_on_sleep_enabled()) {
            ensure_lock_screen_active();
        }
        release_delay_inhibitor();
    } else {
        log::info("[SleepInhibitor] Received PrepareForSleep(false) — system resumed.");
    }
}

void SleepInhibitor::handle_session_lock_signal() {
    log::info("[SleepInhibitor] Received logind Session::Lock signal.");
    ensure_lock_screen_active();
}

void SleepInhibitor::run_loop() {
    log::set_component_name("session");

    sd_bus* bus = nullptr;
    for (int attempt = 0; attempt < 10 && m_running.load(); ++attempt) {
        int r = sd_bus_open_system(&bus);
        if (r >= 0 && bus) break;
        bus = nullptr;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (!bus) {
        log::warn("[SleepInhibitor] System D-Bus unavailable; lid/suspend lock inhibitor disabled.");
        return;
    }

    int r_sleep = sd_bus_match_signal(
        bus,
        &m_sleep_slot,
        "org.freedesktop.login1",
        "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager",
        "PrepareForSleep",
        cb_prepare_for_sleep,
        this
    );
    if (r_sleep < 0) {
        log::warn("[SleepInhibitor] Failed to match PrepareForSleep: {}", std::strerror(-r_sleep));
    }

    int r_lock = sd_bus_match_signal(
        bus,
        &m_lock_slot,
        "org.freedesktop.login1",
        nullptr,
        "org.freedesktop.login1.Session",
        "Lock",
        cb_session_lock,
        this
    );
    if (r_lock < 0) {
        log::warn("[SleepInhibitor] Failed to match Session.Lock: {}", std::strerror(-r_lock));
    }

    acquire_delay_inhibitor(bus);

    while (m_running.load()) {
        // Re-acquire inhibitor once PrepareForSleep(false) drops us back to awake state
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

    if (m_sleep_slot) {
        sd_bus_slot_unref(m_sleep_slot);
        m_sleep_slot = nullptr;
    }
    if (m_lock_slot) {
        sd_bus_slot_unref(m_lock_slot);
        m_lock_slot = nullptr;
    }
    sd_bus_flush_close_unref(bus);
}

} // namespace tinexus::session
