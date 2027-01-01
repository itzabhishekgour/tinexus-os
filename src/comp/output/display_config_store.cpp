// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/output/display_config_store.hpp"
#include "common/logger.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::comp {

namespace {

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string unquote(const std::string& raw) {
    std::string t = trim(raw);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') {
        std::string out;
        out.reserve(t.size() - 2);
        for (size_t i = 1; i + 1 < t.size(); ++i) {
            if (t[i] == '\\' && i + 2 < t.size()) {
                ++i;
            }
            out.push_back(t[i]);
        }
        return out;
    }
    return t;
}

std::string escape_toml(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        if (c == '\n' || c == '\r') {
            out.push_back(' ');
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string sanitize_id_part(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '|' || c == '\n' || c == '\r' || c == '\t' || c == '=') {
            out.push_back('_');
        } else if (c >= 0x20 && c < 0x7F) {
            out.push_back(static_cast<char>(c));
        }
    }
    return trim(out);
}

bool write_all_fd(int fd, const std::string& data, int& out_errno) {
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::write(fd, data.data() + sent, data.size() - sent);
        if (n > 0) {
            sent += static_cast<size_t>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            out_errno = (n < 0) ? errno : EIO;
            return false;
        }
    }
    return true;
}

bool atomic_write_file(const std::string& target_path,
                       const std::string& content,
                       const char* label,
                       std::string* error_out) {
    auto record_error = [&](const char* step, int err_code, const std::string& path) {
        const std::string msg = std::string(step) + " failed (errno=" + std::to_string(err_code) +
                                ": " + std::strerror(err_code) + ")";
        log::error("[DisplayStore] Failed to save {} '{}' at step {} (errno={}: {})",
                   label, path, step, err_code, std::strerror(err_code));
        if (error_out) {
            *error_out = msg;
        }
    };

    const std::string tmp = target_path + ".tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        record_error("open", errno, tmp);
        return false;
    }

    int io_err = 0;
    std::error_code ec;
    if (!write_all_fd(fd, content, io_err)) {
        ::close(fd);
        std::filesystem::remove(tmp, ec);
        record_error("write", io_err, tmp);
        return false;
    }
    if (::fchmod(fd, 0644) != 0) {
        io_err = errno;
        ::close(fd);
        std::filesystem::remove(tmp, ec);
        record_error("fchmod", io_err, tmp);
        return false;
    }
    if (::fsync(fd) != 0) {
        io_err = errno;
        ::close(fd);
        std::filesystem::remove(tmp, ec);
        record_error("fsync", io_err, tmp);
        return false;
    }
    if (::close(fd) != 0) {
        io_err = errno;
        std::filesystem::remove(tmp, ec);
        record_error("close", io_err, tmp);
        return false;
    }
    std::filesystem::rename(tmp, target_path, ec);
    if (ec) {
        const int ren_err = ec.value() != 0 ? ec.value() : EIO;
        std::error_code rm_ec;
        std::filesystem::remove(tmp, rm_ec);
        record_error("rename", ren_err, target_path);
        return false;
    }
    return true;
}

std::string resolve_config_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/tinexus";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.config/tinexus";
    }
    return "/tmp/tinexus-config";
}

} // namespace

std::string DisplayConfigStore::default_config_path() {
    return resolve_config_dir() + "/displays.toml";
}

std::string DisplayConfigStore::default_legacy_settings_path() {
    return resolve_config_dir() + "/settings.toml";
}

std::string DisplayConfigStore::make_stable_id(const std::string& make,
                                               const std::string& model,
                                               const std::string& serial,
                                               const std::string& connector) {
    const std::string mk = sanitize_id_part(make);
    const std::string md = sanitize_id_part(model);
    const std::string sr = sanitize_id_part(serial);
    if (!mk.empty() || !md.empty() || !sr.empty()) {
        return "edid:" + mk + ":" + md + ":" + sr;
    }
    return "conn:" + sanitize_id_part(connector.empty() ? "unknown" : connector);
}

