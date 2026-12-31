// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <string_view>
#include <algorithm>
#include <cctype>
#include <vector>

namespace tinexus::common {

inline bool is_desktop_field_code(std::string_view tok) noexcept {
    return tok.size() == 2 && tok[0] == '%' &&
           (tok[1] == 'u' || tok[1] == 'U' || tok[1] == 'f' || tok[1] == 'F' ||
            tok[1] == 'i' || tok[1] == 'c' || tok[1] == 'k' || tok[1] == 'd' ||
            tok[1] == 'D' || tok[1] == 'n' || tok[1] == 'N' || tok[1] == 'v' ||
            tok[1] == 'm');
}

// Returns true ONLY for a plain app launch with no user arguments, files, URLs,
// folders, flags (--page, -e, etc.), or terminal execution.
inline bool is_plain_app_launch(std::string_view exec_cmd, bool in_terminal = false) {
    if (in_terminal) return false;
    std::vector<std::string> tokens;
    std::string cur;
    bool in_single = false;
    bool in_double = false;
    bool escaped = false;
    bool has_token = false;
    for (char ch : exec_cmd) {
        if (escaped) {
            cur.push_back(ch);
            escaped = false;
            has_token = true;
            continue;
        }
        if (ch == '\\' && !in_single) {
            escaped = true;
            has_token = true;
            continue;
        }
        if (ch == '\'' && !in_double) {
            in_single = !in_single;
            has_token = true;
            continue;
        }
        if (ch == '"' && !in_single) {
            in_double = !in_double;
            has_token = true;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(ch)) && !in_single && !in_double) {
            if (has_token) {
                tokens.push_back(std::move(cur));
                cur.clear();
                has_token = false;
            }
            continue;
        }
        cur.push_back(ch);
        has_token = true;
    }
    if (has_token) tokens.push_back(std::move(cur));
    if (tokens.empty()) return false;

    size_t idx = 0;
    // Skip leading `env KEY=VAL ...` wrapper used by some .desktop entries.
    if (tokens[idx] == "env" || tokens[idx] == "/usr/bin/env") {
        ++idx;
        while (idx < tokens.size() && tokens[idx].find('=') != std::string::npos &&
               !tokens[idx].empty() && tokens[idx][0] != '-') {
            ++idx;
        }
    }
    if (idx >= tokens.size()) return false;
    // Advance past the executable itself.
    ++idx;
    for (; idx < tokens.size(); ++idx) {
        if (tokens[idx].empty() || is_desktop_field_code(tokens[idx])) {
            continue;
        }
        return false;
    }
    return true;
}

inline std::string get_canonical_app_id(std::string_view name_or_cmd) {
    std::string lower;
    lower.reserve(name_or_cmd.size());
    for (char c : name_or_cmd) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if (lower.find("settings") != std::string::npos) return "tinexus-settings";
    if (lower.find("about") != std::string::npos) return "tinexus-about";
    if (lower.find("monitor") != std::string::npos) return "tinexus-monitor";
    if (lower.find("launcher") != std::string::npos) return "tinexus-launcher";
    if (lower.find("files") != std::string::npos) return "tinexus-files";
    if (lower.find("terminal") != std::string::npos) return "tinexus-terminal";
    if (lower.find("store") != std::string::npos || lower.find("pkg") != std::string::npos) return "tinexus-store";
    if (lower.find("lock") != std::string::npos) return "tinexus-lock";
    return std::string(name_or_cmd);
}

inline bool is_single_instance_app(std::string_view app_id) {
    return app_id == "tinexus-settings" ||
           app_id == "tinexus-about" ||
           app_id == "tinexus-monitor" ||
           app_id == "tinexus-launcher" ||
           app_id == "tinexus-store" ||
           app_id == "tinexus-lock";
}

} // namespace tinexus::common
