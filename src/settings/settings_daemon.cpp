// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// settings_daemon.cpp — tinexus-settings
// ============================================================================
// Manages live platform configuration and broadcasts changes over D-Bus
// (io.tinexus.shell.Settings / io.tinexus.shell.Wallpaper) so all subscribed daemons
// (wallpaper, lock, shell) react instantly.
// ============================================================================
#include "settings/settings_daemon.hpp"
#include "settings/schema_validator.hpp"
#include "common/AppearanceUtils.hpp"
#include "common/logger.hpp"
#include "common/DBusNames.hpp"
#include "common/RuntimePaths.hpp"
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/display_protocol.hpp"

#include <systemd/sd-bus.h>

#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <cerrno>

namespace tinexus::settings {

// ─────────────────────────────────────────────────────────────────────────────
// Internal helpers — anonymous namespace, not part of public API
// ─────────────────────────────────────────────────────────────────────────────
namespace {

/// Resolve the settings.toml path cleanly, aligned with common::settings_toml_path().
[[nodiscard]] std::filesystem::path resolve_config_path() {
    return std::filesystem::path(tinexus::common::settings_toml_path());
}

void notify_compositor_settings_reload() {
    const std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0) {
        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
        if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
            tinexus::ipcd::protocol::Header hdr{};
            hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
            hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
            hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SETTINGS_RELOAD);
            hdr.payload_len = 0;
            ::send(fd, &hdr, sizeof(hdr), MSG_NOSIGNAL);
        }
        ::close(fd);
    }
}

} // anonymous namespace

