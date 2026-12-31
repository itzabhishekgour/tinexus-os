// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// DesktopEntryResolver.hpp — Pure C++20 XDG .desktop Entry Indexer & Lookup
// ============================================================================
// Scans standard XDG application directories once (or on reload) to map
// Wayland app_ids, StartupWMClass values, and Exec binaries to display names
// and Freedesktop Icon= names. Zero Qt dependencies (safe for any daemon).
// ============================================================================

#include <common/AppId.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tinexus::common {

struct DesktopEntryInfo {
    std::string desktop_id;        // e.g. "firefox" or "tinexus-terminal"
    std::string desktop_file_name; // e.g. "firefox.desktop"
    std::string name;              // e.g. "Web Browser"
    std::string icon;              // e.g. "web-browser" or "/usr/share/..."
    std::string exec;              // cleaned Exec without field codes (%u, %F)
    std::string wm_class;          // StartupWMClass if present
    std::vector<std::string> mime_types; // lowercase MimeType entries
    std::vector<desktop::DesktopActionInfo> actions;
    bool        terminal{false};
    bool        single_main_window{false};
    bool        no_display{false};
};

class DesktopEntryResolver {
public:
    static DesktopEntryResolver& instance() {
        static DesktopEntryResolver inst;
        return inst;
    }

    void reload() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_entries.clear();
        m_by_key.clear();
        m_exact_by_key.clear();
        m_loaded = true;

        const std::vector<std::filesystem::path> dirs = desktop::standard_desktop_dirs();

