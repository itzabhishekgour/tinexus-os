// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// DesktopEntryFilter.hpp — Unified Pure C++20 XDG .desktop Parser & Filter
// ============================================================================
// Shared by tinexus-shell (AppGridOverview), tinexus-launcher (Command
// Palette), tinexus_indexer (tinexus-searchd), and DesktopEntryResolver.
// Enforces Freedesktop Desktop Entry Spec filtering (Type=Application,
// NoDisplay, Hidden, OnlyShowIn, NotShowIn, TryExec) plus platform service
// binary/ID blocklisting so internal daemons/trays (e.g. tinexus-dock /
// restintray) never surface as user-facing applications.
// ============================================================================

#include <algorithm>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <unordered_set>
#include <vector>

namespace tinexus::common::desktop {

inline std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

inline std::string_view trim_sv(std::string_view sv) {
    size_t a = 0;
    while (a < sv.size() && std::isspace(static_cast<unsigned char>(sv[a]))) {
        ++a;
    }
    size_t b = sv.size();
    while (b > a && std::isspace(static_cast<unsigned char>(sv[b - 1]))) {
        --b;
    }
    return sv.substr(a, b - a);
}

inline std::string trim(std::string_view sv) {
    return std::string(trim_sv(sv));
}

inline std::string strip_desktop_suffix(std::string_view s) {
    constexpr std::string_view kExt = ".desktop";
    if (s.size() > kExt.size()) {
        const std::string tail = to_lower(s.substr(s.size() - kExt.size()));
        if (tail == kExt) {
            return std::string(s.substr(0, s.size() - kExt.size()));
        }
    }
    return std::string(s);
}

inline std::vector<std::string> split_semicolon(std::string_view sv, bool lowercase = false) {
    std::vector<std::string> results;
    size_t start = 0;
    while (start <= sv.size()) {
        size_t semi = sv.find(';', start);
        std::string_view part = (semi == std::string_view::npos)
            ? sv.substr(start)
            : sv.substr(start, semi - start);
        std::string cleaned = lowercase ? to_lower(trim_sv(part)) : trim(part);
        if (!cleaned.empty()) {
            results.push_back(std::move(cleaned));
        }
        if (semi == std::string_view::npos) {
            break;
        }
        start = semi + 1;
    }
    return results;
}

inline bool list_contains_icase(std::string_view semi_list, std::string_view target) {
    const std::string tgt = to_lower(trim_sv(target));
    if (tgt.empty()) return false;
    for (const auto& item : split_semicolon(semi_list, /*lowercase=*/true)) {
        if (item == tgt) return true;
    }
    return false;
}

inline bool is_true_value(std::string_view val) {
    const std::string low = to_lower(trim_sv(val));
    return low == "true" || low == "1";
}

inline std::string clean_exec_field_codes(std::string_view raw_exec, bool keep_percent_escape = false) {
    std::string out;
    out.reserve(raw_exec.size());
    for (size_t i = 0; i < raw_exec.size(); ++i) {
        if (raw_exec[i] == '%' && i + 1 < raw_exec.size()) {
            const char code = raw_exec[i + 1];
            if (code == '%') {
                out += keep_percent_escape ? "%%" : "%";
                ++i;
                continue;
            }
            if (code == 'f' || code == 'F' || code == 'u' || code == 'U' ||
                code == 'i' || code == 'c' || code == 'k' || code == 'm' ||
                code == 'd' || code == 'D' || code == 'n' || code == 'N' ||
                code == 'v') {
                ++i;
                continue;
            }
        }
        out.push_back(raw_exec[i]);
    }
    return trim(out);
}

inline std::string extract_exec_binary(std::string_view raw_exec) {
    std::string cleaned;
    cleaned.reserve(raw_exec.size());
    for (char c : raw_exec) {
        if (c != '"' && c != '\'') {
            cleaned.push_back(c);
        }
    }
    std::istringstream iss(cleaned);
    std::string tok;
    while (iss >> tok) {
        const std::string low = to_lower(tok);
        if (low == "env" || low == "sudo" || low == "pkexec" ||
            low == "sh" || low == "/bin/sh" || low == "bash" || low == "/bin/bash" ||
            low == "-c" || low == "-e") {
            continue;
        }
        if (!low.empty() && low[0] == '-') continue;
        if (tok.find('=') != std::string::npos) continue;
        auto slash = low.find_last_of('/');
        return (slash == std::string::npos) ? low : low.substr(slash + 1);
    }
    return {};
}

// Extract the actual program path/name (preserving case & directory) from an Exec= line.
// Handles quoted paths (e.g. "/opt/foo/bar" %u) and skips env / KEY=VAL prefixes.
inline std::string extract_exec_executable(std::string_view raw_exec) {
    size_t i = 0;
    const size_t n = raw_exec.size();
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(raw_exec[i]))) ++i;
        if (i >= n) break;

        std::string tok;
        if (raw_exec[i] == '"' || raw_exec[i] == '\'') {
            const char q = raw_exec[i++];
            while (i < n && raw_exec[i] != q) {
                if (raw_exec[i] == '\\' && q == '"' && i + 1 < n) ++i;
                tok.push_back(raw_exec[i++]);
            }
            if (i < n) ++i;
        } else {
            while (i < n && !std::isspace(static_cast<unsigned char>(raw_exec[i]))) {
                if (raw_exec[i] == '\\' && i + 1 < n) ++i;
                tok.push_back(raw_exec[i++]);
            }
        }
        if (tok.empty()) continue;
        const std::string low = to_lower(tok);
        if (low == "env" || low == "/usr/bin/env" || low == "sudo" || low == "pkexec") {
            continue;
        }
        if (tok.front() == '-') continue;
        if (tok.find('=') != std::string::npos && tok.find('/') == std::string::npos) continue;
        return tok;
    }
    return {};
}