// ─────────────────────────────────────────────────────────────────────────────
// Forward declarations of D-Bus methods
// ─────────────────────────────────────────────────────────────────────────────
static int method_get_value(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
static int method_set_value(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
static int method_get_all_settings(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
static int method_reload_config(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
static int method_set_wallpaper(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);

static const sd_bus_vtable settings_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetValue", "s", "v", method_get_value, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SetValue", "sv", "b", method_set_value, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetAllSettings", "", "a{sv}", method_get_all_settings, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ReloadConfig", "", "", method_reload_config, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SetWallpaper", "sybq", "b", method_set_wallpaper, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("ConfigChanged", "sv", 0),
    SD_BUS_SIGNAL("ThemeChanged", "s", 0),
    SD_BUS_VTABLE_END
};

static int method_get_value(sd_bus_message* m, void*, sd_bus_error*) {
    const char* key = nullptr;
    int r = sd_bus_message_read(m, "s", &key);
    if (r < 0) return r;

    auto settings = ConfigStore::instance().get_settings();
    std::string k = key ? key : "";
    std::transform(k.begin(), k.end(), k.begin(), ::tolower);

    sd_bus_message* reply = nullptr;
    r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) return r;

    if (k == "theme" || k == "theme_mode" || k == "currenttheme") {
        r = sd_bus_message_append(reply, "v", "s", settings.theme.c_str());
    } else if (k == "dark_mode") {
        const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
        r = sd_bus_message_append(reply, "v", "b", dm ? 1 : 0);
    } else if (k == "wallpaper" || k == "wallpaper_path" || k == "wallpaperpath") {
        r = sd_bus_message_append(reply, "v", "s", settings.wallpaper_path.c_str());
    } else if (k == "wallpaper_light_path") {
        r = sd_bus_message_append(reply, "v", "s", settings.wallpaper_light_path.c_str());
    } else if (k == "wallpaper_dark_path") {
        r = sd_bus_message_append(reply, "v", "s", settings.wallpaper_dark_path.c_str());
    } else if (k == "accent" || k == "accent_color" || k == "accentcolor") {
        const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
        const std::string resolved_hex = tinexus::common::accent_variant(settings.accent_index, dm).primary;
        r = sd_bus_message_append(reply, "v", "s", resolved_hex.c_str());
    } else if (k == "accent_index") {
        r = sd_bus_message_append(reply, "v", "i", settings.accent_index);
    } else if (k == "font_size_idx") {
        r = sd_bus_message_append(reply, "v", "i", settings.font_size_idx);
    } else if (k == "alttab_style") {
        r = sd_bus_message_append(reply, "v", "s", settings.alttab_style.c_str());
    } else if (k == "reduced_motion") {
        r = sd_bus_message_append(reply, "v", "b", settings.reduced_motion ? 1 : 0);
    } else if (k == "num_lock_startup") {
        r = sd_bus_message_append(reply, "v", "s", settings.num_lock_startup.c_str());
    } else if (k == "disable_while_typing") {
        r = sd_bus_message_append(reply, "v", "b", settings.disable_while_typing ? 1 : 0);
    } else if (k == "scale" || k == "display_scale" || k == "displayscale") {
        r = sd_bus_message_append(reply, "v", "d", static_cast<double>(settings.display_scale));
    } else if (k == "dock_icon_size") {
        r = sd_bus_message_append(reply, "v", "i", settings.dock_icon_size);
    } else if (k == "dock_magnification") {
        r = sd_bus_message_append(reply, "v", "b", settings.dock_magnification ? 1 : 0);
    } else if (k == "dock_magnify_scale") {
        r = sd_bus_message_append(reply, "v", "d", settings.dock_magnify_scale);
    } else if (k == "dock_auto_hide") {
        r = sd_bus_message_append(reply, "v", "b", settings.dock_auto_hide ? 1 : 0);
    } else if (k == "dock_show_hover_title") {
        r = sd_bus_message_append(reply, "v", "b", settings.dock_show_hover_title ? 1 : 0);
    } else if (k == "dock_show_running_indicators") {
        r = sd_bus_message_append(reply, "v", "b", settings.dock_show_running_indicators ? 1 : 0);
    } else if (k == "dock_show_indicators") {
        r = sd_bus_message_append(reply, "v", "b", settings.dock_show_hover_title ? 1 : 0);
    } else {
        r = sd_bus_message_append(reply, "v", "s", "");
    }

    if (r < 0) {
        sd_bus_message_unref(reply);
        return r;
    }
    r = sd_bus_send(nullptr, reply, nullptr);
    sd_bus_message_unref(reply);
    return (r < 0) ? r : 1;
}

static int method_set_value(sd_bus_message* m, void*, sd_bus_error*) {
    const char* key = nullptr;
    int r = sd_bus_message_read(m, "s", &key);
    if (r < 0) return r;

    r = sd_bus_message_enter_container(m, SD_BUS_TYPE_VARIANT, nullptr);
    if (r < 0) return r;

    char type = 0;
    const char* contents = nullptr;
    r = sd_bus_message_peek_type(m, &type, &contents);
    if (r < 0) return r;

    auto settings = ConfigStore::instance().get_settings();
    const auto prev_settings = settings;
    std::string k = key ? key : "";
    std::transform(k.begin(), k.end(), k.begin(), ::tolower);

    bool theme_switched_wallpaper = false;
    std::string switched_wallpaper_path;
    bool switched_wallpaper_dynamic = false;
    uint8_t switched_wallpaper_mode = 0;

    auto apply_theme_value = [&](std::string_view val) {
        std::string norm;
        const bool dm = tinexus::common::resolve_dark_mode_for_theme(val, &norm);
        settings.theme = norm;
        settings.accent_color = tinexus::common::accent_variant(settings.accent_index, dm).primary;
        if (settings.wallpaper_light_path.empty() && settings.wallpaper_dark_path.empty()) {
            settings.wallpaper_light_path = tinexus::common::resolve_default_wallpaper_path(false);
            settings.wallpaper_dark_path = tinexus::common::resolve_default_wallpaper_path(true);
        }
        const std::string& candidate = dm ? settings.wallpaper_dark_path : settings.wallpaper_light_path;
        const std::string resolved = !candidate.empty() ? candidate : settings.wallpaper_path;
        switched_wallpaper_dynamic = (!settings.wallpaper_light_path.empty() &&
                                      !settings.wallpaper_dark_path.empty() &&
                                      settings.wallpaper_light_path != settings.wallpaper_dark_path);
        if (!resolved.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(resolved, ec) && !ec) {
                const bool changed_path = (resolved != settings.wallpaper_path);
                settings.wallpaper_path = resolved;
                if (changed_path || switched_wallpaper_dynamic) {
                    switched_wallpaper_path = resolved;
                    theme_switched_wallpaper = true;
                    if (settings.wallpaper_mode == "fit") switched_wallpaper_mode = 1;
                    else if (settings.wallpaper_mode == "center") switched_wallpaper_mode = 2;
                    else if (settings.wallpaper_mode == "tile") switched_wallpaper_mode = 3;
                    else if (settings.wallpaper_mode == "stretch") switched_wallpaper_mode = 4;
                }
            }
        }
    };

    if (type == SD_BUS_TYPE_STRING) {
        const char* val = nullptr;
        sd_bus_message_read(m, "s", &val);
        if (val) {
            if (k == "theme" || k == "theme_mode" || k == "currenttheme") {
                apply_theme_value(val);
            } else if (k == "wallpaper_light_path") {
                settings.wallpaper_light_path = val;
                const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
                if (!dm && val[0] != '\0') {
                    settings.wallpaper_path = val;
                }
            } else if (k == "wallpaper_dark_path") {
                settings.wallpaper_dark_path = val;
                const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
                if (dm && val[0] != '\0') {
                    settings.wallpaper_path = val;
                }
            } else if (k == "wallpaper" || k == "wallpaper_path" || k == "wallpaperpath") {
                settings.wallpaper_path = val;
                const bool is_dyn = (!settings.wallpaper_light_path.empty() &&
                                     !settings.wallpaper_dark_path.empty() &&
                                     settings.wallpaper_light_path != settings.wallpaper_dark_path);
                const uint8_t cur_mode_idx = tinexus::common::wallpaper_mode_index(settings.wallpaper_mode);
                ConfigStore::instance().update_settings(settings);
                SettingsDaemon::instance().update_wallpaper(val, cur_mode_idx, 250, is_dyn);
                settings = ConfigStore::instance().get_settings();
            } else if (k == "wallpaper_mode" || k == "mode") {
                settings.wallpaper_mode = tinexus::common::normalize_wallpaper_mode(val);
            } else if (k == "accent" || k == "accent_color" || k == "accentcolor") {
                const int idx = tinexus::common::resolve_accent_index(val);
                const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
                settings.accent_index = idx;
                settings.accent_color = tinexus::common::accent_variant(idx, dm).primary;
            } else if (k == "resolution") {
                settings.resolution = val;
            } else if (k == "alttab_style") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                settings.alttab_style = (low == "stage") ? "stage" : "grid";
            } else if (k == "num_lock_startup") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                if (low == "on" || low == "off" || low == "last") {
                    settings.num_lock_startup = low;
                } else {
                    settings.num_lock_startup = "last";
                }
            }
        }
    } else if (type == SD_BUS_TYPE_DOUBLE) {
        double val = 1.0;
        sd_bus_message_read(m, "d", &val);
        if (k == "scale" || k == "display_scale") {
            settings.display_scale = static_cast<float>(val);
        } else if (k == "dock_magnify_scale") {
            settings.dock_magnify_scale = std::clamp(val, 1.0, 1.8);
        }
    } else if (type == SD_BUS_TYPE_INT32 || type == SD_BUS_TYPE_UINT32) {
        int32_t val = 0;
        sd_bus_message_read(m, (type == SD_BUS_TYPE_UINT32) ? "u" : "i", &val);
        if (k == "accent_index") {
            const int idx = std::clamp(val, 0, static_cast<int>(tinexus::common::kTinexusAccentSwatches.size()) - 1);
            const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
            settings.accent_index = idx;
            settings.accent_color = tinexus::common::accent_variant(idx, dm).primary;
        }
        else if (k == "selected_wallpaper_idx") settings.selected_wallpaper_idx = val;
        else if (k == "font_size_idx") settings.font_size_idx = std::clamp(val, 0, 3);
        else if (k == "display_scale_idx") {
            settings.display_scale_idx = val;
            static constexpr float scales[] = {1.0f, 1.25f, 1.5f, 2.0f};
            if (val >= 0 && val < 4) settings.display_scale = scales[val];
        } else if (k == "refresh_mhz") settings.refresh_mhz = std::max(0, val);
        else if (k == "ask_to_join") settings.ask_to_join_mode = std::clamp(val, 0, 2);
        else if (k == "screen_timeout_min") settings.screen_timeout_min = static_cast<uint32_t>(std::max(1, val));
        else if (k == "sleep_after_min") settings.idle_sleep_timeout_mins = static_cast<uint32_t>(std::max(5, val));
        else if (k == "power_profile_idx") settings.power_profile_idx = val;
        else if (k == "battery_pct_mode") settings.battery_pct_mode = std::clamp(val, 0, 2);
        else if (k == "night_light_temp") settings.night_light_temp = std::clamp(val, 2700, 6500);
        else if (k == "clipboard_history_size") settings.clipboard_history_size = val;
        else if (k == "dock_icon_size") settings.dock_icon_size = std::clamp(val, 36, 72);
    } else if (type == SD_BUS_TYPE_BOOLEAN) {
        int val = 0;
        sd_bus_message_read(m, "b", &val);
        const bool b = (val != 0);
        if (k == "dark_mode") {
            apply_theme_value(b ? "Dark" : "Light");
        }
        else if (k == "night_light") settings.night_light = b;
        else if (k == "vrr_enabled") settings.vrr_enabled = b;
        else if (k == "lock_on_sleep") settings.lock_on_sleep = b;
        else if (k == "clock_24h") settings.clock_24h = b;
        else if (k == "reduced_motion") settings.reduced_motion = b;
        else if (k == "disable_while_typing") settings.disable_while_typing = b;
        else if (k == "pam_auth") settings.pam_auth = b;
        else if (k == "guard_enabled") settings.guard_enabled = b;
        else if (k == "sandbox_enabled") settings.sandbox_enabled = b;
        else if (k == "dock_magnification") settings.dock_magnification = b;
        else if (k == "dock_auto_hide") settings.dock_auto_hide = b;
        else if (k == "dock_show_hover_title") { settings.dock_show_hover_title = b; settings.dock_show_indicators = b; }
        else if (k == "dock_show_running_indicators") settings.dock_show_running_indicators = b;
        else if (k == "dock_show_indicators") { settings.dock_show_hover_title = b; settings.dock_show_indicators = b; }
    }
    sd_bus_message_exit_container(m);

    if (k == "night_light_temp" && settings.night_light_temp == prev_settings.night_light_temp) {
        return sd_bus_reply_method_return(m, "b", 1);
    }
    if (k == "night_light" && settings.night_light == prev_settings.night_light) {
        return sd_bus_reply_method_return(m, "b", 1);
    }

    ConfigStore::instance().update_settings(settings);
    ConfigStore::instance().save_settings_atomic(resolve_config_path());

    const bool is_theme_key = (k == "theme" || k == "theme_mode" || k == "currenttheme" || k == "dark_mode");
    const bool is_accent_key = (k == "accent" || k == "accent_color" || k == "accentcolor" || k == "accent_index");
    if (is_theme_key) {
        const bool effective_dark = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
        tinexus::common::sync_system_portal_theme(effective_dark);
    }

    if (theme_switched_wallpaper) {
        tinexus::common::write_current_wallpaper_runtime(switched_wallpaper_path);
        SettingsDaemon::instance().update_wallpaper(switched_wallpaper_path,
                                                    switched_wallpaper_mode,
                                                    250,
                                                    switched_wallpaper_dynamic);
    }

    SettingsDaemon::instance().broadcast_settings_changed(k);
    if (is_theme_key) {
        SettingsDaemon::instance().broadcast_settings_changed("theme");
        SettingsDaemon::instance().broadcast_settings_changed("accent_color");
        if (theme_switched_wallpaper) {
            SettingsDaemon::instance().broadcast_settings_changed("wallpaper_path");
        }
    }

    if (k == "screen_timeout_min" || k == "sleep_after_min" || k == "lock_on_sleep" || is_theme_key || is_accent_key) {
        notify_compositor_settings_reload();
    }

    return sd_bus_reply_method_return(m, "b", 1);
}

