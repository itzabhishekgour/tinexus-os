// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

WlrootsBackend::TouchpadPreferences WlrootsBackend::load_touchpad_preferences() {
        TouchpadPreferences prefs;
        std::vector<std::filesystem::path> candidates;
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
            candidates.emplace_back(std::filesystem::path(xdg) / "tinexus" / "settings.toml");
        }
        if (const char* home = std::getenv("HOME"); home && *home) {
            candidates.emplace_back(std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml");
        }
        candidates.emplace_back("/etc/tinexus/settings.toml");

        auto parse_bool = [](const std::string& val, bool& out) {
            if (val == "true" || val == "1" || val == "yes") {
                out = true;
                return true;
            }
            if (val == "false" || val == "0" || val == "no") {
                out = false;
                return true;
            }
            return false;
        };

        for (const auto& path : candidates) {
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) continue;
            std::ifstream in(path);
            if (!in.is_open()) continue;
            std::string line;
            while (std::getline(in, line)) {
                const auto hash = line.find('#');
                if (hash != std::string::npos) line.erase(hash);
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                auto trim = [](std::string s) {
                    const size_t a = s.find_first_not_of(" \t\r\n");
                    if (a == std::string::npos) return std::string{};
                    const size_t b = s.find_last_not_of(" \t\r\n");
                    return s.substr(a, b - a + 1);
                };
                const std::string key = trim(line.substr(0, eq));
                const std::string val = trim(line.substr(eq + 1));
                if (key == "tap_to_click") {
                    parse_bool(val, prefs.tap_to_click);
                } else if (key == "natural_scroll") {
                    parse_bool(val, prefs.natural_scroll);
                } else if (key == "disable_while_typing") {
                    parse_bool(val, prefs.disable_while_typing);
                }
            }
            break;
        }
        return prefs;
    }

void WlrootsBackend::configure_pointer_device(struct wlr_input_device* device) {
        if (!device || !wlr_input_device_is_libinput(device)) {
            return;
        }
        struct libinput_device* li_dev = wlr_libinput_get_device_handle(device);
        if (!li_dev) {
            return;
        }
        const int finger_count = libinput_device_config_tap_get_finger_count(li_dev);
        if (finger_count <= 0) {
            return; // External mice and trackballs are left untouched.
        }

        const TouchpadPreferences prefs = load_touchpad_preferences();
        const enum libinput_config_status tap_st = libinput_device_config_tap_set_enabled(
            li_dev, prefs.tap_to_click ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
        const enum libinput_config_status map_st = libinput_device_config_tap_set_button_map(
            li_dev, LIBINPUT_CONFIG_TAP_MAP_LRM);
        const enum libinput_config_status drag_st = libinput_device_config_tap_set_drag_enabled(
            li_dev, LIBINPUT_CONFIG_DRAG_ENABLED);

        bool nat_applied = false;
        if (libinput_device_config_scroll_has_natural_scroll(li_dev)) {
            const enum libinput_config_status nat_st =
                libinput_device_config_scroll_set_natural_scroll_enabled(li_dev, prefs.natural_scroll ? 1 : 0);
            nat_applied = (nat_st == LIBINPUT_CONFIG_STATUS_SUCCESS);
        }

        const bool dwt_avail = libinput_device_config_dwt_is_available(li_dev) != 0;
        enum libinput_config_status dwt_st = LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
        if (dwt_avail) {
            dwt_st = libinput_device_config_dwt_set_enabled(
                li_dev, prefs.disable_while_typing ? LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED);
        }

        const char* dev_name = libinput_device_get_name(li_dev);
        log::info("[Input] Touchpad '{}' ({} fingers): tap={} (status={}), map=LRM (status={}), drag=enabled (status={}), natural_scroll={} (applied={}), dwt={} (avail={}, status={})",
                  dev_name ? dev_name : "unknown",
                  finger_count,
                  prefs.tap_to_click ? "enabled" : "disabled",
                  static_cast<int>(tap_st),
                  static_cast<int>(map_st),
                  static_cast<int>(drag_st),
                  prefs.natural_scroll ? "enabled" : "disabled",
                  nat_applied ? "yes" : "no",
                  prefs.disable_while_typing ? "enabled" : "disabled",
                  dwt_avail ? "yes" : "no",
                  static_cast<int>(dwt_st));
    }

} // namespace tinexus::comp