inline bool is_executable_available(std::string_view raw_bin) {
    const std::string bin = trim(raw_bin);
    if (bin.empty()) return false;
    if (bin.find('/') != std::string::npos) {
        return ::access(bin.c_str(), X_OK) == 0;
    }
    const char* path_env = std::getenv("PATH");
    if (!path_env) path_env = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        if (dir.empty()) continue;
        const std::string full = dir + "/" + bin;
        if (::access(full.c_str(), X_OK) == 0) return true;
    }
    return false;
}

inline bool is_blocked_desktop_entry(std::string_view desktop_file_or_id,
                                     std::string_view name = {},
                                     std::string_view exec_line = {}) {
    static const std::unordered_set<std::string> kBlockedIds = {
        "tinexus-dock",
        "restintray",
        "io.tinexus.shell.dock",
        "tinexus-shell",
        "io.tinexus.shell",
        "io.tinexus.shell.topbar",
        "tinexus-launcher",
        "io.tinexus.shell.launcher",
        "tinexus-lock",
        "tinexus-polkit-agent",
        "tinexus-screencast-chooser",
        "tinexus-wallpaper",
        "tinexus-comp",
        "tinexus-serviced",
        "tinexus-app-installer",
        "calamares",
        "footclient",
        "foot-server",
        "org.freedesktop.xwayland",
        "org.kde.kded6",
        "org.kde.kiod6",
        "org.kde.ksecretd",
        "ktelnetservice6",
        "python3.14"
    };

    static const std::unordered_set<std::string> kBlockedBins = {
        "tinexus-dock",
        "restintray",
        "io.tinexus.shell.dock",
        "tinexus-shell",
        "tinexus-launcher",
        "tinexus-lock",
        "tinexus-polkit-agent",
        "tinexus-screencast-chooser",
        "tinexus-wallpaper",
        "tinexus-comp",
        "tinexus-serviced"
    };

    std::string id_norm = to_lower(trim_sv(desktop_file_or_id));
    if (auto slash = id_norm.find_last_of('/'); slash != std::string::npos) {
        id_norm = id_norm.substr(slash + 1);
    }
    id_norm = strip_desktop_suffix(id_norm);
    if (!id_norm.empty() && kBlockedIds.contains(id_norm)) {
        return true;
    }

    const std::string bin_norm = extract_exec_binary(exec_line);
    if (!bin_norm.empty() && kBlockedBins.contains(bin_norm)) {
        return true;
    }

    const std::string name_norm = to_lower(trim_sv(name));
    if (name_norm == "restintray") {
        return true;
    }

    return false;
}