static int method_set_wallpaper(sd_bus_message* m, void*, sd_bus_error*) {
    const char* path = nullptr;
    uint8_t mode = 0;
    int dynamic = 0;
    uint16_t fade_ms = 500;

    int r = sd_bus_message_read(m, "sybq", &path, &mode, &dynamic, &fade_ms);
    if (r < 0) return r;

    bool ok = SettingsDaemon::instance().update_wallpaper(path ? path : "", mode, fade_ms, dynamic != 0);
    return sd_bus_reply_method_return(m, "b", ok ? 1 : 0);
}

static int method_get_all_settings(sd_bus_message* m, void*, sd_bus_error*) {
    sd_bus_message* reply = nullptr;
    int r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) return r;

    r = sd_bus_message_open_container(reply, SD_BUS_TYPE_ARRAY, "{sv}");
    if (r < 0) {
        sd_bus_message_unref(reply);
        return r;
    }

    auto s = ConfigStore::instance().get_settings();

    auto append_entry_s = [&](const char* k, const std::string& val) -> int {
        int rc = sd_bus_message_open_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sv");
        if (rc < 0) return rc;
        rc = sd_bus_message_append(reply, "s", k);
        if (rc < 0) return rc;
        rc = sd_bus_message_open_container(reply, SD_BUS_TYPE_VARIANT, "s");
        if (rc < 0) return rc;
        rc = sd_bus_message_append(reply, "s", val.c_str());
        if (rc < 0) return rc;
        rc = sd_bus_message_close_container(reply);
        if (rc < 0) return rc;
        return sd_bus_message_close_container(reply);
    };

    auto append_entry_d = [&](const char* k, double val) -> int {
        int rc = sd_bus_message_open_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sv");
        if (rc < 0) return rc;
        rc = sd_bus_message_append(reply, "s", k);
        if (rc < 0) return rc;
        rc = sd_bus_message_open_container(reply, SD_BUS_TYPE_VARIANT, "d");
        if (rc < 0) return rc;
        rc = sd_bus_message_append(reply, "d", val);
        if (rc < 0) return rc;
        rc = sd_bus_message_close_container(reply);
        if (rc < 0) return rc;
        return sd_bus_message_close_container(reply);
    };

    if ((r = append_entry_s("theme", s.theme)) < 0 ||
        (r = append_entry_s("accent_color", s.accent_color)) < 0 ||
        (r = append_entry_s("wallpaper_path", s.wallpaper_path)) < 0 ||
        (r = append_entry_s("wallpaper_light_path", s.wallpaper_light_path)) < 0 ||
        (r = append_entry_s("wallpaper_dark_path", s.wallpaper_dark_path)) < 0 ||
        (r = append_entry_s("wallpaper_mode", s.wallpaper_mode)) < 0 ||
        (r = append_entry_s("alttab_style", s.alttab_style)) < 0 ||
        (r = append_entry_s("num_lock_startup", s.num_lock_startup)) < 0 ||
        (r = append_entry_d("display_scale", static_cast<double>(s.display_scale))) < 0 ||
        (r = sd_bus_message_close_container(reply)) < 0) {
        sd_bus_message_unref(reply);
        return r;
    }

    r = sd_bus_send(nullptr, reply, nullptr);
    sd_bus_message_unref(reply);
    return (r < 0) ? r : 1;
}

