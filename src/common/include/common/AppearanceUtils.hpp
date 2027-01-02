// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

#include "common/RuntimePaths.hpp"

namespace tinexus::common {

inline std::string resolve_default_wallpaper_path(bool dark_mode) {
    const char* dark_candidates[] = {
        "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png",
        "/usr/share/backgrounds/tinexus-glass-dark.png",
        "/usr/share/tinexus/wallpapers/tinexus-lake-dark.png",
        "assets/wallpaper/tinexus-glass-dark.png",
        "assets/wallpaper/tinexus-lake-dark.png"
    };
    const char* light_candidates[] = {
        "/usr/share/tinexus/wallpapers/tinexus-glass-light.png",
        "/usr/share/backgrounds/tinexus-glass-light.png",
        "/usr/share/tinexus/wallpapers/tinexus-lake-light.png",
        "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png",
        "assets/wallpaper/tinexus-glass-light.png",
        "assets/wallpaper/tinexus-lake-light.png"
    };
    const auto* cands = dark_mode ? dark_candidates : light_candidates;
    const size_t count = dark_mode ? 5 : 6;
    std::error_code ec;
    for (size_t i = 0; i < count; ++i) {
        if (std::filesystem::exists(cands[i], ec) && !ec) {
            return cands[i];
        }
    }
    return dark_mode
        ? "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
        : "/usr/share/tinexus/wallpapers/tinexus-glass-light.png";
}

inline void write_current_wallpaper_runtime(const std::string& path) {
    if (path.empty()) return;
    if (!RuntimePaths::ensure_runtime_dir()) return;
    const std::string target = RuntimePaths::get_runtime_dir() + "/current_wallpaper";
    const std::string tmp = target + ".tmp." + std::to_string(::getpid());
    ::unlink(tmp.c_str());
    int fd = RuntimePaths::open_exclusive_file(tmp, 0600, O_WRONLY);
    if (fd >= 0) {
        const std::string data = path + "\n";
        ssize_t written = ::write(fd, data.data(), data.size());
        bool ok = (written == static_cast<ssize_t>(data.size()));
        if (ok) {
            ::fsync(fd);
        }
        ::close(fd);
        if (ok) {
            std::error_code ec;
            std::filesystem::rename(tmp, target, ec);
            if (ec) {
                ::unlink(tmp.c_str());
            }
        } else {
            ::unlink(tmp.c_str());
        }
    }
}

inline std::string settings_toml_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return (std::filesystem::path(xdg) / "tinexus" / "settings.toml").string();
    }
    const std::string home = RuntimePaths::get_home_dir();
    if (home.empty()) return {};
    return (std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml").string();
}

struct AccentVariantTokens {
    const char* primary;
    const char* hover;
    const char* pressed;
    const char* btn_text;
    const char* selected_tint;
    const char* focus_ring;
};

struct AccentSwatchSpec {
    const char* name;
    AccentVariantTokens light;
    AccentVariantTokens dark;
};

inline constexpr std::array<AccentSwatchSpec, 6> kTinexusAccentSwatches = {{
    {
        "Cobalt",
        { "#1860DC", "#1656C5", "#134CAE", "#FFFFFF", "rgba(24,96,220,0.10)", "#1860DC" },
        { "#4E88EB", "#6A9AEE", "#417FEA", "#191816", "rgba(78,136,235,0.16)", "#4E88EB" }
    },
    {
        "Rose",
        { "#C5265B", "#B02151", "#9A1D47", "#FFFFFF", "rgba(197,38,91,0.10)", "#C5265B" },
        { "#EA5385", "#ED6E98", "#E74078", "#191816", "rgba(234,83,133,0.16)", "#EA5385" }
    },
    {
        "Ember",
        { "#A94E11", "#92430E", "#7B380C", "#FFFFFF", "rgba(169,78,17,0.10)", "#A94E11" },
        { "#F0690F", "#F27B2C", "#D85F0E", "#191816", "rgba(240,105,15,0.16)", "#F0690F" }
    },
    {
        "Olive",
        { "#57701C", "#475C17", "#374712", "#FFFFFF", "rgba(87,112,28,0.10)", "#57701C" },
        { "#A4DB24", "#AFE03E", "#91C11F", "#191816", "rgba(164,219,36,0.16)", "#A4DB24" }
    },
    {
        "Indigo",
        { "#6350E2", "#503ADF", "#3C24DB", "#FFFFFF", "rgba(99,80,226,0.10)", "#6350E2" },
        { "#8A7AF0", "#A295F3", "#8271EF", "#191816", "rgba(138,122,240,0.16)", "#8A7AF0" }
    },
    {
        "Graphite",
        { "#1A1917", "#34322E", "#4A4843", "#FFFFFF", "rgba(26,25,23,0.08)", "#1A1917" },
        { "#F4F2ED", "#FFFFFF", "#DAD7D0", "#191816", "rgba(244,242,237,0.10)", "#F4F2ED" }
    }
}};

