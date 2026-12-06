// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/env_bootstrap.hpp"
#include "common/logger.hpp"
#include <cstdlib>

namespace tinexus::session {

EnvironmentBootstrapper& EnvironmentBootstrapper::instance() noexcept {
    static EnvironmentBootstrapper s_instance;
    return s_instance;
}

bool EnvironmentBootstrapper::bootstrap_environment() {
    return EnvBootstrap::apply_environment();
}

std::unordered_map<std::string, std::string> EnvironmentBootstrapper::get_environment_map() const {
    const char* cur_wl = std::getenv("WAYLAND_DISPLAY");
    return {
        {"XDG_SESSION_TYPE", "wayland"},
        {"XDG_CURRENT_DESKTOP", "Tinexus:wlroots"},
        {"DESKTOP_SESSION", "tinexus"},
        {"GLYCIN_NO_SANDBOX", "1"},
        {"QT_QPA_PLATFORMTHEME", "qt5ct"},
        {"WAYLAND_DISPLAY", (cur_wl && *cur_wl) ? cur_wl : "wayland-0"}
    };
}

void EnvironmentBootstrapper::print_environment() const {
    log::info("XDG Environment Map:");
    for (const auto& [k, v] : get_environment_map()) {
        log::info("  {}={}", k, v);
    }
}

bool EnvBootstrap::apply_environment() {
    log::info("EnvBootstrap: Exporting XDG session environment variables...");

    setenv("XDG_SESSION_TYPE", "wayland", 1);
    setenv("XDG_CURRENT_DESKTOP", "Tinexus:wlroots", 1);
    setenv("DESKTOP_SESSION", "tinexus", 1);
    const char* cur_wl = std::getenv("WAYLAND_DISPLAY");
    if (!cur_wl || !*cur_wl) {
        setenv("WAYLAND_DISPLAY", "wayland-0", 1);
    }
    setenv("XDG_SESSION_CLASS", "user", 1);
    setenv("XDG_SESSION_DESKTOP", "tinexus", 1);
    setenv("GLYCIN_NO_SANDBOX", "1", 1);
    setenv("QT_QPA_PLATFORMTHEME", "qt5ct", 0);

    log::info("EnvBootstrap: Environment exported (XDG_SESSION_TYPE=wayland, XDG_CURRENT_DESKTOP=Tinexus:wlroots)");
    return true;
}

} // namespace tinexus::session
