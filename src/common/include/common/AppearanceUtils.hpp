#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace tinexus::common {

inline std::string settings_toml_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return (std::filesystem::path(xdg) / "tinexus" / "settings.toml").string();
    }
    const char* home = std::getenv("HOME");
    return (std::filesystem::path(home && *home ? home : "/tmp") / ".config" / "tinexus" / "settings.toml").string();
}

struct AppearanceState {
    std::string accent_color{"#0A84FF"};
    std::string theme_mode{"Dark"};
    bool        dark_mode{true};
};

namespace detail {
inline constexpr const char* kAccentPalette[] = {
    "#00c3ff", // Electric Cyan
    "#0A84FF", // macOS Blue
    "#5856d6", // Deep Violet
    "#ff2d55", // Hot Pink
    "#ff9500", // Vibrant Orange
    "#30d158"  // Mint Green
};

inline std::string trim_copy(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string unquote_toml(const std::string& v) {
    std::string t = trim_copy(v);
    if (t.size() >= 2 &&
        ((t.front() == '"' && t.back() == '"') ||
         (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}
} // namespace detail

inline AppearanceState load_appearance_settings() {
    AppearanceState st;
    const std::string cfg_path = settings_toml_path();
    std::ifstream ifs(cfg_path);
    if (ifs.is_open()) {
        std::string line;
        std::string section;
        std::string parsed_accent;
        int parsed_accent_idx = -1;
        std::string parsed_theme;

        while (std::getline(ifs, line)) {
            std::string t = detail::trim_copy(line);
            if (t.empty() || t[0] == '#') continue;
            if (t.front() == '[' && t.back() == ']') {
                section = t.substr(1, t.size() - 2);
                continue;
            }
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = detail::trim_copy(t.substr(0, eq));
            const std::string val = detail::unquote_toml(t.substr(eq + 1));

            if (key == "accent_color" && !val.empty() && val[0] == '#') {
                parsed_accent = val;
            } else if (key == "accent_index") {
                try {
                    parsed_accent_idx = std::stoi(val);
                } catch (...) {}
            } else if (key == "theme_mode" || key == "theme") {
                if (!val.empty()) parsed_theme = val;
            }
        }

        if (!parsed_accent.empty()) {
            st.accent_color = parsed_accent;
        } else if (parsed_accent_idx >= 0 && parsed_accent_idx < 6) {
            st.accent_color = detail::kAccentPalette[parsed_accent_idx];
        }

        if (!parsed_theme.empty()) {
            std::string low = parsed_theme;
            std::transform(low.begin(), low.end(), low.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (low == "light") {
                st.theme_mode = "Light";
                st.dark_mode = false;
            } else if (low == "auto") {
                st.theme_mode = "Auto";
                std::time_t now = std::time(nullptr);
                std::tm tm_now{};
                localtime_r(&now, &tm_now);
                st.dark_mode = (tm_now.tm_hour < 7 || tm_now.tm_hour >= 19);
            } else {
                st.theme_mode = "Dark";
                st.dark_mode = true;
            }
        }
    }
    return st;
}

} // namespace tinexus::common
