// SPDX-License-Identifier: Apache-2.0
#include "common/dbus_power.hpp"
#include "common/logger.hpp"
#include <systemd/sd-bus.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace tinexus::common::dbus_power {

static bool call_logind_method(const char* method_name) {
    sd_bus *bus = nullptr;
    int r = sd_bus_open_system(&bus);
    if (r < 0) {
        log::error("Failed to connect to system bus: {}", strerror(-r));
        return false;
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message *m = nullptr;

    r = sd_bus_call_method(bus,
                           "org.freedesktop.login1",
                           "/org/freedesktop/login1",
                           "org.freedesktop.login1.Manager",
                           method_name,
                           &error,
                           &m,
                           "b",
                           0); // interactive = false

    if (r < 0) {
        log::error("Failed to issue {} method call: {}", method_name, error.message);
        sd_bus_error_free(&error);
        sd_bus_flush_close_unref(bus);
        return false;
    }

    sd_bus_message_unref(m);
    sd_bus_flush_close_unref(bus);
    return true;
}

bool poweroff() {
    return call_logind_method("PowerOff");
}

bool reboot() {
    return call_logind_method("Reboot");
}

bool suspend() {
    return call_logind_method("Suspend");
}

static bool read_lock_on_sleep_toml(const std::filesystem::path& path, bool& out_val) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return false;

    std::ifstream f(path);
    if (!f.is_open()) return false;

    std::string line;
    while (std::getline(f, line)) {
        auto pos = line.find("lock_on_sleep");
        if (pos == std::string::npos) continue;
        auto hash = line.find('#');
        if (hash != std::string::npos && hash < pos) continue;
        auto eq = line.find('=', pos);
        if (eq == std::string::npos) continue;
        std::string rhs = line.substr(eq + 1);
        out_val = (rhs.find("true") != std::string::npos || rhs.find('1') != std::string::npos);
        return true;
    }
    return false;
}

bool is_lock_on_sleep_enabled() {
    bool enabled = true;
    read_lock_on_sleep_toml("/etc/tinexus/settings.toml", enabled);

    const char* xdg_cfg = std::getenv("XDG_CONFIG_HOME");
    if (xdg_cfg && *xdg_cfg) {
        read_lock_on_sleep_toml(std::filesystem::path(xdg_cfg) / "tinexus" / "settings.toml", enabled);
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        read_lock_on_sleep_toml(std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml", enabled);
    }
    return enabled;
}

bool logout() {
    // Terminate the user's session
    sd_bus *bus = nullptr;
    int r = sd_bus_open_system(&bus);
    if (r < 0) return false;

    sd_bus_error error = SD_BUS_ERROR_NULL;
    
    // First we need to get the current session ID, but to keep it simple, 
    // many login1 systems support "auto" or we can call TerminateSession on Manager.
    // For Tinexus, let's call TerminateSession with an empty string which often targets the caller's session.
    r = sd_bus_call_method(bus,
                           "org.freedesktop.login1",
                           "/org/freedesktop/login1",
                           "org.freedesktop.login1.Manager",
                           "TerminateSession",
                           &error,
                           nullptr,
                           "s",
                           "");

    if (r < 0) {
        log::error("Failed to terminate session: {}", error.message);
        sd_bus_error_free(&error);
    }
    
    sd_bus_flush_close_unref(bus);
    return r >= 0;
}

} // namespace tinexus::common::dbus_power