static int method_reload_config(sd_bus_message* m, void*, sd_bus_error*) {
    ConfigStore::instance().load_settings(resolve_config_path());
    SettingsDaemon::instance().broadcast_settings_changed("all");
    return sd_bus_reply_method_return(m, "");
}

// ─────────────────────────────────────────────────────────────────────────────
// SettingsDaemon — public interface
// ─────────────────────────────────────────────────────────────────────────────

SettingsDaemon& SettingsDaemon::instance() noexcept {
    static SettingsDaemon s_instance;
    return s_instance;
}

bool SettingsDaemon::initialize(const std::filesystem::path& config_path) {
    log::info("SettingsDaemon: Initializing with config '{}'...", config_path.string());
    const bool ok = ConfigStore::instance().load_settings(config_path);
    const auto st = ConfigStore::instance().get_settings();
    tinexus::common::sync_system_portal_theme(tinexus::common::resolve_dark_mode_for_theme(st.theme));
    return ok;
}

bool SettingsDaemon::start_dbus_service() {
    int r = sd_bus_open_user(&m_bus);
    if (r < 0 || !m_bus) {
        log::error("SettingsDaemon: Failed to connect to session bus: {}", std::strerror(-r));
        return false;
    }

    r = sd_bus_add_object_vtable(m_bus, &m_slot_io,
                                 tinexus::common::dbus::path::Settings,
                                 tinexus::common::dbus::interface::Settings,
                                 settings_vtable, this);
    if (r < 0) {
        log::error("SettingsDaemon: Failed to add {} vtable: {}",
                   tinexus::common::dbus::path::Settings, std::strerror(-r));
        stop_dbus_service();
        return false;
    }

    // Legacy paths and interfaces for backward compatibility
    sd_bus_add_object_vtable(m_bus, &m_slot_root,
                             tinexus::common::dbus::legacy::SettingsPath,
                             tinexus::common::dbus::legacy::Settings,
                             settings_vtable, this);
    sd_bus_add_object_vtable(m_bus, nullptr,
                             "/Settings",
                             tinexus::common::dbus::legacy::Settings,
                             settings_vtable, this);

    r = sd_bus_request_name(m_bus, tinexus::common::dbus::service::Settings, 0);
    if (r < 0) {
        log::warn("SettingsDaemon: Failed to acquire '{}': {}",
                  tinexus::common::dbus::service::Settings, std::strerror(-r));
    } else {
        log::info("SettingsDaemon: Acquired D-Bus service '{}'",
                  tinexus::common::dbus::service::Settings);
    }

    // Also acquire legacy service name
    sd_bus_request_name(m_bus, tinexus::common::dbus::legacy::Settings, 0);
    return true;
}