struct DesktopActionInfo {
    std::string id;
    std::string name;
    std::string exec;
    std::string raw_exec;
    std::string icon;
};

inline std::optional<DesktopActionInfo> find_new_window_action(
    const std::vector<DesktopActionInfo>& actions) noexcept {
    for (const auto& a : actions) {
        const std::string id_low = to_lower(a.id);
        const std::string name_low = to_lower(a.name);
        if (id_low == "new-window" || id_low == "new_window" || id_low == "newwindow" ||
            name_low == "new window") {
            if (!a.exec.empty()) {
                return a;
            }
        }
    }
    return std::nullopt;
}

struct ParsedDesktopEntry {
    std::string desktop_id;
    std::string desktop_file_name;
    std::string name;
    std::string generic_name;
    std::string comment;
    std::string exec;
    std::string raw_exec;
    std::string exec_key;
    std::string try_exec;
    std::string icon;
    std::string type;
    std::string only_show_in;
    std::string not_show_in;
    std::string wm_class;
    std::string categories_raw;
    std::vector<std::string> categories;
    std::vector<std::string> keywords;
    std::vector<std::string> aliases;
    std::vector<std::string> mime_types;
    std::vector<DesktopActionInfo> actions;
    bool        no_display{false};
    bool        hidden{false};
    bool        terminal{false};
    bool        single_main_window{false};
};

struct DesktopFilterOptions {
    bool        check_try_exec{true};
    bool        check_exec_exists{true};
    bool        allow_no_display{false};
    bool        apply_blocklist{true};
    bool        require_exec{true};
    bool        keep_percent_escape_in_exec{false};
    std::string desktop_env{"Tinexus"};
};