std::string DisplayConfigStore::make_profile_key(std::vector<std::string> ids) {
    for (auto& id : ids) {
        id = sanitize_id_part(id);
    }
    std::sort(ids.begin(), ids.end());
    std::string out;
    for (size_t i = 0; i < ids.size(); ++i) {
        if (i > 0) out.push_back('|');
        out += ids[i];
    }
    return out;
}

MirrorLetterboxRect DisplayConfigStore::compute_mirror_letterbox(int32_t src_w, int32_t src_h,
                                                                 int32_t dst_w, int32_t dst_h) noexcept {
    MirrorLetterboxRect r{};
    if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        r.width = std::max(0, dst_w);
        r.height = std::max(0, dst_h);
        return r;
    }
    const double src_aspect = static_cast<double>(src_w) / static_cast<double>(src_h);
    const double dst_aspect = static_cast<double>(dst_w) / static_cast<double>(dst_h);
    if (src_aspect >= dst_aspect) {
        // Fit width, add top/bottom bars
        r.width = dst_w;
        r.height = std::clamp(static_cast<int32_t>(std::lround(static_cast<double>(dst_w) / src_aspect)), 1, dst_h);
        r.x = 0;
        r.y = (dst_h - r.height) / 2;
    } else {
        // Fit height, add left/right pillarbox bars
        r.height = dst_h;
        r.width = std::clamp(static_cast<int32_t>(std::lround(static_cast<double>(dst_h) * src_aspect)), 1, dst_w);
        r.x = (dst_w - r.width) / 2;
        r.y = 0;
    }
    return r;
}

void DisplayConfigStore::ensure_safe_layout(std::vector<OutputProfileEntry>& entries) noexcept {
    if (entries.empty()) return;

    bool any_enabled = false;
    for (const auto& e : entries) {
        if (e.enabled) {
            any_enabled = true;
            break;
        }
    }
    if (!any_enabled) {
        // Never leave the user without an enabled display.
        entries.front().enabled = true;
    }

    size_t primary_idx = entries.size();
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].enabled && entries[i].primary) {
            primary_idx = i;
            break;
        }
    }
    if (primary_idx == entries.size()) {
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].enabled) {
                primary_idx = i;
                break;
            }
        }
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        entries[i].primary = (i == primary_idx);
        entries[i].scale = std::clamp(entries[i].scale, 0.5f, 4.0f);
        entries[i].transform = static_cast<uint8_t>(entries[i].transform % 8);
    }
}