void SettingsDaemon::stop_dbus_service() {
    if (m_slot_root) { sd_bus_slot_unref(m_slot_root); m_slot_root = nullptr; }
    if (m_slot_io)   { sd_bus_slot_unref(m_slot_io);   m_slot_io = nullptr; }
    if (m_bus)       { sd_bus_flush_close_unref(m_bus); m_bus = nullptr; }
}

void SettingsDaemon::run() {
    m_running = true;
    log::info("[settings] Entering sd-bus event loop...");
    auto initial = ConfigStore::instance().get_settings();
    bool last_effective_dark = tinexus::common::resolve_dark_mode_for_theme(initial.theme);

    while (m_running && m_bus) {
        int r = sd_bus_process(m_bus, nullptr);
        if (r < 0) {
            log::error("[settings] Error processing bus: {}", std::strerror(-r));
            break;
        }
        if (r > 0) continue;

        auto cur = ConfigStore::instance().get_settings();
        const std::string low_theme = tinexus::common::detail::lower_copy(cur.theme);
        if (low_theme == "auto") {
            const bool now_dark = tinexus::common::resolve_dark_mode_for_theme(cur.theme);
            if (now_dark != last_effective_dark) {
                last_effective_dark = now_dark;
                cur.accent_color = tinexus::common::accent_variant(cur.accent_index, now_dark).primary;
                const std::string& resolved_wall = now_dark ? cur.wallpaper_dark_path : cur.wallpaper_light_path;
                bool wall_switched = false;
                std::error_code ec;
                if (!resolved_wall.empty() && resolved_wall != cur.wallpaper_path &&
                    std::filesystem::exists(resolved_wall, ec) && !ec) {
                    cur.wallpaper_path = resolved_wall;
                    wall_switched = true;
                }
                ConfigStore::instance().update_settings(cur);
                ConfigStore::instance().save_settings_atomic(resolve_config_path());
                tinexus::common::sync_system_portal_theme(now_dark);
                if (wall_switched) {
                    tinexus::common::write_current_wallpaper_runtime(cur.wallpaper_path);
                    const bool is_dyn = (!cur.wallpaper_light_path.empty() &&
                                         !cur.wallpaper_dark_path.empty() &&
                                         cur.wallpaper_light_path != cur.wallpaper_dark_path);
                    update_wallpaper(cur.wallpaper_path, 0, 250, is_dyn);
                }
                broadcast_settings_changed("theme");
                notify_compositor_settings_reload();
            }
        } else {
            last_effective_dark = tinexus::common::resolve_dark_mode_for_theme(cur.theme);
        }

        const uint64_t wait_usec = (low_theme == "auto") ? (30ULL * 1000000ULL) : static_cast<uint64_t>(-1);
        r = sd_bus_wait(m_bus, wait_usec);
        if (r < 0 && -r != EINTR) {
            log::error("[settings] Error waiting on bus: {}", std::strerror(-r));
            break;
        }
    }
    stop_dbus_service();
    log::info("[settings] SettingsDaemon event loop exited.");
}

