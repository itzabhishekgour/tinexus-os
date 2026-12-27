// SPDX-License-Identifier: Apache-2.0
#ifndef TINEXUS_COMMON_APP_GRID_ORDER_STORE_HPP
#define TINEXUS_COMMON_APP_GRID_ORDER_STORE_HPP

#include <common/AtomicFile.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tinexus::common::appgrid {

struct AppGridOrder {
    std::vector<std::string> root_order;
    std::unordered_map<std::string, std::vector<std::string>> folder_orders;
};

namespace detail {

inline std::string trim(std::string_view sv) {
    size_t a = 0;
    size_t b = sv.size();
    while (a < b && std::isspace(static_cast<unsigned char>(sv[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(sv[b - 1]))) --b;
    return std::string(sv.substr(a, b - a));
}

inline std::string escape_toml_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char ch : s) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(ch) >= 0x20) {
                    out.push_back(ch);
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

inline bool parse_toml_string(std::string_view src, size_t& pos, std::string& out) {
    out.clear();
    while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
    if (pos >= src.size() || src[pos] != '"') return false;
    ++pos;
    while (pos < src.size()) {
        const char ch = src[pos++];
        if (ch == '"') return true;
        if (ch == '\\') {
            if (pos >= src.size()) return false;
            const char esc = src[pos++];
            switch (esc) {
                case '\\': out.push_back('\\'); break;
                case '"':  out.push_back('"');  break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(esc);  break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

inline bool parse_toml_string_array(std::string_view src, std::vector<std::string>& out) {
    out.clear();
    size_t pos = 0;
    while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
    if (pos >= src.size() || src[pos] != '[') return false;
    ++pos;
    std::unordered_set<std::string> seen;
    while (pos < src.size()) {
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
        if (pos >= src.size()) return false;
        if (src[pos] == ']') return true;
        std::string item;
        if (!parse_toml_string(src, pos, item)) return false;
        if (!item.empty() && seen.insert(item).second) {
            out.push_back(std::move(item));
        }
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
        if (pos < src.size() && src[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < src.size() && src[pos] == ']') return true;
        return false;
    }
    return false;
}

inline bool parse_key(std::string_view raw, std::string& out) {
    const std::string t = trim(raw);
    if (t.empty()) return false;
    if (t.front() == '"') {
        size_t pos = 0;
        if (!parse_toml_string(t, pos, out)) return false;
        return trim(std::string_view(t).substr(pos)).empty();
    }
    out = t;
    return true;
}

} // namespace detail

inline std::string serialize_toml(const AppGridOrder& order) {
    std::ostringstream oss;
    oss << "version = 1\nroot = [";
    for (size_t i = 0; i < order.root_order.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << detail::escape_toml_string(order.root_order[i]);
    }
    oss << "]\n\n[folders]\n";

    std::vector<std::string> titles;
    titles.reserve(order.folder_orders.size());
    for (const auto& [title, _] : order.folder_orders) {
        titles.push_back(title);
    }
    std::sort(titles.begin(), titles.end());

    for (const auto& title : titles) {
        const auto& ids = order.folder_orders.at(title);
        oss << detail::escape_toml_string(title) << " = [";
        for (size_t i = 0; i < ids.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << detail::escape_toml_string(ids[i]);
        }
        oss << "]\n";
    }
    return oss.str();
}

inline bool parse_toml(std::string_view content, AppGridOrder& out) {
    AppGridOrder parsed;
    bool in_folders = false;
    bool saw_root = false;

    size_t line_start = 0;
    while (line_start <= content.size()) {
        size_t line_end = content.find('\n', line_start);
        if (line_end == std::string_view::npos) line_end = content.size();
        const std::string line = detail::trim(content.substr(line_start, line_end - line_start));
        line_start = (line_end < content.size()) ? (line_end + 1) : (content.size() + 1);

        if (line.empty() || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            in_folders = (detail::trim(std::string_view(line).substr(1, line.size() - 2)) == "folders");
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key;
        if (!detail::parse_key(std::string_view(line).substr(0, eq), key) || key.empty()) continue;
        const std::string_view val = std::string_view(line).substr(eq + 1);

        if (!in_folders) {
            if (key == "root") {
                std::vector<std::string> arr;
                if (detail::parse_toml_string_array(val, arr)) {
                    parsed.root_order = std::move(arr);
                    saw_root = true;
                }
            }
        } else {
            std::vector<std::string> arr;
            if (detail::parse_toml_string_array(val, arr)) {
                parsed.folder_orders[key] = std::move(arr);
            }
        }
    }

    if (!saw_root || (parsed.root_order.empty() && parsed.folder_orders.empty())) {
        return false;
    }
    out = std::move(parsed);
    return true;
}

inline bool load_order(const std::filesystem::path& path, AppGridOrder& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream oss;
    oss << in.rdbuf();
    return parse_toml(oss.str(), out);
}

inline bool save_order_atomic(const std::filesystem::path& path,
                              const AppGridOrder& order,
                              std::string* error_out = nullptr) {
    return tinexus::common::write_file_atomic_locked(path, serialize_toml(order), error_out, 0644);
}

/**
 * @brief Resolves which folder (if any) previously owned desktop_id so a reinstalled
 *        app returns to its original folder and slot even if its category classification
 *        changed or was missing on the previous scan.
 */
inline std::string find_saved_folder_for_app(const AppGridOrder& order, std::string_view desktop_id) {
    for (const auto& [title, ids] : order.folder_orders) {
        if (std::find(ids.begin(), ids.end(), desktop_id) != ids.end()) {
            return title;
        }
    }
    return {};
}

} // namespace tinexus::common::appgrid

#endif // TINEXUS_COMMON_APP_GRID_ORDER_STORE_HPP
