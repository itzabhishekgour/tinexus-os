// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings/config_store.hpp"
#include "settings/schema_validator.hpp"
#include "common/AppearanceUtils.hpp"
#include "common/AtomicFile.hpp"
#include "common/logger.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace tinexus::settings {

ConfigStore& ConfigStore::instance() noexcept {
    static ConfigStore s_instance;
    return s_instance;
}

PlatformSettings ConfigStore::generate_defaults() const {
    return PlatformSettings{};
}

bool ConfigStore::load_settings(const std::filesystem::path& config_path) {
    log::info("ConfigStore: Loading configuration from '{}'", config_path.string());
    std::error_code ec;
    m_settings = generate_defaults();

    if (!std::filesystem::exists(config_path, ec)) {
        const std::filesystem::path sys_cfg("/etc/tinexus/settings.toml");
        if (config_path != sys_cfg && std::filesystem::exists(sys_cfg, ec)) {
            log::info("ConfigStore: Seeding '{}' from '/etc/tinexus/settings.toml'", config_path.string());
            load_settings(sys_cfg);
            save_settings_atomic(config_path);
            return true;
        }
        log::info("ConfigStore: Config file not found. Generating defaults...");
        save_settings_atomic(config_path);
        return true;
    }

    std::ifstream in(config_path);
    if (!in.is_open()) {
        return false;
    }

    auto trim = [](std::string s) {
        auto b = s.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) return std::string{};
        auto e = s.find_last_not_of(" \t\r\n");
        s = s.substr(b, e - b + 1);
        if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
            s = s.substr(1, s.size() - 2);
        }
        return s;
    };

    bool saw_wall_path = false;
    bool saw_light_path = false;
    bool saw_dark_path = false;
    bool saw_dock_hover_title = false;
    bool saw_dock_running_indicators = false;
    bool saw_legacy_dock_indicators = false;
    bool legacy_dock_indicators = true;
    std::string line;
    std::string section;
    while (std::getline(in, line)) {
        auto hash = line.find('#');
        if (hash != std::string::npos) {
            line = line.substr(0, hash);
        }
        line = trim(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            section = tinexus::common::detail::lower_copy(line.substr(1, line.size() - 2));
            continue;
        }

        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));

        try {
            if (key == "version") m_settings.version = static_cast<uint32_t>(std::stoul(val));
            else if (key == "theme" || key == "theme_mode") m_settings.theme = val;
            else if (key == "accent_color") m_settings.accent_color = val;
            else if (key == "accent_index") m_settings.accent_index = std::stoi(val);
            else if (key == "font_size_idx") m_settings.font_size_idx = std::clamp(std::stoi(val), 0, 3);
            else if (key == "blur_opacity") m_settings.blur_opacity = std::stof(val);
            else if (key == "wallpaper_path" || (key == "path" && (section == "wallpaper" || section == "personalization"))) {
                m_settings.wallpaper_path = val;
                saw_wall_path = true;
            }
            else if (key == "wallpaper_light_path") {
                m_settings.wallpaper_light_path = val;
                saw_light_path = true;
            }
            else if (key == "wallpaper_dark_path") {
                m_settings.wallpaper_dark_path = val;
                saw_dark_path = true;
            }
            else if (key == "mode" || key == "wallpaper_mode") m_settings.wallpaper_mode = val;
            else if (key == "selected_wallpaper_idx") m_settings.selected_wallpaper_idx = std::stoi(val);
            else if (key == "scale" || key == "display_scale") m_settings.display_scale = std::stof(val);
            else if (key == "display_scale_idx") m_settings.display_scale_idx = std::stoi(val);
            else if (key == "resolution") m_settings.resolution = val;
            else if (key == "refresh_mhz") m_settings.refresh_mhz = std::stoi(val);
            else if (key == "night_light_temp") m_settings.night_light_temp = std::clamp(std::stoi(val), 2700, 6500);
            else if (key == "night_light") m_settings.night_light = (val == "true" || val == "1");
            else if (key == "vrr_enabled") m_settings.vrr_enabled = (val == "true" || val == "1");
            else if (key == "ask_to_join") m_settings.ask_to_join_mode = std::stoi(val);
            else if (key == "screen_timeout_min") m_settings.screen_timeout_min = static_cast<uint32_t>(std::stoul(val));
            else if (key == "sleep_after_min" || key == "idle_sleep_timeout_mins") m_settings.idle_sleep_timeout_mins = static_cast<uint32_t>(std::stoul(val));
            else if (key == "power_profile_idx") m_settings.power_profile_idx = std::stoi(val);
            else if (key == "battery_pct_mode") m_settings.battery_pct_mode = std::stoi(val);
            else if (key == "clock_24h") m_settings.clock_24h = (val == "true" || val == "1");
            else if (key == "alttab_style") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                m_settings.alttab_style = (low == "stage") ? "stage" : "grid";
            }
            else if (key == "reduced_motion") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                m_settings.reduced_motion = (low == "true" || low == "1");
            }
            else if (key == "num_lock_startup") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                if (low == "on" || low == "off" || low == "last") {
                    m_settings.num_lock_startup = low;
                } else {
                    m_settings.num_lock_startup = "last";
                }
            }
            else if (key == "disable_while_typing") {
                std::string low = val;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                m_settings.disable_while_typing = !(low == "false" || low == "0" || low == "no");
            }
            else if (key == "lock_on_sleep") m_settings.lock_on_sleep = (val == "true" || val == "1");
            else if (key == "pam_auth") m_settings.pam_auth = (val == "true" || val == "1");
            else if (key == "clipboard_history_size") m_settings.clipboard_history_size = std::stoi(val);
            else if (key == "guard_enabled") m_settings.guard_enabled = (val == "true" || val == "1");
            else if (key == "sandbox_enabled") m_settings.sandbox_enabled = (val == "true" || val == "1");
            else if (key == "dock_icon_size") m_settings.dock_icon_size = std::clamp(std::stoi(val), 36, 72);
            else if (key == "dock_magnification") m_settings.dock_magnification = (val == "true" || val == "1");
            else if (key == "dock_magnify_scale") m_settings.dock_magnify_scale = std::clamp(std::stod(val), 1.0, 1.8);
            else if (key == "dock_auto_hide") m_settings.dock_auto_hide = (val == "true" || val == "1");
            else if (key == "dock_show_hover_title") {
                m_settings.dock_show_hover_title = (val == "true" || val == "1");
                saw_dock_hover_title = true;
            }
            else if (key == "dock_show_running_indicators") {
                m_settings.dock_show_running_indicators = (val == "true" || val == "1");
                saw_dock_running_indicators = true;
            }
            else if (key == "dock_show_indicators") {
                legacy_dock_indicators = (val == "true" || val == "1");
                saw_legacy_dock_indicators = true;
            }
        } catch (...) {}
    }

    // D-020 migration: existing users with legacy dock_show_indicators=false keep
    // hover titles OFF, while running indicators default back ON.
    if (!saw_dock_hover_title) {
        m_settings.dock_show_hover_title = saw_legacy_dock_indicators ? legacy_dock_indicators : true;
    }
    if (!saw_dock_running_indicators) {
        m_settings.dock_show_running_indicators = true;
    }
    m_settings.dock_show_indicators = m_settings.dock_show_hover_title;

    const bool dm = tinexus::common::resolve_dark_mode_for_theme(m_settings.theme);
    m_settings.accent_index = std::clamp(m_settings.accent_index, 0,
                                         static_cast<int>(tinexus::common::kTinexusAccentSwatches.size()) - 1);
    m_settings.accent_color = tinexus::common::accent_variant(m_settings.accent_index, dm).primary;

    if (saw_wall_path && !saw_light_path && !saw_dark_path) {
        m_settings.wallpaper_light_path = m_settings.wallpaper_path;
        m_settings.wallpaper_dark_path = m_settings.wallpaper_path;
    } else {
        if (m_settings.wallpaper_light_path.empty()) {
            m_settings.wallpaper_light_path = !m_settings.wallpaper_path.empty()
                ? m_settings.wallpaper_path
                : tinexus::common::resolve_default_wallpaper_path(false);
        }
        if (m_settings.wallpaper_dark_path.empty()) {
            m_settings.wallpaper_dark_path = !m_settings.wallpaper_path.empty()
                ? m_settings.wallpaper_path
                : tinexus::common::resolve_default_wallpaper_path(true);
        }
        const std::string& resolved = dm ? m_settings.wallpaper_dark_path : m_settings.wallpaper_light_path;
        if (!resolved.empty()) {
            m_settings.wallpaper_path = resolved;
        }
    }

    return true;
}

