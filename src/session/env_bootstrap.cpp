// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/env_bootstrap.hpp"
#include "common/logger.hpp"
#include <cstdlib>
#include <sys/vfs.h>

namespace tinexus::session {

bool is_overlayfs_root() noexcept {
    struct statfs st{};
    if (::statfs("/", &st) != 0) {
        return false;
    }
    constexpr unsigned long kOverlayFsSuperMagic = 0x794c7630UL;
    return static_cast<unsigned long>(st.f_type) == kOverlayFsSuperMagic;
}

EnvironmentBootstrapper& EnvironmentBootstrapper::instance() noexcept {
    static EnvironmentBootstrapper s_instance;
    return s_instance;
}

bool EnvironmentBootstrapper::bootstrap_environment() {
    return EnvBootstrap::apply_environment();
}

std::unordered_map<std::string, std::string> EnvironmentBootstrapper::get_environment_map() const {
    const char* cur_wl = std::getenv("WAYLAND_DISPLAY");
    std::unordered_map<std::string, std::string> env = {
        {"XDG_SESSION_TYPE", "wayland"},
        {"XDG_CURRENT_DESKTOP", "Tinexus:wlroots"},
        {"DESKTOP_SESSION", "tinexus"},
        {"QT_QPA_PLATFORMTHEME", "qt5ct"},
        {"WAYLAND_DISPLAY", (cur_wl && *cur_wl) ? cur_wl : "wayland-0"}
    };
    if (is_overlayfs_root()) {
        env.emplace("GLYCIN_NO_SANDBOX", "1");
    }
    return env;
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
    if (is_overlayfs_root()) {
        setenv("GLYCIN_NO_SANDBOX", "1", 1);
    } else {
        unsetenv("GLYCIN_NO_SANDBOX");
    }
    setenv("QT_QPA_PLATFORMTHEME", "qt5ct", 0);
    // Use xdg-desktop-portal file chooser in GTK/Chromium apps unless user overrode it
    setenv("GTK_USE_PORTAL", "1", 0);

    log::info("EnvBootstrap: Environment exported (XDG_SESSION_TYPE=wayland, XDG_CURRENT_DESKTOP=Tinexus:wlroots)");
    return true;
}

} // namespace tinexus::session