bool DisplayConfigStore::resolve_non_overlapping_extend_layout(
    std::vector<OutputProfileEntry>& entries) noexcept {
    struct Box {
        int32_t x{0};
        int32_t y{0};
        int32_t w{0};
        int32_t h{0};
    };

    auto logical_size = [](const OutputProfileEntry& e) -> std::pair<int32_t, int32_t> {
        if (e.width <= 0 || e.height <= 0) {
            return {0, 0};
        }
        const double sc = static_cast<double>(std::clamp(e.scale > 0.0f ? e.scale : 1.0f, 0.5f, 4.0f));
        int32_t lw = std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(e.width) / sc)));
        int32_t lh = std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(e.height) / sc)));
        if ((e.transform % 2) == 1) {
            std::swap(lw, lh);
        }
        return {lw, lh};
    };

    auto overlaps = [](const Box& a, const Box& b) noexcept {
        return a.x < b.x + b.w && a.x + a.w > b.x &&
               a.y < b.y + b.h && a.y + a.h > b.y;
    };

    // Collect enabled, non-mirrored entries with known dimensions.
    std::vector<size_t> active;
    active.reserve(entries.size());
    size_t primary_pos = 0;
    bool found_primary = false;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if (!e.enabled || !e.mirror_of.empty()) {
            continue;
        }
        const auto [lw, lh] = logical_size(e);
        if (lw <= 0 || lh <= 0) {
            continue;
        }
        if (!found_primary && e.primary) {
            primary_pos = active.size();
            found_primary = true;
        }
        active.push_back(i);
    }
    if (active.size() < 2) {
        return false;
    }

    // Anchor primary (or first enabled) output first so it stays stationary.
    std::swap(active[0], active[primary_pos]);

    std::vector<Box> placed;
    placed.reserve(active.size());
    bool any_moved = false;

    const auto& anchor_e = entries[active[0]];
    const auto [aw, ah] = logical_size(anchor_e);
    placed.push_back(Box{anchor_e.x, anchor_e.y, aw, ah});

    // Pass 1: Keep already non-overlapping entries where the user placed them.
    std::vector<size_t> pending_overlap;
    for (size_t k = 1; k < active.size(); ++k) {
        const size_t idx = active[k];
        const auto& e = entries[idx];
        const auto [w, h] = logical_size(e);
        const Box cur{e.x, e.y, w, h};
        bool collides = false;
        for (const auto& b : placed) {
            if (overlaps(cur, b)) {
                collides = true;
                break;
            }
        }
        if (!collides) {
            placed.push_back(cur);
        } else {
            pending_overlap.push_back(idx);
        }
    }

    // Pass 2: Snap every overlapping entry to the nearest non-overlapping adjacent edge.
    for (size_t idx : pending_overlap) {
        auto& e = entries[idx];
        const auto [w, h] = logical_size(e);
        const Box cur{e.x, e.y, w, h};

        bool exact_origin_collision = false;
        for (const auto& b : placed) {
            if (cur.x == b.x && cur.y == b.y) {
                exact_origin_collision = true;
                break;
            }
        }

        bool found = false;
        int32_t best_x = cur.x;
        int32_t best_y = cur.y;
        double best_dist2 = 0.0;
        int32_t best_dy = 0;

        auto consider = [&](int32_t cx, int32_t cy) {
            const Box cand{cx, cy, w, h};
            for (const auto& b : placed) {
                if (overlaps(cand, b)) {
                    return;
                }
            }
            const double dx = static_cast<double>(cx) - static_cast<double>(cur.x);
            const double dy = static_cast<double>(cy) - static_cast<double>(cur.y);
            const double dist2 = dx * dx + dy * dy;
            const int32_t ady = std::abs(cy - cur.y);
            if (!found ||
                dist2 < best_dist2 ||
                (dist2 == best_dist2 && (ady < best_dy ||
                                         (ady == best_dy && (cx < best_x || (cx == best_x && cy < best_y)))))) {
                found = true;
                best_x = cx;
                best_y = cy;
                best_dist2 = dist2;
                best_dy = ady;
            }
        };

        if (exact_origin_collision) {
            // Identical origin stacked at (b.x, b.y): prefer horizontal right edge flush with the box.
            for (const auto& b : placed) {
                if (cur.x == b.x && cur.y == b.y) {
                    consider(b.x + b.w, b.y);
                }
            }
        }
        if (!found) {
            for (const auto& b : placed) {
                consider(b.x - w, cur.y);
                consider(b.x + b.w, cur.y);
                consider(cur.x, b.y - h);
                consider(cur.x, b.y + b.h);
                consider(b.x - w, b.y);
                consider(b.x + b.w, b.y);
                consider(b.x, b.y - h);
                consider(b.x, b.y + b.h);
            }
        }

        if (found) {
            if (e.x != best_x || e.y != best_y) {
                e.x = best_x;
                e.y = best_y;
                any_moved = true;
            }
            placed.push_back(Box{best_x, best_y, w, h});
        } else {
            placed.push_back(cur);
        }
    }

    return any_moved;
}

