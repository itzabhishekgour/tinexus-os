// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <common/AtomicFile.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace tinexus::terminal {

struct TerminalConfig {
    std::string font_family{"JetBrains Mono"};
    int font_size{10};
    int scrollback{10000};
    int padding_x{10};
    int padding_y{8};
    std::string cursor_shape{"block"}; // "block", "underline", "bar"
    bool cursor_blink{true};
    double opacity{1.0};
    bool visual_bell{false};
};

namespace detail {
inline std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

inline std::string unquote_toml_value(std::string_view v) {
    v = trim_sv(v);
    if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
        v.remove_prefix(1);
        v.remove_suffix(1);
    }
    return std::string(v);
}

inline int parse_clamped_int(std::string_view v, int fallback, int lo, int hi) {
    try {
        size_t idx = 0;
        const std::string s(trim_sv(v));
        const int parsed = std::stoi(s, &idx);
        if (idx == 0) return fallback;
        return std::clamp(parsed, lo, hi);
    } catch (...) {
        return fallback;
    }
}

inline double parse_clamped_double(std::string_view v, double fallback, double lo, double hi) {
    try {
        size_t idx = 0;
        const std::string s(trim_sv(v));
        const double parsed = std::stod(s, &idx);
        if (idx == 0) return fallback;
        return std::clamp(parsed, lo, hi);
    } catch (...) {
        return fallback;
    }
}
} // namespace detail

inline std::filesystem::path terminal_config_path() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "tinexus" / "terminal.toml";
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "tinexus" / "terminal.toml";
    }
    return {};
}

inline TerminalConfig parse_terminal_config(std::string_view content) {
    TerminalConfig cfg;
    size_t pos = 0;
    while (pos < content.size()) {
        size_t end = content.find('\n', pos);
        if (end == std::string_view::npos) end = content.size();
        std::string_view line = detail::trim_sv(content.substr(pos, end - pos));
        pos = end + 1;

        if (line.empty() || line.front() == '#' || line.front() == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;

        const std::string_view key = detail::trim_sv(line.substr(0, eq));
        std::string_view val = line.substr(eq + 1);
        // Strip inline comments outside quotes.
        bool inQuotes = false;
        char quoteChar = '\0';
        for (size_t i = 0; i < val.size(); ++i) {
            const char ch = val[i];
            if ((ch == '"' || ch == '\'') && (i == 0 || val[i - 1] != '\\')) {
                if (!inQuotes) {
                    inQuotes = true;
                    quoteChar = ch;
                } else if (ch == quoteChar) {
                    inQuotes = false;
                }
            } else if (ch == '#' && !inQuotes) {
                val = val.substr(0, i);
                break;
            }
        }
        val = detail::trim_sv(val);

        if (key == "font_family") {
            std::string fam = detail::unquote_toml_value(val);
            if (!fam.empty() && fam.size() <= 128) cfg.font_family = std::move(fam);
        } else if (key == "font_size") {
            cfg.font_size = detail::parse_clamped_int(val, cfg.font_size, 7, 32);
        } else if (key == "scrollback") {
            cfg.scrollback = detail::parse_clamped_int(val, cfg.scrollback, 1000, 100000);
        } else if (key == "padding_x") {
            cfg.padding_x = detail::parse_clamped_int(val, cfg.padding_x, 0, 48);
        } else if (key == "padding_y") {
            cfg.padding_y = detail::parse_clamped_int(val, cfg.padding_y, 0, 48);
        } else if (key == "cursor_shape") {
            std::string shape = detail::unquote_toml_value(val);
            for (char& ch : shape) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (shape == "block" || shape == "underline" || shape == "bar") {
                cfg.cursor_shape = std::move(shape);
            }
        } else if (key == "cursor_blink") {
            if (val == "true") cfg.cursor_blink = true;
            else if (val == "false") cfg.cursor_blink = false;
        } else if (key == "visual_bell") {
            if (val == "true") cfg.visual_bell = true;
            else if (val == "false") cfg.visual_bell = false;
        } else if (key == "opacity") {
            cfg.opacity = detail::parse_clamped_double(val, cfg.opacity, 0.60, 1.0);
        }
    }
    return cfg;
}

inline std::string serialize_terminal_config(const TerminalConfig& cfg) {
    std::string safeFamily = cfg.font_family;
    safeFamily.erase(std::remove_if(safeFamily.begin(), safeFamily.end(), [](char c) {
        return c == '"' || c == '\\' || c == '\n' || c == '\r';
    }), safeFamily.end());
    if (safeFamily.empty()) safeFamily = "JetBrains Mono";

    std::string safeShape = cfg.cursor_shape;
    if (safeShape != "block" && safeShape != "underline" && safeShape != "bar") {
        safeShape = "block";
    }

    std::ostringstream oss;
    oss << "# Tinexus Terminal configuration\n";
    oss << "font_family = \"" << safeFamily << "\"\n";
    oss << "font_size = " << std::clamp(cfg.font_size, 7, 32) << "\n";
    oss << "scrollback = " << std::clamp(cfg.scrollback, 1000, 100000) << "\n";
    oss << "padding_x = " << std::clamp(cfg.padding_x, 0, 48) << "\n";
    oss << "padding_y = " << std::clamp(cfg.padding_y, 0, 48) << "\n";
    oss << "cursor_shape = \"" << safeShape << "\"\n";
    oss << "cursor_blink = " << (cfg.cursor_blink ? "true" : "false") << "\n";
    oss << "visual_bell = " << (cfg.visual_bell ? "true" : "false") << "\n";
    oss << std::fixed << std::setprecision(2);
    oss << "opacity = " << std::clamp(cfg.opacity, 0.60, 1.0) << "\n";
    return oss.str();
}

inline bool save_terminal_config(const TerminalConfig& cfg, std::string* error_out = nullptr) {
    const auto path = terminal_config_path();
    if (path.empty()) {
        if (error_out) *error_out = "Unable to resolve XDG config path";
        return false;
    }
    return tinexus::common::write_file_atomic_locked(path, serialize_terminal_config(cfg), error_out, 0644);
}

inline TerminalConfig load_terminal_config() {
    const auto path = terminal_config_path();
    if (path.empty()) return {};
    std::ifstream in(path);
    if (!in.is_open()) return {};
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parse_terminal_config(data);
}

} // namespace tinexus::terminal