struct AppearanceState {
    int         accent_index{0};
    std::string accent_name{"Cobalt"};
    std::string accent_color{"#4E88EB"};
    std::string accent_hover{"#6A9AEE"};
    std::string accent_pressed{"#417FEA"};
    std::string accent_btn_text{"#191816"};
    std::string accent_selected_tint{"rgba(78,136,235,0.16)"};
    std::string accent_focus_ring{"#4E88EB"};
    std::string theme_mode{"Dark"};
    bool        dark_mode{true};
    std::string wallpaper_path;
    std::string wallpaper_light_path;
    std::string wallpaper_dark_path;
    std::string wallpaper_mode{"fill"};
    bool        wallpaper_dynamic{false};
    bool        reduced_motion{false};
};

inline std::string toml_escape(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

inline std::string normalize_wallpaper_mode(std::string_view mode_str) {
    std::string low(mode_str);
    size_t b = 0;
    while (b < low.size() && std::isspace(static_cast<unsigned char>(low[b]))) ++b;
    size_t e = low.size();
    while (e > b && std::isspace(static_cast<unsigned char>(low[e - 1]))) --e;
    low = low.substr(b, e - b);
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (low == "fit") return "fit";
    if (low == "center" || low == "centre") return "center";
    if (low == "tile") return "tile";
    if (low == "stretch") return "stretch";
    return "fill";
}

inline uint8_t wallpaper_mode_index(std::string_view mode_str) {
    const std::string norm = normalize_wallpaper_mode(mode_str);
    if (norm == "fit") return 1;
    if (norm == "center") return 2;
    if (norm == "tile") return 3;
    if (norm == "stretch") return 4;
    return 0;
}

inline const char* wallpaper_mode_name(uint8_t idx) {
    switch (idx) {
        case 1: return "fit";
        case 2: return "center";
        case 3: return "tile";
        case 4: return "stretch";
        default: return "fill";
    }
}

namespace detail {
inline std::string trim_copy(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string lower_copy(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::string unquote_toml(const std::string& v) {
    std::string t = trim_copy(v);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') {
        std::string out;
        out.reserve(t.size() - 2);
        for (size_t i = 1; i + 1 < t.size(); ++i) {
            if (t[i] == '\\' && i + 2 < t.size()) {
                const char next = t[++i];
                switch (next) {
                    case '\\': out.push_back('\\'); break;
                    case '"':  out.push_back('"');  break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   out.push_back(next); break;
                }
            } else {
                out.push_back(t[i]);
            }
        }
        return out;
    }
    if (t.size() >= 2 && t.front() == '\'' && t.back() == '\'') {
        return t.substr(1, t.size() - 2);
    }
    return t;
}
} // namespace detail

inline int resolve_accent_index(std::string_view token) {
    const std::string low = detail::lower_copy(detail::trim_copy(std::string(token)));
    if (low.empty()) return 0;

    for (size_t i = 0; i < kTinexusAccentSwatches.size(); ++i) {
        const auto& sw = kTinexusAccentSwatches[i];
        if (low == detail::lower_copy(sw.name) ||
            low == detail::lower_copy(sw.light.primary) ||
            low == detail::lower_copy(sw.dark.primary)) {
            return static_cast<int>(i);
        }
    }

    // Legacy Tinexus hex migration to the 6-swatch palette
    if (low == "#00c3ff" || low == "#0a84ff" || low == "#38bdf8" || low == "#6b8cef") return 0; // Cobalt
    if (low == "#ff2d55") return 1; // Rose
    if (low == "#ff9500") return 2; // Ember
    if (low == "#30d158") return 3; // Olive
    if (low == "#5856d6" || low == "#6366f1") return 4; // Indigo
    if (low == "#8e8e93") return 5; // Graphite
    return 0;
}

inline const AccentVariantTokens& accent_variant(int index, bool dark_mode) {
    const int clamped = std::clamp(index, 0, static_cast<int>(kTinexusAccentSwatches.size()) - 1);
    const auto& sw = kTinexusAccentSwatches[static_cast<size_t>(clamped)];
    return dark_mode ? sw.dark : sw.light;
}

inline void populate_accent_tokens(AppearanceState& st, int index) {
    const int clamped = std::clamp(index, 0, static_cast<int>(kTinexusAccentSwatches.size()) - 1);
    const auto& sw = kTinexusAccentSwatches[static_cast<size_t>(clamped)];
    const auto& var = st.dark_mode ? sw.dark : sw.light;
    st.accent_index = clamped;
    st.accent_name = sw.name;
    st.accent_color = var.primary;
    st.accent_hover = var.hover;
    st.accent_pressed = var.pressed;
    st.accent_btn_text = var.btn_text;
    st.accent_selected_tint = var.selected_tint;
    st.accent_focus_ring = var.focus_ring;
}

inline bool resolve_dark_mode_for_theme(std::string_view mode_str, std::string* normalized_out = nullptr) {
    const std::string low = detail::lower_copy(detail::trim_copy(std::string(mode_str)));
    if (low == "light") {
        if (normalized_out) *normalized_out = "Light";
        return false;
    }
    if (low == "auto") {
        if (normalized_out) *normalized_out = "Auto";
        std::time_t now = std::time(nullptr);
        std::tm tm_now{};
        localtime_r(&now, &tm_now);
        return (tm_now.tm_hour < 7 || tm_now.tm_hour >= 19);
    }
    if (normalized_out) *normalized_out = "Dark";
    return true;
}

inline AppearanceState load_appearance_settings() {
    AppearanceState st;
    const std::string cfg_path = settings_toml_path();
    std::ifstream ifs(cfg_path);
    if (!ifs.is_open()) {
        std::error_code ec;
        if (std::filesystem::exists("/etc/tinexus/settings.toml", ec)) {
            ifs.open("/etc/tinexus/settings.toml");
        }
    }

    int parsed_accent_idx = -1;
    std::string parsed_accent;
    std::string parsed_theme;
    std::string parsed_wall;
    std::string parsed_wall_section_path;
    std::string parsed_wall_light;
    std::string parsed_wall_dark;
    std::string parsed_wall_mode;
    std::string parsed_wall_section_mode;

    if (ifs.is_open()) {
        std::string line;
        std::string section;
        while (std::getline(ifs, line)) {
            bool in_str = false;
            bool esc = false;
            char qch = 0;
            for (size_t i = 0; i < line.size(); ++i) {
                const char c = line[i];
                if (esc) { esc = false; continue; }
                if (in_str) {
                    if (qch == '"' && c == '\\') { esc = true; continue; }
                    if (c == qch) in_str = false;
                    continue;
                }
                if (c == '"' || c == '\'') { in_str = true; qch = c; continue; }
                if (c == '#') { line = line.substr(0, i); break; }
            }
            std::string t = detail::trim_copy(line);
            if (t.empty()) continue;
            if (t.front() == '[' && t.back() == ']') {
                section = detail::lower_copy(t.substr(1, t.size() - 2));
                continue;
            }
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = detail::trim_copy(t.substr(0, eq));
            const std::string val = detail::unquote_toml(t.substr(eq + 1));

            if (key == "accent_color" && !val.empty()) {
                parsed_accent = val;
            } else if (key == "accent_index") {
                try {
                    parsed_accent_idx = std::stoi(val);
                } catch (...) {}
            } else if (key == "theme_mode" || key == "theme") {
                if (!val.empty()) parsed_theme = val;
            } else if (key == "wallpaper_light_path" && !val.empty()) {
                parsed_wall_light = val;
            } else if (key == "wallpaper_dark_path" && !val.empty()) {
                parsed_wall_dark = val;
            } else if (key == "wallpaper_path" && !val.empty()) {
                parsed_wall = val;
            } else if (key == "path" && (section == "wallpaper" || section == "personalization") && !val.empty()) {
                parsed_wall_section_path = val;
            } else if (key == "wallpaper_mode" && !val.empty()) {
                parsed_wall_mode = val;
            } else if (key == "mode" && (section == "wallpaper" || section == "personalization") && !val.empty()) {
                parsed_wall_section_mode = val;
            } else if (key == "reduced_motion") {
                const std::string low = detail::lower_copy(val);
                if (low == "true" || low == "1") {
                    st.reduced_motion = true;
                } else if (low == "false" || low == "0") {
                    st.reduced_motion = false;
                }
            }
        }
    }

    if (parsed_wall.empty()) {
        parsed_wall = parsed_wall_section_path;
    }
    if (!parsed_wall_mode.empty()) {
        st.wallpaper_mode = normalize_wallpaper_mode(parsed_wall_mode);
    } else if (!parsed_wall_section_mode.empty()) {
        st.wallpaper_mode = normalize_wallpaper_mode(parsed_wall_section_mode);
    } else {
        st.wallpaper_mode = "fill";
    }

    if (!parsed_theme.empty()) {
        st.dark_mode = resolve_dark_mode_for_theme(parsed_theme, &st.theme_mode);
    } else {
        st.dark_mode = true;
        st.theme_mode = "Dark";
    }

    if (!parsed_wall_light.empty() || !parsed_wall_dark.empty()) {
        if (parsed_wall_light.empty()) parsed_wall_light = !parsed_wall.empty() ? parsed_wall : parsed_wall_dark;
        if (parsed_wall_dark.empty()) parsed_wall_dark = !parsed_wall.empty() ? parsed_wall : parsed_wall_light;
        st.wallpaper_light_path = parsed_wall_light;
        st.wallpaper_dark_path = parsed_wall_dark;
        st.wallpaper_dynamic = (!st.wallpaper_light_path.empty() &&
                                !st.wallpaper_dark_path.empty() &&
                                st.wallpaper_light_path != st.wallpaper_dark_path);
        const std::string& preferred = st.dark_mode ? st.wallpaper_dark_path : st.wallpaper_light_path;
        std::error_code ec;
        if (!preferred.empty() && std::filesystem::exists(preferred, ec) && !ec) {
            st.wallpaper_path = preferred;
        } else if (!parsed_wall.empty() && std::filesystem::exists(parsed_wall, ec) && !ec) {
            st.wallpaper_path = parsed_wall;
        } else if (!preferred.empty()) {
            st.wallpaper_path = preferred;
        } else {
            st.wallpaper_path = resolve_default_wallpaper_path(st.dark_mode);
        }
    } else if (!parsed_wall.empty()) {
        st.wallpaper_path = parsed_wall;
        st.wallpaper_light_path = parsed_wall;
        st.wallpaper_dark_path = parsed_wall;
        st.wallpaper_dynamic = false;
    } else {
        st.wallpaper_light_path = resolve_default_wallpaper_path(false);
        st.wallpaper_dark_path = resolve_default_wallpaper_path(true);
        st.wallpaper_path = st.dark_mode ? st.wallpaper_dark_path : st.wallpaper_light_path;
        st.wallpaper_dynamic = (st.wallpaper_light_path != st.wallpaper_dark_path);
    }

    int resolved_idx = 0;
    if (parsed_accent_idx >= 0 && parsed_accent_idx < static_cast<int>(kTinexusAccentSwatches.size())) {
        resolved_idx = parsed_accent_idx;
    } else if (!parsed_accent.empty()) {
        resolved_idx = resolve_accent_index(parsed_accent);
    }
    populate_accent_tokens(st, resolved_idx);
    return st;
}

enum class Gtk3CssMigrationResult {
    None,
    DeletedExactMatch,
    BackedUp,
    SkippedBackupExists,
    Error
};

inline bool is_known_tinexus_gtk3_css(std::string_view content) {
    // Exact contents of every Tinexus-shipped data/gtk/gtk-3.0/*.css blob
    // (bfd2743: gtk.css/gtk-dark.css, 4f323f2: gtk-light.css).
    static constexpr std::string_view kKnownDark = R"txcss(/* Tinexus OS — GTK3 CSD Window Controls
 * Matches src/comp/window/decoration_assets.cpp & src/common/qml/WindowControls.qml
 * Order (left -> right): Maximize (#FACC15), Minimize (#4ADE80), Close (#F87171)
 * Dimensions: 24x20 logical box, 4px gap (margin: 0 2px), backdrop opacity: 0.48
 */

headerbar button.titlebutton,
.titlebar button.titlebutton {
    min-width: 24px;
    min-height: 20px;
    padding: 0;
    margin: 0 2px;
    border: none;
    border-radius: 0;
    box-shadow: none;
    outline: none;
    background-color: transparent;
    background-repeat: no-repeat;
    background-position: center;
    background-size: 24px 20px;
    color: transparent;
    transition: opacity 160ms ease-out;
}

headerbar button.titlebutton:hover,
.titlebar button.titlebutton:hover,
headerbar button.titlebutton:active,
.titlebar button.titlebutton:active,
headerbar button.titlebutton:focus,
.titlebar button.titlebutton:focus,
headerbar button.titlebutton:backdrop,
.titlebar button.titlebutton:backdrop {
    border: none;
    box-shadow: none;
    outline: none;
    background-color: transparent;
}

headerbar button.titlebutton image,
.titlebar button.titlebutton image {
    opacity: 0;
    -gtk-icon-shadow: none;
}

headerbar button.titlebutton:backdrop,
.titlebar button.titlebutton:backdrop {
    opacity: 0.48;
}

/* Maximize / Restore — Warm Yellow rect -> hollow square on hover */
headerbar button.titlebutton.maximize,
.titlebar button.titlebutton.maximize {
    background-image: url("assets/maximize.svg");
}
headerbar button.titlebutton.maximize:hover,
.titlebar button.titlebutton.maximize:hover {
    background-image: url("assets/maximize-hover.svg");
}
headerbar button.titlebutton.maximize:active,
.titlebar button.titlebutton.maximize:active {
    background-image: url("assets/maximize-active.svg");
}

/* Minimize — Warm Green downward triangle -> minus bar on hover */
headerbar button.titlebutton.minimize,
.titlebar button.titlebutton.minimize {
    background-image: url("assets/minimize.svg");
}
headerbar button.titlebutton.minimize:hover,
.titlebar button.titlebutton.minimize:hover {
    background-image: url("assets/minimize-hover.svg");
}
headerbar button.titlebutton.minimize:active,
.titlebar button.titlebutton.minimize:active {
    background-image: url("assets/minimize-active.svg");
}

/* Close — Warm Red solid circle -> crisp X on hover */
headerbar button.titlebutton.close,
.titlebar button.titlebutton.close {
    background-image: url("assets/close.svg");
}
headerbar button.titlebutton.close:hover,
.titlebar button.titlebutton.close:hover {
    background-image: url("assets/close-hover.svg");
}
headerbar button.titlebutton.close:active,
.titlebar button.titlebutton.close:active {
    background-image: url("assets/close-active.svg");
}
)txcss";
    static constexpr std::string_view kKnownLight = R"txcss(/* Tinexus OS — GTK3 CSD Window Controls (Daylight / Light Mode)
 * Matches src/comp/window/decoration_manager.cpp & src/common/qml/WindowControls.qml
 * Order (left -> right): Maximize (#D97706), Minimize (#15803D), Close (#DC2626)
 * Dimensions: 24x20 logical box, 4px gap (margin: 0 2px), backdrop opacity: 0.48
 */

headerbar button.titlebutton,
.titlebar button.titlebutton {
    min-width: 24px;
    min-height: 20px;
    padding: 0;
    margin: 0 2px;
    border: none;
    border-radius: 0;
    box-shadow: none;
    outline: none;
    background-color: transparent;
    background-repeat: no-repeat;
    background-position: center;
    background-size: 24px 20px;
    color: transparent;
    transition: opacity 160ms ease-out;
}

headerbar button.titlebutton:hover,
.titlebar button.titlebutton:hover,
headerbar button.titlebutton:active,
.titlebar button.titlebutton:active,
headerbar button.titlebutton:focus,
.titlebar button.titlebutton:focus,
headerbar button.titlebutton:backdrop,
.titlebar button.titlebutton:backdrop {
    border: none;
    box-shadow: none;
    outline: none;
    background-color: transparent;
}

headerbar button.titlebutton image,
.titlebar button.titlebutton image {
    opacity: 0;
    -gtk-icon-shadow: none;
}

headerbar button.titlebutton:backdrop,
.titlebar button.titlebutton:backdrop {
    opacity: 0.48;
}

/* Maximize / Restore — Daylight Amber rect -> hollow square on hover */
headerbar button.titlebutton.maximize,
.titlebar button.titlebutton.maximize {
    background-image: url("assets/maximize-light.svg");
}
headerbar button.titlebutton.maximize:hover,
.titlebar button.titlebutton.maximize:hover {
    background-image: url("assets/maximize-hover-light.svg");
}
headerbar button.titlebutton.maximize:active,
.titlebar button.titlebutton.maximize:active {
    background-image: url("assets/maximize-active-light.svg");
}

/* Minimize — Daylight Green downward triangle -> minus bar on hover */
headerbar button.titlebutton.minimize,
.titlebar button.titlebutton.minimize {
    background-image: url("assets/minimize-light.svg");
}
headerbar button.titlebutton.minimize:hover,
.titlebar button.titlebutton.minimize:hover {
    background-image: url("assets/minimize-hover-light.svg");
}
headerbar button.titlebutton.minimize:active,
.titlebar button.titlebutton.minimize:active {
    background-image: url("assets/minimize-active-light.svg");
}

/* Close — Daylight Red solid circle -> crisp X on hover */
headerbar button.titlebutton.close,
.titlebar button.titlebutton.close {
    background-image: url("assets/close-light.svg");
}
headerbar button.titlebutton.close:hover,
.titlebar button.titlebutton.close:hover {
    background-image: url("assets/close-hover-light.svg");
}
headerbar button.titlebutton.close:active,
.titlebar button.titlebutton.close:active {
    background-image: url("assets/close-active-light.svg");
}
)txcss";
    return content == kKnownDark || content == kKnownLight;
}

inline Gtk3CssMigrationResult migrate_legacy_gtk3_user_css(const std::filesystem::path& css) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(css, ec);
    if ((!ec && st.type() == std::filesystem::file_type::not_found) ||
        ec == std::errc::no_such_file_or_directory) {
        return Gtk3CssMigrationResult::None;
    }
    if (ec) {
        return Gtk3CssMigrationResult::Error;
    }

    constexpr std::uintmax_t kMaxKnownCssBytes = 65536;
    if (std::filesystem::is_regular_file(st)) {
        std::error_code sz_ec;
        const auto sz = std::filesystem::file_size(css, sz_ec);
        if (!sz_ec && sz <= kMaxKnownCssBytes) {
            std::ifstream in(css, std::ios::binary);
            if (in.is_open()) {
                std::string content;
                content.resize(static_cast<size_t>(sz));
                in.read(content.data(), static_cast<std::streamsize>(sz));
                if (in.good() || in.eof()) {
                    content.resize(static_cast<size_t>(in.gcount()));
                    if (is_known_tinexus_gtk3_css(content)) {
                        std::filesystem::remove(css, ec);
                        return ec ? Gtk3CssMigrationResult::Error
                                  : Gtk3CssMigrationResult::DeletedExactMatch;
                    }
                }
            }
        }
    }

    const std::filesystem::path backup = css.parent_path() / "gtk.css.tinexus-backup";
    std::error_code bkp_ec;
    const auto bkp_st = std::filesystem::symlink_status(backup, bkp_ec);
    const bool backup_missing =
        (!bkp_ec && bkp_st.type() == std::filesystem::file_type::not_found) ||
        (bkp_ec == std::errc::no_such_file_or_directory);
    if (!backup_missing) {
        // Never overwrite an existing gtk.css.tinexus-backup (leave both untouched).
        return Gtk3CssMigrationResult::SkippedBackupExists;
    }
    std::filesystem::rename(css, backup, ec);
    return ec ? Gtk3CssMigrationResult::Error : Gtk3CssMigrationResult::BackedUp;
}

// Synchronize XDG Desktop Portal (color-scheme via GSettings) & GTK3/GTK4 settings atomically
// without invoking a shell, so Firefox and third-party GTK/Qt applications flip Dark <-> Light live.
inline void sync_system_portal_theme(bool dark_mode) {
    std::error_code theme_ec;
    const bool has_tinexus_gtk3_themes =
        std::filesystem::is_regular_file("/usr/share/themes/Tinexus-Dark/gtk-3.0/gtk.css", theme_ec) &&
        std::filesystem::is_regular_file("/usr/share/themes/Tinexus-Light/gtk-3.0/gtk.css", theme_ec);
    const char* color_scheme = dark_mode ? "prefer-dark" : "prefer-light";
    const char* gtk_theme = has_tinexus_gtk3_themes
        ? (dark_mode ? "Tinexus-Dark" : "Tinexus-Light")
        : (dark_mode ? "Adwaita-dark" : "Adwaita");
    const char* icon_theme_name = dark_mode ? "Papirus-Dark" : "Papirus";
    const char* decoration_layout = ":maximize,minimize,close";

    auto spawn_detached = [](const char* path, const char* arg1, const char* arg2, const char* arg3, const char* arg4) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return;
        pid_t p = ::fork();
        if (p == 0) {
            pid_t grand = ::fork();
            if (grand == 0) {
                int devnull = ::open("/dev/null", O_RDWR);
                if (devnull >= 0) {
                    ::dup2(devnull, STDIN_FILENO);
                    ::dup2(devnull, STDOUT_FILENO);
                    ::dup2(devnull, STDERR_FILENO);
                    if (devnull > 2) ::close(devnull);
                }
                const char* argv[] = { path, arg1, arg2, arg3, arg4, nullptr };
                ::execv(path, const_cast<char* const*>(argv));
                ::_exit(127);
            }
            ::_exit(0);
        }
        if (p > 0) {
            int st = 0;
            while (::waitpid(p, &st, 0) < 0 && errno == EINTR) {}
        }
    };

    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::filesystem::path cfg_base = (xdg && *xdg)
        ? std::filesystem::path(xdg)
        : (std::filesystem::path(home && *home ? home : "/tmp") / ".config");

    // Update GTK3/GTK4 files BEFORE notifying GSettings so listeners see consistent state.
    for (const char* gtk_dir : {"gtk-3.0", "gtk-4.0"}) {
        std::error_code ec;
        std::filesystem::path dir = cfg_base / gtk_dir;
        std::filesystem::create_directories(dir, ec);
        std::filesystem::path ini = dir / "settings.ini";
        std::filesystem::path tmp = dir / "settings.ini.tmp";
        std::ofstream out(tmp, std::ios::trunc);
        if (out.is_open()) {
            out << "[Settings]\n"
                << "gtk-theme-name=" << gtk_theme << "\n"
                << "gtk-icon-theme-name=" << icon_theme_name << "\n"
                << "gtk-application-prefer-dark-theme=" << (dark_mode ? "1" : "0") << "\n"
                << "gtk-decoration-layout=" << decoration_layout << "\n";
            out.flush();
            out.close();
            std::filesystem::rename(tmp, ini, ec);
        }
        const std::filesystem::path css = dir / "gtk.css";
        if (std::string_view(gtk_dir) == "gtk-3.0" && has_tinexus_gtk3_themes) {
            // Delete user gtk.css only if its whole content exactly matches a Tinexus-shipped
            // version; otherwise rename to gtk.css.tinexus-backup (never overwriting an existing backup).
            (void)migrate_legacy_gtk3_user_css(css);
            continue;
        }
        // Fallback for GTK4 (and GTK3 when Tinexus themes are not installed): swap user gtk.css atomically.
        const std::filesystem::path variant = dir / (dark_mode ? "gtk-dark.css" : "gtk-light.css");
        if (std::filesystem::is_regular_file(variant, ec)) {
            const std::filesystem::path css_tmp = dir / "gtk.css.tmp";
            std::filesystem::copy_file(variant, css_tmp, std::filesystem::copy_options::overwrite_existing, ec);
            if (!ec) {
                std::filesystem::rename(css_tmp, css, ec);
            }
        }
    }

    spawn_detached("/usr/bin/gsettings", "set", "org.gnome.desktop.interface", "color-scheme", color_scheme);
    spawn_detached("/usr/bin/gsettings", "set", "org.gnome.desktop.interface", "gtk-theme", gtk_theme);
    spawn_detached("/usr/bin/gsettings", "set", "org.gnome.desktop.interface", "icon-theme", icon_theme_name);
    spawn_detached("/usr/bin/gsettings", "set", "org.gnome.desktop.wm.preferences", "button-layout", decoration_layout);

    // Synchronize qt5ct color scheme & config atomically so Qt5 apps (e.g. VLC) follow Dark <-> Light mode
    {
        std::error_code ec;
        std::filesystem::path qt5_dir = cfg_base / "qt5ct";
        std::filesystem::path colors_dir = qt5_dir / "colors";
        std::filesystem::create_directories(colors_dir, ec);

        auto write_atomic = [&](const std::filesystem::path& target, const std::string& body) {
            std::filesystem::path tmp = target;
            tmp += ".tmp";
            std::ofstream out(tmp, std::ios::trunc);
            if (out.is_open()) {
                out << body;
                out.flush();
                out.close();
                std::filesystem::rename(tmp, target, ec);
            }
        };

        const std::filesystem::path dark_scheme = colors_dir / "TinexusDark.conf";
        const std::filesystem::path light_scheme = colors_dir / "TinexusLight.conf";

        write_atomic(dark_scheme,
            "[ColorScheme]\n"
            // Tinexus Dusk (warm umber-charcoal + Cobalt #4E88EB)
            "active_colors=#fff4f2ed, #ff22211e, #ff3e3c37, #ff2e2c28, #ff131210, #ff1e1d1a, #fff4f2ed, #ffffffff, #fff4f2ed, #ff191816, #ff191816, #ff0e0d0c, #ff4e88eb, #ff191816, #ff6a9aee, #ff8a7af0, #ff242320, #fff4f2ed, #ff242320, #fff4f2ed, #80f4f2ed\n"
            "disabled_colors=#ff5e5c56, #ff22211e, #ff3e3c37, #ff2e2c28, #ff131210, #ff1e1d1a, #ff5e5c56, #ffffffff, #ff5e5c56, #ff191816, #ff191816, #ff0e0d0c, #ff33312d, #ff5e5c56, #ff6a9aee, #ff8a7af0, #ff242320, #ff5e5c56, #ff242320, #ff5e5c56, #805e5c56\n"
            "inactive_colors=#ff9e9b93, #ff22211e, #ff3e3c37, #ff2e2c28, #ff131210, #ff1e1d1a, #ff9e9b93, #ffffffff, #ff9e9b93, #ff191816, #ff191816, #ff0e0d0c, #ff3a5f9e, #fff4f2ed, #ff6a9aee, #ff8a7af0, #ff242320, #ff9e9b93, #ff242320, #ff9e9b93, #809e9b93\n");

        write_atomic(light_scheme,
            "[ColorScheme]\n"
            // Tinexus Daylight (warm stone & alabaster + Cobalt #1860DC)
            "active_colors=#ff1a1917, #ffeae8e2, #ffffffff, #ffdedcd5, #ff9a978f, #ffcfccc4, #ff1a1917, #ffffffff, #ff1a1917, #ffffffff, #fff4f3ef, #ffb8b5ad, #ff1860dc, #ffffffff, #ff1860dc, #ff6350e2, #ffeae8e2, #ff1a1917, #ffffffff, #ff1a1917, #801a1917\n"
            "disabled_colors=#ff9a978f, #ffeae8e2, #ffffffff, #ffdedcd5, #ff9a978f, #ffcfccc4, #ff9a978f, #ffffffff, #ff9a978f, #fff4f3ef, #fff4f3ef, #ffb8b5ad, #ff93b4ec, #ffffffff, #ff1860dc, #ff6350e2, #ffeae8e2, #ff9a978f, #ffffffff, #ff9a978f, #809a978f\n"
            "inactive_colors=#ff5e5c56, #ffeae8e2, #ffffffff, #ffdedcd5, #ff9a978f, #ffcfccc4, #ff5e5c56, #ffffffff, #ff5e5c56, #ffffffff, #fff4f3ef, #ffb8b5ad, #ff4e88eb, #ffffffff, #ff1860dc, #ff6350e2, #ffeae8e2, #ff5e5c56, #ffffffff, #ff5e5c56, #805e5c56\n");

        const std::string active_scheme = (dark_mode ? dark_scheme : light_scheme).string();
        const std::string icon_theme = dark_mode ? "Papirus-Dark" : "Papirus";
        write_atomic(qt5_dir / "qt5ct.conf",
            "[Appearance]\n"
            "color_scheme_path=" + active_scheme + "\n"
            "custom_palette=true\n"
            "icon_theme=" + icon_theme + "\n"
            "standard_dialogs=default\n"
            "style=Fusion\n");
    }
}

} // namespace tinexus::common