void DisplayConfigStore::normalize_profile_projection(DisplayLayoutProfile& profile) noexcept {
    using tinexus::ipcd::protocol::DisplayProjectionMode;
    bool was_legacy_builtin = false;
    const DisplayProjectionMode mode =
        tinexus::ipcd::protocol::normalize_projection_mode_value(profile.projection_mode, &was_legacy_builtin);
    profile.projection_mode = static_cast<uint8_t>(mode);

    auto& entries = profile.entries;
    if (entries.empty()) {
        return;
    }

    auto is_builtin_name = [](const std::string& name) {
        return name.rfind("eDP", 0) == 0 ||
               name.rfind("LVDS", 0) == 0 ||
               name.rfind("DSI", 0) == 0;
    };

    if (was_legacy_builtin) {
        // Legacy mode 3 meant "BuiltInOnly": keep built-in (or primary/first) enabled only.
        size_t keep = entries.size();
        for (size_t i = 0; i < entries.size(); ++i) {
            if (is_builtin_name(entries[i].connector)) {
                keep = i;
                break;
            }
        }
        if (keep == entries.size()) {
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].primary) { keep = i; break; }
            }
        }
        if (keep == entries.size()) keep = 0;
        for (size_t i = 0; i < entries.size(); ++i) {
            entries[i].enabled = (i == keep);
            entries[i].primary = (i == keep);
            entries[i].mirror_of.clear();
        }
    } else if (mode == DisplayProjectionMode::Single) {
        size_t enabled_count = 0;
        size_t first_enabled = entries.size();
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].enabled) {
                if (first_enabled == entries.size()) first_enabled = i;
                ++enabled_count;
            }
        }
        if (enabled_count == 0) {
            size_t keep = 0;
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].primary) { keep = i; break; }
            }
            entries[keep].enabled = true;
        } else if (enabled_count > 1) {
            size_t keep = first_enabled;
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].enabled && entries[i].primary) { keep = i; break; }
            }
            for (size_t i = 0; i < entries.size(); ++i) {
                entries[i].enabled = (i == keep);
            }
        }
    }

    ensure_safe_layout(entries);
}

LegacyDisplaySettings DisplayConfigStore::load_legacy_settings(const std::string& settings_path) {
    LegacyDisplaySettings leg{};
    std::ifstream in(settings_path);
    if (!in.is_open()) return leg;

    std::string line;
    bool in_section = false;
    while (std::getline(in, line)) {
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.front() == '[') {
            in_section = true;
            continue;
        }
        // Only inspect top-level legacy keys to avoid [dock] or other sections.
        if (in_section) continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(t.substr(0, eq));
        const std::string v = unquote(t.substr(eq + 1));

        if (k == "resolution") {
            const size_t xp = v.find('x');
            if (xp != std::string::npos) {
                try {
                    const int32_t w = std::stoi(v.substr(0, xp));
                    const int32_t h = std::stoi(v.substr(xp + 1));
                    if (w > 0 && h > 0) {
                        leg.width = w;
                        leg.height = h;
                        leg.present = true;
                    }
                } catch (...) {}
            }
        } else if (k == "refresh_mhz") {
            try {
                const int32_t mhz = std::stoi(v);
                if (mhz > 0) {
                    leg.refresh_mhz = mhz;
                    leg.present = true;
                }
            } catch (...) {}
        } else if (k == "display_scale_idx") {
            static constexpr float kScales[] = {1.0f, 1.25f, 1.5f, 2.0f};
            try {
                const int idx = std::stoi(v);
                if (idx >= 0 && idx < 4) {
                    leg.scale = kScales[idx];
                    leg.present = true;
                }
            } catch (...) {}
        } else if (k == "display_scale") {
            try {
                leg.scale = std::clamp(std::stof(v), 0.5f, 4.0f);
                leg.present = true;
            } catch (...) {}
        } else if (k == "vrr_enabled") {
            leg.has_vrr = true;
            leg.vrr_enabled = (v == "true" || v == "1");
            leg.present = true;
        }
    }
    return leg;
}