        std::error_code ec;
        for (const auto& dir : dirs) {
            if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
                continue;
            }
            for (const auto& file : std::filesystem::recursive_directory_iterator(dir, ec)) {
                if (ec || !file.is_regular_file(ec)) continue;
                if (file.path().extension() != ".desktop") continue;
                if (auto parsed = parse_file(file.path())) {
                    index_entry(std::move(*parsed));
                }
            }
        }
    }

    std::optional<DesktopEntryInfo> resolve(std::string_view query) {
        if (query.empty()) return std::nullopt;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_loaded) {
            m_mutex.unlock();
            reload();
            m_mutex.lock();
        }

        const std::string q = to_lower(trim(query));
        if (auto idx = lookup_locked(q)) return m_entries[*idx];

        const std::string stripped = strip_desktop_suffix(q);
        if (auto idx = lookup_locked(stripped)) return m_entries[*idx];

        const std::string base_exec = extract_binary_name(stripped);
        if (auto idx = lookup_locked(base_exec)) return m_entries[*idx];

        // Reverse-DNS tail (e.g. "org.mozilla.firefox" -> "firefox")
        if (auto dot = stripped.rfind('.'); dot != std::string::npos && dot + 1 < stripped.size()) {
            const std::string tail = stripped.substr(dot + 1);
            if (auto idx = lookup_locked(tail)) return m_entries[*idx];
        }

        const std::string canonical = get_canonical_app_id(stripped);
        if (auto idx = lookup_locked(canonical)) return m_entries[*idx];

        return std::nullopt;
    }

    std::optional<DesktopEntryInfo> resolve_exact(std::string_view query) {
        if (query.empty()) return std::nullopt;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_loaded) {
            m_mutex.unlock();
            reload();
            m_mutex.lock();
        }
        const std::string q = strip_desktop_suffix(to_lower(trim(query)));
        if (q.empty()) return std::nullopt;
        if (auto idx = lookup_exact_locked(q)) return m_entries[*idx];
        return std::nullopt;
    }

    std::optional<desktop::DesktopActionInfo> find_new_window_action(std::string_view query) {
        if (auto entry = resolve_exact(query)) {
            return desktop::find_new_window_action(entry->actions);
        }
        if (auto entry = resolve(query)) {
            return desktop::find_new_window_action(entry->actions);
        }
        return std::nullopt;
    }

    // Strict exact matching for window restore/focus: NO substring heuristics.
    // Matches exact desktop_id, exact StartupWMClass, or the explicit Settings app_id alias.
    bool matches_app_id_exact(std::string_view query, std::string_view window_app_id) {
        const std::string q = strip_desktop_suffix(to_lower(trim(query)));
        const std::string w = strip_desktop_suffix(to_lower(trim(window_app_id)));
        if (q.empty() || w.empty()) return false;
        if (q == w) return true;

        // Explicit first-party Settings mapping (tinexus-settings.desktop <-> io.tinexus.shell.Settings)
        const auto is_settings_id = [](std::string_view s) {
            return s == "tinexus-settings" || s == "tinexus-settings-ui" ||
                   s == "io.tinexus.shell.settings";
        };
        if (is_settings_id(q) && is_settings_id(w)) return true;

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_loaded) {
            m_mutex.unlock();
            reload();
            m_mutex.lock();
        }

        const auto entry_matches = [](const DesktopEntryInfo& e, std::string_view key) {
            if (!e.desktop_id.empty() && to_lower(e.desktop_id) == key) return true;
            if (!e.wm_class.empty() && to_lower(e.wm_class) == key) return true;
            return false;
        };

        if (auto q_idx = lookup_exact_locked(q)) {
            if (entry_matches(m_entries[*q_idx], w)) return true;
        }
        if (auto w_idx = lookup_exact_locked(w)) {
            if (entry_matches(m_entries[*w_idx], q)) return true;
        }
        // Also compare resolved entries directly (handles e.g. com.google.Chrome vs google-chrome via StartupWMClass).
        auto q_idx = lookup_exact_locked(q);
        auto w_idx = lookup_exact_locked(w);
        if (q_idx && w_idx) {
            const auto& qe = m_entries[*q_idx];
            const auto& we = m_entries[*w_idx];
            if (!qe.wm_class.empty() && !we.wm_class.empty() &&
                to_lower(qe.wm_class) == to_lower(we.wm_class)) {
                return true;
            }
            if (!qe.wm_class.empty() && to_lower(qe.wm_class) == to_lower(we.desktop_id)) {
                return true;
            }
            if (!we.wm_class.empty() && to_lower(we.wm_class) == to_lower(qe.desktop_id)) {
                return true;
            }
        }
        return false;
    }

    std::vector<DesktopEntryInfo> list_apps_for_mime(std::string_view mime_type) {
        std::vector<DesktopEntryInfo> exact;
        std::vector<DesktopEntryInfo> wildcard;
        const std::string target = to_lower(trim(mime_type));
        if (target.empty()) return exact;

        const auto slash = target.find('/');
        const std::string target_super = (slash != std::string::npos) ? target.substr(0, slash) + "/*" : std::string{};

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_loaded) {
            m_mutex.unlock();
            reload();
            m_mutex.lock();
        }

        std::unordered_map<std::string, bool> seen;
        for (const auto& entry : m_entries) {
            if (entry.no_display || entry.exec.empty()) continue;
            if (desktop::is_blocked_desktop_entry(entry.desktop_file_name, entry.name, entry.exec)) continue;
            if (seen.contains(entry.desktop_id)) continue;

            bool matched_exact = false;
            bool matched_wild = false;
            for (const auto& m : entry.mime_types) {
                if (m == target) {
                    matched_exact = true;
                    break;
                }
                if (!target_super.empty() && m == target_super) {
                    matched_wild = true;
                }
            }
            if (matched_exact) {
                seen[entry.desktop_id] = true;
                exact.push_back(entry);
            } else if (matched_wild) {
                seen[entry.desktop_id] = true;
                wildcard.push_back(entry);
            }
        }

        auto cmp = [](const DesktopEntryInfo& a, const DesktopEntryInfo& b) {
            return to_lower(a.name) < to_lower(b.name);
        };
        std::sort(exact.begin(), exact.end(), cmp);
        std::sort(wildcard.begin(), wildcard.end(), cmp);
        exact.insert(exact.end(), wildcard.begin(), wildcard.end());
        return exact;
    }

    std::vector<DesktopEntryInfo> list_visible_apps() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_loaded) {
            m_mutex.unlock();
            reload();
            m_mutex.lock();
        }
        std::vector<DesktopEntryInfo> out;
        std::unordered_map<std::string, bool> seen;
        for (const auto& entry : m_entries) {
            if (entry.no_display || entry.exec.empty()) continue;
            if (desktop::is_blocked_desktop_entry(entry.desktop_file_name, entry.name, entry.exec)) continue;
            if (seen.contains(entry.desktop_id)) continue;
            seen[entry.desktop_id] = true;
            out.push_back(entry);
        }
        std::sort(out.begin(), out.end(), [](const DesktopEntryInfo& a, const DesktopEntryInfo& b) {
            return to_lower(a.name) < to_lower(b.name);
        });
        return out;
    }