inline std::optional<ParsedDesktopEntry> parse_desktop_entry(
    const std::filesystem::path& path,
    const DesktopFilterOptions& opts = {}) noexcept {
    std::ifstream file(path);
    if (!file.is_open()) {
        return std::nullopt;
    }

    ParsedDesktopEntry entry;
    entry.desktop_id = path.stem().string();
    entry.desktop_file_name = path.filename().string();

    if (opts.apply_blocklist && is_blocked_desktop_entry(entry.desktop_file_name)) {
        return std::nullopt;
    }

    bool in_desktop_entry = false;
    std::string current_action_id;
    std::vector<std::string> declared_action_ids;
    std::vector<DesktopActionInfo> parsed_actions;
    auto find_or_add_action = [&](const std::string& id) -> DesktopActionInfo& {
        for (auto& a : parsed_actions) {
            if (a.id == id) return a;
        }
        parsed_actions.push_back(DesktopActionInfo{id, {}, {}, {}, {}});
        return parsed_actions.back();
    };
    std::string line;
    while (std::getline(file, line)) {
        const std::string_view sv = trim_sv(line);
        if (sv.empty() || sv.front() == '#') {
            continue;
        }
        if (sv.front() == '[') {
            in_desktop_entry = (sv == "[Desktop Entry]");
            constexpr std::string_view kActPrefix = "[Desktop Action ";
            if (sv.size() > kActPrefix.size() + 1 &&
                sv.substr(0, kActPrefix.size()) == kActPrefix &&
                sv.back() == ']') {
                current_action_id = std::string(trim_sv(
                    sv.substr(kActPrefix.size(), sv.size() - kActPrefix.size() - 1)));
            } else {
                current_action_id.clear();
            }
            continue;
        }
        if (!in_desktop_entry && current_action_id.empty()) {
            continue;
        }

        const size_t eq = sv.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = trim_sv(sv.substr(0, eq));
        const std::string_view val = trim_sv(sv.substr(eq + 1));

        if (!current_action_id.empty()) {
            auto& act = find_or_add_action(current_action_id);
            if (key == "Name" && act.name.empty()) {
                act.name = std::string(val);
            } else if (key == "Exec" && act.raw_exec.empty()) {
                act.raw_exec = std::string(val);
                act.exec = clean_exec_field_codes(val, opts.keep_percent_escape_in_exec);
            } else if (key == "Icon" && act.icon.empty()) {
                act.icon = std::string(val);
            }
            continue;
        }

        if (key == "Name" && entry.name.empty()) {
            entry.name = std::string(val);
        } else if (key == "GenericName" && entry.generic_name.empty()) {
            entry.generic_name = std::string(val);
        } else if (key == "Comment" && entry.comment.empty()) {
            entry.comment = std::string(val);
        } else if (key == "Exec" && entry.raw_exec.empty()) {
            entry.raw_exec = std::string(val);
            entry.exec = clean_exec_field_codes(val, opts.keep_percent_escape_in_exec);
            entry.exec_key = extract_exec_binary(entry.exec);
        } else if (key == "TryExec" && entry.try_exec.empty()) {
            entry.try_exec = std::string(val);
        } else if (key == "Icon" && entry.icon.empty()) {
            entry.icon = std::string(val);
        } else if (key == "Type" && entry.type.empty()) {
            entry.type = std::string(val);
        } else if (key == "OnlyShowIn" && entry.only_show_in.empty()) {
            entry.only_show_in = std::string(val);
        } else if (key == "NotShowIn" && entry.not_show_in.empty()) {
            entry.not_show_in = std::string(val);
        } else if (key == "StartupWMClass" && entry.wm_class.empty()) {
            entry.wm_class = std::string(val);
        } else if (key == "Categories" && entry.categories_raw.empty()) {
            entry.categories_raw = std::string(val);
            entry.categories = split_semicolon(val);
        } else if (key == "Keywords" && entry.keywords.empty()) {
            entry.keywords = split_semicolon(val);
        } else if ((key == "X-Tinexus-Aliases" || key == "Aliases") && entry.aliases.empty()) {
            entry.aliases = split_semicolon(val);
        } else if (key == "MimeType" && !val.empty()) {
            auto parsed_mimes = split_semicolon(val, /*lowercase=*/true);
            entry.mime_types.insert(entry.mime_types.end(),
                                    std::make_move_iterator(parsed_mimes.begin()),
                                    std::make_move_iterator(parsed_mimes.end()));
        } else if (key == "Actions" && declared_action_ids.empty()) {
            declared_action_ids = split_semicolon(val);
        } else if (key == "NoDisplay") {
            entry.no_display = is_true_value(val);
        } else if (key == "Hidden") {
            entry.hidden = is_true_value(val);
        } else if (key == "Terminal") {
            entry.terminal = is_true_value(val);
        } else if (key == "SingleMainWindow") {
            entry.single_main_window = is_true_value(val);
        }
    }

    for (const auto& act_id : declared_action_ids) {
        for (auto& a : parsed_actions) {
            if (a.id == act_id && !a.name.empty() && !a.exec.empty()) {
                entry.actions.push_back(std::move(a));
                break;
            }
        }
    }

    if (entry.hidden) {
        return std::nullopt;
    }
    if (!opts.allow_no_display && entry.no_display) {
        return std::nullopt;
    }
    if (entry.name.empty() || (opts.require_exec && entry.exec.empty())) {
        return std::nullopt;
    }
    if (!entry.type.empty() && entry.type != "Application") {
        return std::nullopt;
    }
    if (!opts.desktop_env.empty()) {
        if (!entry.only_show_in.empty() && !list_contains_icase(entry.only_show_in, opts.desktop_env)) {
            return std::nullopt;
        }
        if (!entry.not_show_in.empty() && list_contains_icase(entry.not_show_in, opts.desktop_env)) {
            return std::nullopt;
        }
    }
    if (opts.check_try_exec && !entry.try_exec.empty() && !is_executable_available(entry.try_exec)) {
        return std::nullopt;
    }
    if (opts.check_exec_exists && !entry.raw_exec.empty()) {
        const std::string exec_prog = extract_exec_executable(entry.raw_exec);
        if (!exec_prog.empty() && !is_executable_available(exec_prog)) {
            return std::nullopt;
        }
    }
    if (opts.apply_blocklist && is_blocked_desktop_entry(entry.desktop_file_name, entry.name, entry.exec)) {
        return std::nullopt;
    }

    return entry;
}

