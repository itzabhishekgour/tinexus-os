// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SETTINGS_CONFIG_STORE_HPP
#define TINEXUS_SETTINGS_CONFIG_STORE_HPP

#include <string>
#include <filesystem>

namespace tinexus::settings {

struct PlatformSettings {
    uint32_t version{1};

    // Appearance
    std::string theme{"dark"};
    std::string accent_color{"#4E88EB"};
    int accent_index{0};
    int font_size_idx{1};
    float blur_opacity{0.85f};

    // Wallpaper
    std::string wallpaper_path{"/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"};
    std::string wallpaper_light_path{"/usr/share/tinexus/wallpapers/tinexus-glass-light.png"};
    std::string wallpaper_dark_path{"/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"};
    std::string wallpaper_mode{"fill"};
    int selected_wallpaper_idx{0};

    // Display
    float display_scale{1.0f};
    int display_scale_idx{0};
    std::string resolution{"auto"};
    int refresh_mhz{0};
    bool night_light{false};
    int night_light_temp{4000};
    bool vrr_enabled{false};

    // Network
    int ask_to_join_mode{0};

    // Input
    std::string keymap{"us"};
    uint32_t key_repeat_delay{250};
    uint32_t key_repeat_rate{30};
    std::string num_lock_startup{"last"}; // "last" (first boot: on) | "on" | "off"
    bool disable_while_typing{true};      // libinput touchpad palm rejection while typing

    // Power & System
    uint32_t screen_timeout_min{15};
    uint32_t idle_sleep_timeout_mins{30};
    int power_profile_idx{1};
    int battery_pct_mode{2};
    bool clock_24h{false};
    std::string alttab_style{"grid"};
    bool reduced_motion{false};
    bool lock_on_sleep{true};
    bool pam_auth{true};
    int clipboard_history_size{50};

    // Security & Privacy
    bool guard_enabled{true};
    bool sandbox_enabled{true};

    // Dock
    int dock_icon_size{48};
    bool dock_magnification{true};
    double dock_magnify_scale{1.38};
    bool dock_auto_hide{false};
    bool dock_show_hover_title{true};
    bool dock_show_running_indicators{true};
    bool dock_show_indicators{true}; // legacy key mirrored to dock_show_hover_title
};

class ConfigStore {
public:
    static ConfigStore& instance() noexcept;

    ConfigStore() = default;
    ~ConfigStore() = default;

    bool load_settings(const std::filesystem::path& config_path);
    bool save_settings_atomic(const std::filesystem::path& config_path);
    PlatformSettings generate_defaults() const;

    [[nodiscard]] const PlatformSettings& get_settings() const noexcept { return m_settings; }
    void update_settings(const PlatformSettings& new_settings) { m_settings = new_settings; }

private:
    PlatformSettings m_settings;
};

} // namespace tinexus::settings

#endif // TINEXUS_SETTINGS_CONFIG_STORE_HPP