bool DisplayConfigStore::load(const std::string& path) {
    m_profiles.clear();
    const std::string p = path.empty() ? default_config_path() : path;
    std::ifstream in(p);
    if (!in.is_open()) return false;

    DisplayLayoutProfile* cur_profile = nullptr;
    OutputProfileEntry* cur_entry = nullptr;
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') continue;
        if (t == "[[profile]]") {
            m_profiles.emplace_back();
            cur_profile = &m_profiles.back();
            cur_entry = nullptr;
            continue;
        }
        if (t == "[[profile.output]]") {
            if (!cur_profile) continue;
            cur_profile->entries.emplace_back();
            cur_entry = &cur_profile->entries.back();
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(t.substr(0, eq));
        const std::string v = unquote(t.substr(eq + 1));

        if (cur_entry) {
            try {
                if (k == "id") cur_entry->id = v;
                else if (k == "connector") cur_entry->connector = v;
                else if (k == "enabled") cur_entry->enabled = (v == "true" || v == "1");
                else if (k == "primary") cur_entry->primary = (v == "true" || v == "1");
                else if (k == "x") cur_entry->x = std::stoi(v);
                else if (k == "y") cur_entry->y = std::stoi(v);
                else if (k == "width") cur_entry->width = std::stoi(v);
                else if (k == "height") cur_entry->height = std::stoi(v);
                else if (k == "refresh_mhz") cur_entry->refresh_mhz = std::stoi(v);
                else if (k == "scale") cur_entry->scale = std::clamp(std::stof(v), 0.5f, 4.0f);
                else if (k == "transform") cur_entry->transform = static_cast<uint8_t>(std::stoi(v) % 8);
                else if (k == "vrr") cur_entry->vrr = (v == "true" || v == "1");
                else if (k == "mirror_of") cur_entry->mirror_of = v;
            } catch (...) {}
        } else if (cur_profile) {
            try {
                if (k == "key") cur_profile->profile_key = v;
                else if (k == "projection_mode") {
                    const int pm = std::stoi(v);
                    cur_profile->projection_mode = static_cast<uint8_t>(std::clamp(pm, 0, 3));
                }
            } catch (...) {}
        }
    }

    for (auto& prof : m_profiles) {
        normalize_profile_projection(prof);
    }
    return true;
}

bool DisplayConfigStore::save_atomic(const std::string& path, std::string* error_out) const {
    if (error_out) error_out->clear();
    const std::string p = path.empty() ? default_config_path() : path;
    std::error_code ec;
    const auto parent = std::filesystem::path(p).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            const int mk_err = ec.value() != 0 ? ec.value() : EIO;
            log::error("[DisplayStore] Failed to save displays.toml '{}' at step mkdir (errno={}: {})",
                       parent.string(), mk_err, std::strerror(mk_err));
            if (error_out) {
                *error_out = "mkdir failed (errno=" + std::to_string(mk_err) + ": " + std::strerror(mk_err) + ")";
            }
            return false;
        }
    }

    std::ostringstream oss;
    oss << "# Tinexus multi-display layout profiles (auto-managed)\n";
    oss << "version = 1\n\n";
    for (const auto& prof : m_profiles) {
        oss << "[[profile]]\n";
        oss << "key = \"" << escape_toml(prof.profile_key) << "\"\n";
        oss << "projection_mode = " << static_cast<int>(prof.projection_mode) << "\n\n";
        for (const auto& e : prof.entries) {
            oss << "[[profile.output]]\n";
            oss << "id = \"" << escape_toml(e.id) << "\"\n";
            oss << "connector = \"" << escape_toml(e.connector) << "\"\n";
            oss << "enabled = " << (e.enabled ? "true" : "false") << "\n";
            oss << "primary = " << (e.primary ? "true" : "false") << "\n";
            oss << "x = " << e.x << "\n";
            oss << "y = " << e.y << "\n";
            oss << "width = " << e.width << "\n";
            oss << "height = " << e.height << "\n";
            oss << "refresh_mhz = " << e.refresh_mhz << "\n";
            oss << "scale = " << e.scale << "\n";
            oss << "transform = " << static_cast<int>(e.transform % 8) << "\n";
            oss << "vrr = " << (e.vrr ? "true" : "false") << "\n";
            oss << "mirror_of = \"" << escape_toml(e.mirror_of) << "\"\n\n";
        }
    }

    return atomic_write_file(p, oss.str(), "displays.toml", error_out);
}