inline std::vector<std::filesystem::path> standard_desktop_dirs() {
    std::vector<std::filesystem::path> dirs;
    auto push_unique = [&](const std::filesystem::path& p) {
        if (p.empty()) return;
        for (const auto& existing : dirs) {
            if (existing == p) return;
        }
        dirs.push_back(p);
    };
    if (const char* xdg_home = std::getenv("XDG_DATA_HOME"); xdg_home && *xdg_home) {
        push_unique(std::filesystem::path(xdg_home) / "applications");
        push_unique(std::filesystem::path(xdg_home) / "flatpak/exports/share/applications");
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        push_unique(std::filesystem::path(home) / ".local/share/applications");
        push_unique(std::filesystem::path(home) / ".local/share/flatpak/exports/share/applications");
    }
    if (const char* xdg_dirs = std::getenv("XDG_DATA_DIRS"); xdg_dirs && *xdg_dirs) {
        std::stringstream ss(xdg_dirs);
        std::string item;
        while (std::getline(ss, item, ':')) {
            if (!item.empty()) {
                push_unique(std::filesystem::path(item) / "applications");
            }
        }
    }
    push_unique("/var/lib/flatpak/exports/share/applications");
    push_unique("/var/lib/snapd/desktop/applications");
    push_unique("/usr/local/share/applications");
    push_unique("/usr/share/applications");
    return dirs;
}

// Collect effective .desktop paths across priority-ordered directories, applying
// XDG desktop-ID shadowing BEFORE parsing so a Hidden=true/NoDisplay=true override
// in a higher-priority directory (e.g. /usr/local/share/applications) suppresses
// the lower-priority entry with the same filename.
inline std::vector<std::filesystem::path> collect_effective_desktop_files(
    const std::vector<std::filesystem::path>& dirs) {
    std::vector<std::filesystem::path> result;
    std::unordered_set<std::string> seen_desktop_ids;
    std::unordered_set<std::string> seen_canonical_paths;
    std::error_code ec;

    for (const auto& dir : dirs) {
        if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
            ec.clear();
            continue;
        }
        std::vector<std::filesystem::directory_entry> entries;
        for (const auto& entry : std::filesystem::directory_iterator(
                 dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (ec) break;
            entries.push_back(entry);
        }
        ec.clear();

        // Sort tinexus-*.desktop entries first within each directory so branded
        // entries win name/exec deduplication over upstream wrappers.
        std::sort(entries.begin(), entries.end(),
                  [](const std::filesystem::directory_entry& a,
                     const std::filesystem::directory_entry& b) {
                      const std::string fa = a.path().filename().string();
                      const std::string fb = b.path().filename().string();
                      const bool ta = fa.rfind("tinexus-", 0) == 0;
                      const bool tb = fb.rfind("tinexus-", 0) == 0;
                      if (ta != tb) return ta;
                      return fa < fb;
                  });

        for (const auto& entry : entries) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".desktop") {
                ec.clear();
                continue;
            }
            const std::string desktop_id = entry.path().filename().string();
            if (!seen_desktop_ids.insert(desktop_id).second) {
                continue;
            }
            std::error_code canon_ec;
            const std::filesystem::path canon = std::filesystem::canonical(entry.path(), canon_ec);
            const std::string canon_str = canon_ec ? entry.path().string() : canon.string();
            if (!seen_canonical_paths.insert(canon_str).second) {
                continue;
            }
            result.push_back(entry.path());
        }
    }
    return result;
}

} // namespace tinexus::common::desktop