void SettingsDaemon::stop() {
    m_running = false;
}

void SettingsDaemon::broadcast_settings_changed(const std::string& category) {
    log::info("[settings] Broadcasting settings change for category '{}' via D-Bus", category);

    sd_bus* bus = m_bus;
    bool opened_temp = false;
    if (!bus) {
        int r = sd_bus_open_user(&bus);
        if (r < 0 || !bus) {
            log::warn("[settings] Failed to connect to user session bus: {} (settings change not broadcast)",
                      std::strerror(-r));
            return;
        }
        opened_temp = true;
    }

    auto settings = ConfigStore::instance().get_settings();
    auto emit_typed_signal = [&](const char* path, const char* iface) {
        if (category == "accent_index") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.accent_index);
        } else if (category == "font_size_idx") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.font_size_idx);
        } else if (category == "display_scale_idx") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.display_scale_idx);
        } else if (category == "battery_pct_mode") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.battery_pct_mode);
        } else if (category == "clock_24h") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.clock_24h ? 1 : 0);
        } else if (category == "alttab_style") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.alttab_style.c_str());
        } else if (category == "reduced_motion") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.reduced_motion ? 1 : 0);
        } else if (category == "num_lock_startup") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.num_lock_startup.c_str());
        } else if (category == "disable_while_typing") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.disable_while_typing ? 1 : 0);
        } else if (category == "power_profile_idx") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.power_profile_idx);
        } else if (category == "vrr_enabled") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.vrr_enabled ? 1 : 0);
        } else if (category == "night_light") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.night_light ? 1 : 0);
        } else if (category == "night_light_temp") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.night_light_temp);
        } else if (category == "dock_icon_size") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "i", settings.dock_icon_size);
        } else if (category == "dock_magnification") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.dock_magnification ? 1 : 0);
        } else if (category == "dock_magnify_scale") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "d", settings.dock_magnify_scale);
        } else if (category == "dock_auto_hide") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.dock_auto_hide ? 1 : 0);
        } else if (category == "dock_show_hover_title") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.dock_show_hover_title ? 1 : 0);
        } else if (category == "dock_show_running_indicators") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.dock_show_running_indicators ? 1 : 0);
        } else if (category == "dock_show_indicators") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "b", settings.dock_show_hover_title ? 1 : 0);
        } else if (category == "theme" || category == "theme_mode" || category == "currenttheme") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.theme.c_str());
        } else if (category == "wallpaper" || category == "wallpaper_path" || category == "wallpaperpath") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.wallpaper_path.c_str());
        } else if (category == "wallpaper_light_path") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.wallpaper_light_path.c_str());
        } else if (category == "wallpaper_dark_path") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.wallpaper_dark_path.c_str());
        } else if (category == "wallpaper_mode" || category == "mode") {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", settings.wallpaper_mode.c_str());
        } else if (category == "accent" || category == "accent_color" || category == "accentcolor") {
            const bool dm = tinexus::common::resolve_dark_mode_for_theme(settings.theme);
            const std::string resolved_hex = tinexus::common::accent_variant(settings.accent_index, dm).primary;
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", resolved_hex.c_str());
        } else {
            sd_bus_emit_signal(bus, path, iface, "ConfigChanged", "sv", category.c_str(), "s", category.c_str());
        }
    };

    // 1. Emit ConfigChanged signal on canonical path and legacy paths
    emit_typed_signal(tinexus::common::dbus::path::Settings, tinexus::common::dbus::interface::Settings);
    emit_typed_signal(tinexus::common::dbus::legacy::SettingsPath, tinexus::common::dbus::legacy::Settings);
    emit_typed_signal("/Settings", tinexus::common::dbus::legacy::Settings);

    // 2. If theme or accent changed, emit ThemeChanged signal
    if (category == "appearance" || category == "theme" || category == "theme_mode" ||
        category == "accent" || category == "accent_color" || category == "accent_index") {
        sd_bus_emit_signal(bus,
                           tinexus::common::dbus::path::Settings,
                           tinexus::common::dbus::interface::Settings,
                           "ThemeChanged",
                           "s",
                           settings.theme.c_str());

        sd_bus_emit_signal(bus,
                           tinexus::common::dbus::legacy::SettingsPath,
                           tinexus::common::dbus::legacy::Settings,
                           "ThemeChanged",
                           "s",
                           settings.theme.c_str());

        sd_bus_emit_signal(bus,
                           "/Settings",
                           tinexus::common::dbus::legacy::Settings,
                           "ThemeChanged",
                           "s",
                           settings.theme.c_str());

        log::info("[settings] ThemeChanged signal broadcast sent (theme='{}')", settings.theme);
    }

    if (opened_temp) {
        sd_bus_flush_close_unref(bus);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// update_wallpaper — live wallpaper change with instant D-Bus propagation
//
// Steps:
//  1. Validate path exists on disk (empty path = use dynamic schedule).
//  2. Update ConfigStore + atomically write settings.toml (write→fsync→rename).
//  3. Single authoritative trigger: Invoke io.tinexus.Wallpaper.SetWallpaper
//     method over session bus to command the renderer directly.
// ─────────────────────────────────────────────────────────────────────────────
bool SettingsDaemon::update_wallpaper(const std::string& new_path,
                                      uint8_t  mode,
                                      uint16_t fade_ms,
                                      bool     is_dynamic) {
    // 1. Validate — non-empty paths must exist on disk right now
    if (!new_path.empty()) {
        std::error_code ec;
        if (!std::filesystem::exists(new_path, ec) || ec) {
            log::error("[settings] update_wallpaper: path not found: '{}'", new_path);
            return false;
        }
    }

    // 2. Persist to ConfigStore and atomically write settings.toml
    auto settings = ConfigStore::instance().get_settings();
    if (!new_path.empty()) {
        settings.wallpaper_path = new_path;
        tinexus::common::write_current_wallpaper_runtime(new_path);
    }
    const char* mode_strings[] = {"fill", "fit", "center", "tile", "stretch"};
    settings.wallpaper_mode = (mode < 5) ? mode_strings[mode] : "fill";
    ConfigStore::instance().update_settings(settings);

    if (!ConfigStore::instance().save_settings_atomic(resolve_config_path())) {
        log::error("[settings] Atomic write of settings.toml failed after wallpaper change");
        return false;
    }

    // 3. Single authoritative trigger: Invoke Wallpaper.SetWallpaper
    sd_bus* bus = nullptr;
    int r = sd_bus_open_user(&bus);
    if (r < 0 || !bus) {
        log::warn("[settings] D-Bus session bus unreachable: {} "
                  "(settings saved, wallpaper will apply on next restart)",
                  std::strerror(-r));
        return true;
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    r = sd_bus_call_method(bus,
                           tinexus::common::dbus::service::Wallpaper,
                           tinexus::common::dbus::path::Wallpaper,
                           tinexus::common::dbus::interface::Wallpaper,
                           "SetWallpaper",
                           &error,
                           &reply,
                           "sybq",
                           new_path.c_str(),
                           mode,
                           is_dynamic ? 1 : 0,
                           fade_ms);
    if (r < 0) {
        // Fallback to legacy service if needed
        sd_bus_error_free(&error);
        if (reply) { sd_bus_message_unref(reply); reply = nullptr; }
        r = sd_bus_call_method(bus,
                               tinexus::common::dbus::legacy::Wallpaper,
                               tinexus::common::dbus::legacy::WallpaperPath,
                               tinexus::common::dbus::legacy::Wallpaper,
                               "SetWallpaper",
                               &error,
                               &reply,
                               "sybq",
                               new_path.c_str(),
                               mode,
                               is_dynamic ? 1 : 0,
                               fade_ms);
    }

    if (r < 0) {
        log::warn("[settings] SetWallpaper D-Bus call failed: {} "
                  "(wallpaper daemon may not be running yet; settings saved)",
                  error.message ? error.message : std::strerror(-r));
    } else {
        log::info("[settings] SetWallpaper invoked via D-Bus (path='{}', mode={}, fade_ms={}, dynamic={})",
                  new_path, mode, fade_ms, is_dynamic ? 1 : 0);
    }

    // Also broadcast ConfigChanged for UI binding
    sd_bus_emit_signal(bus,
                       tinexus::common::dbus::path::Settings,
                       tinexus::common::dbus::interface::Settings,
                       "ConfigChanged",
                       "sv",
                       "wallpaper",
                       "s", new_path.c_str());

    sd_bus_emit_signal(bus,
                       tinexus::common::dbus::legacy::SettingsPath,
                       tinexus::common::dbus::legacy::Settings,
                       "ConfigChanged",
                       "sv",
                       "wallpaper",
                       "s", new_path.c_str());

    sd_bus_error_free(&error);
    sd_bus_message_unref(reply);
    sd_bus_flush_close_unref(bus);

    return true;
}

bool SettingsDaemon::update_theme(const std::string& new_theme) {
    if (!SchemaValidator::validate_theme(new_theme)) {
        log::error("SettingsDaemon: Invalid theme '{}' rejected by SchemaValidator", new_theme);
        return false;
    }

    auto settings = ConfigStore::instance().get_settings();
    settings.theme = new_theme;
    const bool dm = tinexus::common::resolve_dark_mode_for_theme(new_theme);
    settings.accent_color = tinexus::common::accent_variant(settings.accent_index, dm).primary;
    const std::string& candidate = dm ? settings.wallpaper_dark_path : settings.wallpaper_light_path;
    if (!candidate.empty()) {
        settings.wallpaper_path = candidate;
    }
    ConfigStore::instance().update_settings(settings);

    if (ConfigStore::instance().save_settings_atomic(resolve_config_path())) {
        broadcast_settings_changed("appearance");
        return true;
    }
    return false;
}

bool SettingsDaemon::update_scale(float new_scale) {
    if (!SchemaValidator::validate_scale(new_scale)) {
        log::error("SettingsDaemon: Invalid scale '{}' rejected by SchemaValidator", new_scale);
        return false;
    }

    auto settings = ConfigStore::instance().get_settings();
    settings.display_scale = new_scale;
    ConfigStore::instance().update_settings(settings);

    if (ConfigStore::instance().save_settings_atomic(resolve_config_path())) {
        broadcast_settings_changed("display");
        return true;
    }
    return false;
}

} // namespace tinexus::settings
