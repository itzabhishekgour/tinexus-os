// SPDX-License-Identifier: GPL-2.0-or-later
// Regression test: every key emitted by SettingsBridge::saveConfig() must survive
// ConfigStore::load_settings() + ConfigStore::save_settings_atomic() without being
// lost or altered. Uses a temporary directory only — never touches user settings.

#include "settings/config_store.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string unquote(const std::string& s) {
    std::string t = trim(s);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::map<std::string, std::string> parse_toml_kv(const fs::path& path) {
    std::map<std::string, std::string> out;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        bool in_q = false;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '"' && (i == 0 || line[i - 1] != '\\')) in_q = !in_q;
            if (!in_q && line[i] == '#') { line = line.substr(0, i); break; }
        }
        const std::string t = trim(line);
        if (t.empty() || t.front() == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(t.substr(0, eq));
        const std::string val = unquote(t.substr(eq + 1));
        out[key] = val;
    }
    return out;
}

} // namespace

int main() {
    fs::path tmp_dir = fs::temp_directory_path() / ("tinexus_cfg_roundtrip_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir / ".config" / "tinexus", ec);
    const fs::path cfg_path = tmp_dir / ".config" / "tinexus" / "settings.toml";

    // Every key written by SettingsBridge::saveConfig(), each set to a non-default value.
    const std::vector<std::pair<std::string, std::string>> expected = {
        {"accent_index", "3"},
        {"accent_color", "#57701C"}, // Light-mode Olive primary (matches accent_index=3 + theme=Light)
        {"font_size_idx", "2"},
        {"selected_wallpaper_idx", "1"},
        {"wallpaper_path", "/tmp/tinexus-test-light.png"}, // matches active Light theme
        {"wallpaper_light_path", "/tmp/tinexus-test-light.png"},
        {"wallpaper_dark_path", "/tmp/tinexus-test-dark.png"},
        {"wallpaper_mode", "fit"},
        {"theme_mode", "Light"},
        {"theme", "Light"},
        {"display_scale_idx", "2"},
        {"resolution", "1920x1080"},
        {"refresh_mhz", "144000"},
        {"night_light", "true"},
        {"night_light_temp", "3500"},
        {"vrr_enabled", "true"},
        {"ask_to_join", "2"},
        {"screen_timeout_min", "7"},
        {"sleep_after_min", "45"},
        {"power_profile_idx", "2"},
        {"battery_pct_mode", "1"},
        {"clock_24h", "true"},
        {"alttab_style", "stage"},
        {"reduced_motion", "true"},
        {"num_lock_startup", "on"},
        {"lock_on_sleep", "false"},
        {"pam_auth", "false"},
        {"clipboard_history_size", "75"},
        {"guard_enabled", "false"},
        {"sandbox_enabled", "false"},
        {"dock_icon_size", "64"},
        {"dock_magnification", "false"},
        {"dock_magnify_scale", "1.65"},
        {"dock_auto_hide", "true"},
        {"dock_show_hover_title", "false"},
        {"dock_show_running_indicators", "false"},
        {"dock_show_indicators", "false"},
    };

    {
        std::ofstream out(cfg_path);
        out << "# Synthetic SettingsBridge::saveConfig() output\n";
        for (const auto& [k, v] : expected) {
            if (k == "dock_icon_size") out << "\n[dock]\n";
            if (v == "true" || v == "false" || (!v.empty() && std::isdigit(static_cast<unsigned char>(v[0])))) {
                out << k << " = " << v << "\n";
            } else {
                out << k << " = \"" << v << "\"\n";
            }
        }
    }

    tinexus::settings::ConfigStore store;
    if (!store.load_settings(cfg_path)) {
        std::cerr << "[FAIL] load_settings returned false\n";
        fs::remove_all(tmp_dir, ec);
        return 1;
    }
    if (!store.save_settings_atomic(cfg_path)) {
        std::cerr << "[FAIL] save_settings_atomic returned false\n";
        fs::remove_all(tmp_dir, ec);
        return 1;
    }

    const auto after = parse_toml_kv(cfg_path);
    int failures = 0;
    for (const auto& [k, want] : expected) {
        auto it = after.find(k);
        if (it == after.end()) {
            std::cerr << "[FAIL] LOST key '" << k << "' (expected '" << want << "')\n";
            ++failures;
            continue;
        }
        bool match = (it->second == want);
        if (!match && (k == "theme" || k == "theme_mode")) {
            match = (lower(it->second) == lower(want));
        }
        if (!match && k == "dock_magnify_scale") {
            match = (std::abs(std::stod(it->second) - std::stod(want)) < 1e-3);
        }
        if (!match) {
            std::cerr << "[FAIL] CHANGED key '" << k << "': got '" << it->second
                      << "', expected '" << want << "'\n";
            ++failures;
        }
    }

    fs::remove_all(tmp_dir, ec);
    if (failures > 0) {
        std::cerr << "Round-trip FAILED: " << failures << " key(s) lost or altered.\n";
        return 1;
    }
    std::cout << "[PASS] All " << expected.size()
              << " SettingsBridge::saveConfig() keys survived ConfigStore round-trip.\n";
    return 0;
}
