// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_LAUNCH_ID_HPP
#define TINEXUS_COMP_LAUNCH_ID_HPP

#include "common/AppId.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace tinexus::comp {

[[nodiscard]] inline std::string strip_exec_quotes(std::string_view token) {
    size_t start = 0;
    size_t end = token.size();
    while (start < end && (token[start] == '"' || token[start] == '\'')) {
        ++start;
    }
    while (end > start && (token[end - 1] == '"' || token[end - 1] == '\'')) {
        --end;
    }
    return std::string(token.substr(start, end - start));
}

[[nodiscard]] inline std::vector<std::string> tokenize_exec_line(std::string_view raw) {
    std::vector<std::string> tokens;
    std::string cur;
    char quote = '\0';
    bool escaped = false;
    for (char c : raw) {
        if (escaped) {
            cur.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\' && quote != '\'') {
            escaped = true;
            continue;
        }
        if (quote != '\0') {
            if (c == quote) {
                quote = '\0';
            } else {
                cur.push_back(c);
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!cur.empty()) {
                tokens.push_back(std::move(cur));
                cur.clear();
            }
            continue;
        }
        cur.push_back(c);
    }
    if (!cur.empty()) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}

[[nodiscard]] inline std::string extract_canonical_launch_id(std::string_view raw) {
    const std::vector<std::string> tokens = tokenize_exec_line(raw);
    std::string exe;
    for (const std::string& tok : tokens) {
        if (tok == "env") continue;
        if (tok.find('=') != std::string::npos) continue;
        exe = tok;
        break;
    }
    if (exe.empty()) {
        exe = strip_exec_quotes(raw);
    } else {
        exe = strip_exec_quotes(exe);
    }
    const size_t slash = exe.find_last_of('/');
    if (slash != std::string::npos) {
        exe = exe.substr(slash + 1);
    }
    return tinexus::common::get_canonical_app_id(exe);
}

[[nodiscard]] inline std::vector<std::string> default_desktop_application_dirs() {
    std::vector<std::string> dirs;
    auto push_unique = [&dirs](const std::string& p) {
        if (p.empty()) return;
        if (std::find(dirs.begin(), dirs.end(), p) == dirs.end()) {
            dirs.push_back(p);
        }
    };

    if (const char* xdg_data_home = std::getenv("XDG_DATA_HOME"); xdg_data_home && xdg_data_home[0] != '\0') {
        push_unique(std::string(xdg_data_home) + "/applications");
    } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        push_unique(std::string(home) + "/.local/share/applications");
    }

    if (const char* xdg_data_dirs = std::getenv("XDG_DATA_DIRS"); xdg_data_dirs && xdg_data_dirs[0] != '\0') {
        std::istringstream iss(xdg_data_dirs);
        std::string item;
        while (std::getline(iss, item, ':')) {
            if (!item.empty()) {
                push_unique(item + "/applications");
            }
        }
    } else {
        push_unique("/usr/local/share/applications");
        push_unique("/usr/share/applications");
    }

    push_unique("/usr/share/applications");
    push_unique("/var/lib/flatpak/exports/share/applications");
    push_unique("/var/lib/snapd/desktop/applications");
    return dirs;
}

[[nodiscard]] inline std::vector<std::string> resolve_desktop_startup_wm_classes(
    std::string_view canonical_exec_id,
    const std::vector<std::string>& app_dirs) {
    std::vector<std::string> aliases;
    if (canonical_exec_id.empty()) return aliases;

    auto trim = [](std::string_view sv) -> std::string_view {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) sv.remove_suffix(1);
        return sv;
    };

    for (const std::string& dir : app_dirs) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".desktop") continue;
            std::ifstream in(entry.path());
            if (!in.is_open()) continue;

            bool in_main = false;
            bool is_app = false;
            bool hidden = false;
            std::string exec_line;
            std::string wm_class;

            std::string line;
            while (std::getline(in, line)) {
                const std::string_view trimmed = trim(line);
                if (trimmed.empty() || trimmed.front() == '#') continue;
                if (trimmed.front() == '[') {
                    in_main = (trimmed == "[Desktop Entry]");
                    continue;
                }
                if (!in_main) continue;
                const size_t eq = trimmed.find('=');
                if (eq == std::string_view::npos) continue;
                const std::string_view key = trim(trimmed.substr(0, eq));
                const std::string_view val = trim(trimmed.substr(eq + 1));
                if (key == "Type") {
                    is_app = (val == "Application");
                } else if (key == "Hidden") {
                    hidden = (val == "true");
                } else if (key == "Exec") {
                    exec_line = std::string(val);
                } else if (key == "StartupWMClass") {
                    wm_class = std::string(val);
                }
            }

            if (!is_app || hidden || exec_line.empty() || wm_class.empty()) continue;
            if (extract_canonical_launch_id(exec_line) != canonical_exec_id) continue;

            const std::string canon_wm = tinexus::common::get_canonical_app_id(wm_class);
            if (!canon_wm.empty() && canon_wm != canonical_exec_id &&
                std::find(aliases.begin(), aliases.end(), canon_wm) == aliases.end()) {
                aliases.push_back(canon_wm);
            }
        }
    }
    return aliases;
}

[[nodiscard]] inline bool exact_launch_id_equals_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] inline bool pending_launch_matches_exact(
    std::string_view canonical_app_id,
    const std::vector<std::string>& aliases,
    std::string_view candidate) noexcept {
    if (candidate.empty()) return false;
    if (exact_launch_id_equals_ci(canonical_app_id, candidate)) return true;
    for (const std::string& alias : aliases) {
        if (exact_launch_id_equals_ci(alias, candidate)) return true;
    }
    return false;
}

} // namespace tinexus::comp

#endif // TINEXUS_COMP_LAUNCH_ID_HPP