private:
    DesktopEntryResolver() = default;

    static std::string to_lower(std::string_view s) {
        return desktop::to_lower(s);
    }

    static std::string trim(std::string_view s) {
        return desktop::trim(s);
    }

    static std::string strip_desktop_suffix(std::string_view s) {
        return desktop::strip_desktop_suffix(s);
    }

    static std::string extract_binary_name(std::string_view exec_line) {
        return desktop::extract_exec_binary(exec_line);
    }

    static std::optional<DesktopEntryInfo> parse_file(const std::filesystem::path& path) {
        desktop::DesktopFilterOptions opts;
        opts.check_try_exec = false;
        opts.allow_no_display = true;
        opts.apply_blocklist = false;
        opts.require_exec = false;

        auto parsed = desktop::parse_desktop_entry(path, opts);
        if (!parsed || parsed->type != "Application") {
            return std::nullopt;
        }

        DesktopEntryInfo info;
        info.desktop_id = std::move(parsed->desktop_id);
        info.desktop_file_name = std::move(parsed->desktop_file_name);
        info.name = std::move(parsed->name);
        info.icon = std::move(parsed->icon);
        info.exec = std::move(parsed->exec);
        info.wm_class = std::move(parsed->wm_class);
        info.mime_types = std::move(parsed->mime_types);
        info.actions = std::move(parsed->actions);
        info.terminal = parsed->terminal;
        info.single_main_window = parsed->single_main_window;
        info.no_display = parsed->no_display;
        return info;
    }

    static int entry_priority(const DesktopEntryInfo& e) {
        int score = 0;
        if (!e.no_display) score += 100;
        if (!e.icon.empty()) score += 20;
        if (e.desktop_id.starts_with("tinexus-")) score += 10;
        return score;
    }

    void index_key(const std::string& raw_key, size_t idx) {
        if (raw_key.empty()) return;
        const std::string key = to_lower(raw_key);
        auto it = m_by_key.find(key);
        if (it == m_by_key.end() || entry_priority(m_entries[idx]) > entry_priority(m_entries[it->second])) {
            m_by_key[key] = idx;
        }
    }

    void index_entry(DesktopEntryInfo info) {
        const size_t idx = m_entries.size();
        const std::string id_low = to_lower(info.desktop_id);
        const std::string wm_low = to_lower(info.wm_class);
        const std::string bin_low = extract_binary_name(info.exec);
        const std::string can_low = get_canonical_app_id(id_low);

        m_entries.push_back(std::move(info));

        index_key(id_low, idx);
        index_key(wm_low, idx);
        index_key(bin_low, idx);
        index_key(can_low, idx);
        if (auto dot = id_low.rfind('.'); dot != std::string::npos && dot + 1 < id_low.size()) {
            index_key(id_low.substr(dot + 1), idx);
        }

        index_exact_key(id_low, idx);
        index_exact_key(wm_low, idx);
    }

    void index_exact_key(const std::string& raw_key, size_t idx) {
        if (raw_key.empty()) return;
        const std::string key = to_lower(raw_key);
        auto it = m_exact_by_key.find(key);
        if (it == m_exact_by_key.end() || entry_priority(m_entries[idx]) > entry_priority(m_entries[it->second])) {
            m_exact_by_key[key] = idx;
        }
    }

    std::optional<size_t> lookup_exact_locked(const std::string& key) const {
        if (key.empty()) return std::nullopt;
        auto it = m_exact_by_key.find(key);
        if (it != m_exact_by_key.end()) return it->second;
        return std::nullopt;
    }

    std::optional<size_t> lookup_locked(const std::string& key) const {
        if (key.empty()) return std::nullopt;
        auto it = m_by_key.find(key);
        if (it != m_by_key.end()) return it->second;
        return std::nullopt;
    }

    std::mutex m_mutex;
    bool m_loaded{false};
    std::vector<DesktopEntryInfo> m_entries;
    std::unordered_map<std::string, size_t> m_by_key;
    std::unordered_map<std::string, size_t> m_exact_by_key;
};

} // namespace tinexus::common