bool ConfigStore::save_settings_atomic(const std::filesystem::path& config_path) {
    log::info("ConfigStore: Executing atomic TOML write to '{}'...", config_path.string());

    std::error_code ec;
    const auto parent = config_path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            log::error("ConfigStore: Failed to create config dir '{}': {}", parent.string(), ec.message());
            return false;
        }
    }

    auto escape_toml = [](const std::string& raw) {
        std::string escaped;
        escaped.reserve(raw.size());
        for (char c : raw) {
            if (c == '\\' || c == '"') {
                escaped.push_back('\\');
            } else if (c == '\n' || c == '\r') {
                continue;
            }
            escaped.push_back(c);
        }
        return escaped;
    };

    std::ostringstream out;
    out << "version = " << m_settings.version << "\n"
        << "accent_index = " << m_settings.accent_index << "\n"
        << "font_size_idx = " << m_settings.font_size_idx << "\n"
        << "selected_wallpaper_idx = " << m_settings.selected_wallpaper_idx << "\n"
        << "wallpaper_path = \"" << escape_toml(m_settings.wallpaper_path) << "\"\n"
        << "wallpaper_light_path = \"" << escape_toml(m_settings.wallpaper_light_path) << "\"\n"
        << "wallpaper_dark_path = \"" << escape_toml(m_settings.wallpaper_dark_path) << "\"\n"
        << "theme_mode = \"" << escape_toml(m_settings.theme) << "\"\n"
        << "display_scale_idx = " << m_settings.display_scale_idx << "\n"
        << "resolution = \"" << escape_toml(m_settings.resolution) << "\"\n"
        << "refresh_mhz = " << m_settings.refresh_mhz << "\n"
        << "night_light = " << (m_settings.night_light ? "true" : "false") << "\n"
        << "night_light_temp = " << m_settings.night_light_temp << "\n"
        << "vrr_enabled = " << (m_settings.vrr_enabled ? "true" : "false") << "\n"
        << "ask_to_join = " << m_settings.ask_to_join_mode << "\n"
        << "screen_timeout_min = " << m_settings.screen_timeout_min << "\n"
        << "sleep_after_min = " << m_settings.idle_sleep_timeout_mins << "\n"
        << "power_profile_idx = " << m_settings.power_profile_idx << "\n"
        << "battery_pct_mode = " << m_settings.battery_pct_mode << "\n"
        << "clock_24h = " << (m_settings.clock_24h ? "true" : "false") << "\n"
        << "alttab_style = \"" << escape_toml(m_settings.alttab_style) << "\"\n"
        << "reduced_motion = " << (m_settings.reduced_motion ? "true" : "false") << "\n"
        << "num_lock_startup = \"" << escape_toml(m_settings.num_lock_startup) << "\"\n"
        << "disable_while_typing = " << (m_settings.disable_while_typing ? "true" : "false") << "\n"
        << "lock_on_sleep = " << (m_settings.lock_on_sleep ? "true" : "false") << "\n"
        << "pam_auth = " << (m_settings.pam_auth ? "true" : "false") << "\n"
        << "clipboard_history_size = " << m_settings.clipboard_history_size << "\n"
        << "guard_enabled = " << (m_settings.guard_enabled ? "true" : "false") << "\n"
        << "sandbox_enabled = " << (m_settings.sandbox_enabled ? "true" : "false") << "\n\n"
        << "[appearance]\n"
        << "theme = \"" << escape_toml(m_settings.theme) << "\"\n"
        << "accent_color = \"" << escape_toml(m_settings.accent_color) << "\"\n"
        << "font_size_idx = " << m_settings.font_size_idx << "\n"
        << "blur_opacity = " << m_settings.blur_opacity << "\n\n"
        << "[personalization]\n"
        << "wallpaper_path = \"" << escape_toml(m_settings.wallpaper_path) << "\"\n"
        << "wallpaper_light_path = \"" << escape_toml(m_settings.wallpaper_light_path) << "\"\n"
        << "wallpaper_dark_path = \"" << escape_toml(m_settings.wallpaper_dark_path) << "\"\n"
        << "wallpaper_mode = \"" << escape_toml(m_settings.wallpaper_mode) << "\"\n"
        << "selected_wallpaper_idx = " << m_settings.selected_wallpaper_idx << "\n\n"
        << "[wallpaper]\n"
        << "path = \"" << escape_toml(m_settings.wallpaper_path) << "\"\n"
        << "mode = \"" << escape_toml(m_settings.wallpaper_mode) << "\"\n\n"
        << "[display]\n"
        << "scale = " << m_settings.display_scale << "\n"
        << "resolution = \"" << escape_toml(m_settings.resolution) << "\"\n\n"
        << "[dock]\n"
        << "dock_icon_size = " << m_settings.dock_icon_size << "\n"
        << "dock_magnification = " << (m_settings.dock_magnification ? "true" : "false") << "\n"
        << "dock_magnify_scale = " << m_settings.dock_magnify_scale << "\n"
        << "dock_auto_hide = " << (m_settings.dock_auto_hide ? "true" : "false") << "\n"
        << "dock_show_hover_title = " << (m_settings.dock_show_hover_title ? "true" : "false") << "\n"
        << "dock_show_running_indicators = " << (m_settings.dock_show_running_indicators ? "true" : "false") << "\n"
        << "dock_show_indicators = " << (m_settings.dock_show_hover_title ? "true" : "false") << "\n";

    std::string write_err;
    if (!tinexus::common::write_file_atomic_locked(config_path, out.str(), &write_err, 0644)) {
        log::error("ConfigStore: Atomic write failed for '{}': {}", config_path.string(), write_err);
        return false;
    }

    log::info("ConfigStore: Atomic config update committed successfully.");
    return true;
}

} // namespace tinexus::settings