int DisplayConfigStore::nearest_scale_index(float scale) noexcept {
    static constexpr float kScales[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const float clamped = std::clamp(scale, 0.5f, 4.0f);
    int best = 0;
    float best_diff = std::fabs(clamped - kScales[0]);
    for (int i = 1; i < 4; ++i) {
        const float d = std::fabs(clamped - kScales[i]);
        if (d < best_diff) {
            best_diff = d;
            best = i;
        }
    }
    return best;
}

bool DisplayConfigStore::sync_legacy_scale_in_settings(const std::string& settings_path,
                                                       float canonical_scale,
                                                       std::string* error_out) {
    if (error_out) error_out->clear();
    if (settings_path.empty()) return false;
    std::ifstream in(settings_path);
    if (!in.is_open()) return false;

    const float clamped = std::clamp(canonical_scale, 0.5f, 4.0f);
    const int canonical_idx = nearest_scale_index(clamped);
    std::ostringstream scale_ss;
    scale_ss << clamped;
    const std::string canonical_scale_str = scale_ss.str();
    const std::string canonical_idx_str = std::to_string(canonical_idx);

    std::string section = "root";
    std::ostringstream out;
    std::string line;
    bool changed = false;
    bool first = true;

    while (std::getline(in, line)) {
        if (!first) out << '\n';
        first = false;

        const std::string t = trim(line);
        if (!t.empty() && t.front() == '[' && t.back() == ']') {
            section = trim(t.substr(1, t.size() - 2));
            out << line;
            continue;
        }
        if (t.empty() || t.front() == '#') {
            out << line;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            out << line;
            continue;
        }
        const std::string k = trim(line.substr(0, eq));
        const std::string v = unquote(line.substr(eq + 1));

        auto replace_value = [&](const std::string& new_val, bool& did_change) {
            if (v != new_val) {
                did_change = true;
                out << line.substr(0, eq + 1) << ' ' << new_val;
            } else {
                out << line;
            }
        };

        if (k == "display_scale_idx" && (section == "root" || section == "wallpaper")) {
            replace_value(canonical_idx_str, changed);
        } else if (k == "display_scale" && (section == "root" || section == "wallpaper")) {
            try {
                if (std::fabs(std::stof(v) - clamped) > 0.005f) {
                    changed = true;
                    out << line.substr(0, eq + 1) << ' ' << canonical_scale_str;
                } else {
                    out << line;
                }
            } catch (...) {
                changed = true;
                out << line.substr(0, eq + 1) << ' ' << canonical_scale_str;
            }
        } else if (k == "scale" && section == "display") {
            try {
                if (std::fabs(std::stof(v) - clamped) > 0.005f) {
                    changed = true;
                    out << line.substr(0, eq + 1) << ' ' << canonical_scale_str;
                } else {
                    out << line;
                }
            } catch (...) {
                changed = true;
                out << line.substr(0, eq + 1) << ' ' << canonical_scale_str;
            }
        } else {
            out << line;
        }
    }
    in.close();
    if (!changed) return false;
    out << '\n';

    return atomic_write_file(settings_path, out.str(), "settings.toml", error_out);
}

const OutputProfileEntry* DisplayConfigStore::find_output_entry(
    const std::string& id,
    const std::string& connector,
    const std::vector<std::string>& connected_ids) const noexcept {
    auto match_in_profile = [&](const DisplayLayoutProfile& p) -> const OutputProfileEntry* {
        for (const auto& e : p.entries) {
            if (!id.empty() && e.id == id) return &e;
        }
        for (const auto& e : p.entries) {
            if (!connector.empty() && e.connector == connector) return &e;
        }
        return nullptr;
    };

    if (!connected_ids.empty()) {
        const std::string key = make_profile_key(connected_ids);
        if (const auto* exact = find_profile(key)) {
            if (const auto* e = match_in_profile(*exact)) return e;
        }
    }

    if (connected_ids.size() <= 1) {
        for (const auto& p : m_profiles) {
            if (p.entries.size() == 1) {
                if (const auto* e = match_in_profile(p)) return e;
            }
        }
    }

    for (const auto& p : m_profiles) {
        if (const auto* e = match_in_profile(p)) return e;
    }
    return nullptr;
}

std::optional<float> DisplayConfigStore::find_output_scale(
    const std::string& id,
    const std::string& connector,
    const std::vector<std::string>& connected_ids) const noexcept {
    if (const auto* e = find_output_entry(id, connector, connected_ids)) {
        return std::clamp(e->scale, 0.5f, 4.0f);
    }
    return std::nullopt;
}

const DisplayLayoutProfile* DisplayConfigStore::find_profile(const std::string& profile_key) const noexcept {
    for (const auto& p : m_profiles) {
        if (p.profile_key == profile_key) return &p;
    }
    return nullptr;
}

bool DisplayConfigStore::should_start_output_disabled(
    const std::string& new_id,
    const std::string& new_connector,
    const std::vector<OutputProfileEntry>& existing_outputs) const noexcept {
    bool any_other_enabled = false;
    std::vector<std::string> ids;
    ids.reserve(existing_outputs.size() + 1);
    for (const auto& e : existing_outputs) {
        if (e.enabled) any_other_enabled = true;
        ids.push_back(e.id);
    }
    if (!any_other_enabled) {
        // Safety invariant: never leave the first/only display disabled.
        return false;
    }
    ids.push_back(new_id);
    const std::string key = make_profile_key(std::move(ids));
    const DisplayLayoutProfile* saved = find_profile(key);
    if (!saved) {
        return false;
    }
    DisplayLayoutProfile norm = *saved;
    normalize_profile_projection(norm);
    for (const auto& e : norm.entries) {
        if (!new_id.empty() && e.id == new_id) {
            return !e.enabled;
        }
    }
    for (const auto& e : norm.entries) {
        if (!new_connector.empty() && e.connector == new_connector) {
            return !e.enabled;
        }
    }
    return false;
}

void DisplayConfigStore::upsert_profile(DisplayLayoutProfile profile) {
    normalize_profile_projection(profile);
    for (auto& existing : m_profiles) {
        if (existing.profile_key == profile.profile_key) {
            existing = std::move(profile);
            return;
        }
    }
    m_profiles.push_back(std::move(profile));
}

DisplayLayoutProfile DisplayConfigStore::build_migrated_profile(
    const std::string& profile_key,
    const std::vector<OutputProfileEntry>& current_outputs,
    const LegacyDisplaySettings& legacy) const {
    DisplayLayoutProfile prof{};
    prof.profile_key = profile_key;
    prof.projection_mode = 0;
    prof.entries = current_outputs;
    if (legacy.present && !prof.entries.empty()) {
        // Apply legacy global settings to the primary/first entry only so multi-monitor
        // secondary displays keep their own native resolution/refresh instead of breaking.
        auto& first = prof.entries.front();
        if (legacy.width > 0 && legacy.height > 0) {
            first.width = legacy.width;
            first.height = legacy.height;
        }
        if (legacy.refresh_mhz > 0) {
            first.refresh_mhz = legacy.refresh_mhz;
        }
        if (legacy.scale >= 0.5f && legacy.scale <= 4.0f) {
            first.scale = legacy.scale;
        }
        if (legacy.has_vrr) {
            first.vrr = legacy.vrr_enabled;
        }
    }
    ensure_safe_layout(prof.entries);
    return prof;
}

} // namespace tinexus::comp
