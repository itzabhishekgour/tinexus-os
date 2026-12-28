// SPDX-License-Identifier: GPL-2.0-or-later
#include "AppPackageInspector.hpp"
#include "DebVersionGate.hpp"
#include "SubprocessHelper.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <regex>
#include <signal.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>

namespace tinexus::app_installer {
namespace {

std::string to_lower(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string strip_archive_suffix(const std::string& filename) {
    const std::string low = to_lower(filename);
    for (const std::string_view ext : {".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tgz", ".tar", ".appimage", ".deb"}) {
        if (low.size() > ext.size() && low.compare(low.size() - ext.size(), ext.size(), ext) == 0) {
            return filename.substr(0, filename.size() - ext.size());
        }
    }
    return filename;
}

std::string strip_root(const std::string& rel, const std::string& root) {
    if (root.empty()) return rel;
    const std::string pref = root + "/";
    if (rel.rfind(pref, 0) == 0) return rel.substr(pref.size());
    return rel;
}

uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint64_t read_le64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= (static_cast<uint64_t>(p[i]) << (i * 8));
    }
    return v;
}

bool is_shell_wrapper(const std::string& exe_token) {
    const std::string base = to_lower(std::filesystem::path(exe_token).filename().string());
    return base == "sh" || base == "bash" || base == "dash" || base == "zsh" ||
           base == "fish" || base == "csh" || base == "ksh" || base == "env";
}

bool has_shell_metachars(const std::string& s) {
    for (char ch : s) {
        if (ch == ';' || ch == '|' || ch == '&' || ch == '`' || ch == '$' || ch == '\n' || ch == '\r') {
            return true;
        }
    }
    return false;
}

std::string first_exec_token(const std::string& raw_exec) {
    const std::string s = trim(raw_exec);
    if (s.empty()) return {};
    if (s.front() == '"' || s.front() == '\'') {
        const char q = s.front();
        const auto end = s.find(q, 1);
        if (end == std::string::npos) return {};
        return s.substr(1, end - 1);
    }
    const auto sp = s.find_first_of(" \t");
    return sp == std::string::npos ? s : s.substr(0, sp);
}

std::string read_small_file(const std::filesystem::path& p, size_t max_bytes = 256u * 1024u) {
    std::ifstream in(p, std::ios::binary);
    if (!in.is_open()) return {};
    std::string out;
    out.resize(max_bytes);
    in.read(out.data(), static_cast<std::streamsize>(max_bytes));
    out.resize(static_cast<size_t>(in.gcount()));
    return out;
}

bool is_icon_ext(const std::string& path) {
    const std::string low = to_lower(std::filesystem::path(path).extension().string());
    return low == ".png" || low == ".svg" || low == ".ico";
}

size_t path_depth(const std::string& rel) {
    return static_cast<size_t>(std::count(rel.begin(), rel.end(), '/'));
}

std::string json_unescape_basic(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            switch (s[i]) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back(' '); break;
                case 'r': break;
                case 't': out.push_back(' '); break;
                default: out.push_back(s[i]); break;
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return trim(out);
}

// Reads a top-level string field from a JSON document (ignoring deeply nested keys).
std::string parse_json_top_string(const std::string& json, const std::string& key) {
    int depth = 0;
    bool in_str = false;
    bool escape = false;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (in_str) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }
        if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
        } else if (c == '"' && depth == 1) {
            size_t j = i + 1;
            std::string cur_key;
            while (j < json.size()) {
                if (json[j] == '\\' && j + 1 < json.size()) {
                    cur_key.push_back(json[j + 1]);
                    j += 2;
                    continue;
                }
                if (json[j] == '"') break;
                cur_key.push_back(json[j]);
                ++j;
            }
            if (j >= json.size()) break;
            if (cur_key == key) {
                size_t k = j + 1;
                while (k < json.size() && std::isspace(static_cast<unsigned char>(json[k]))) ++k;
                if (k < json.size() && json[k] == ':') {
                    ++k;
                    while (k < json.size() && std::isspace(static_cast<unsigned char>(json[k]))) ++k;
                    if (k < json.size() && json[k] == '"') {
                        ++k;
                        size_t val_start = k;
                        while (k < json.size()) {
                            if (json[k] == '\\' && k + 1 < json.size()) {
                                k += 2;
                                continue;
                            }
                            if (json[k] == '"') break;
                            ++k;
                        }
                        if (k < json.size()) {
                            return json_unescape_basic(json.substr(val_start, k - val_start));
                        }
                    }
                }
            }
            i = j;
        } else if (c == '"') {
            in_str = true;
        }
    }
    return {};
}

std::string parse_xml_tag_text(const std::string& xml, const std::string& tag) {
    const std::string open = "<" + tag + ">";
    const std::string close = "</" + tag + ">";
    const auto a = xml.find(open);
    if (a == std::string::npos) return {};
    const auto b = xml.find(close, a + open.size());
    if (b == std::string::npos) return {};
    std::string val = trim(xml.substr(a + open.size(), b - (a + open.size())));
    if (val.find('<') != std::string::npos) return {};
    return val;
}

std::string parse_xml_release_version(const std::string& xml) {
    const auto r = xml.find("<release ");
    if (r == std::string::npos) return {};
    const auto v = xml.find("version=\"", r);
    if (v == std::string::npos || v > xml.find('>', r)) return {};
    const auto end = xml.find('"', v + 9);
    if (end == std::string::npos) return {};
    return trim(xml.substr(v + 9, end - (v + 9)));
}

bool parse_png_dimensions(const std::string& bytes, uint32_t& out_w, uint32_t& out_h) {
    out_w = 0;
    out_h = 0;
    if (bytes.size() < 24) return false;
    const auto* u = reinterpret_cast<const uint8_t*>(bytes.data());
    static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (std::memcmp(u, kSig, 8) != 0) return false;
    if (std::memcmp(u + 12, "IHDR", 4) != 0) return false;
    out_w = (static_cast<uint32_t>(u[16]) << 24) | (static_cast<uint32_t>(u[17]) << 16) |
            (static_cast<uint32_t>(u[18]) << 8) | static_cast<uint32_t>(u[19]);
    out_h = (static_cast<uint32_t>(u[20]) << 24) | (static_cast<uint32_t>(u[21]) << 16) |
            (static_cast<uint32_t>(u[22]) << 8) | static_cast<uint32_t>(u[23]);
    return out_w > 0 && out_h > 0;
}

bool is_chromatic_rgb(int r, int g, int b) {
    const int mx = std::max({r, g, b});
    const int mn = std::min({r, g, b});
    return (mx - mn) >= 24;
}

void analyze_svg_quality(const std::string& bytes, bool& out_has_color, bool& out_is_mono_ui) {
    out_has_color = false;
    out_is_mono_ui = false;
    if (bytes.empty()) {
        out_is_mono_ui = true;
        return;
    }
    std::unordered_set<uint32_t> distinct_colors;
    bool has_gradient = (bytes.find("linearGradient") != std::string::npos ||
                         bytes.find("radialGradient") != std::string::npos);

    const std::string low = to_lower(bytes);
    if (low.find("currentcolor") != std::string::npos && !has_gradient) {
        out_is_mono_ui = true;
    }

    for (size_t i = 0; i + 3 < low.size(); ++i) {
        if (low[i] != '#') continue;
        size_t len = 0;
        while (i + 1 + len < low.size() && len < 6 &&
               std::isxdigit(static_cast<unsigned char>(low[i + 1 + len]))) {
            ++len;
        }
        if (len != 3 && len != 6) continue;
        if (i + 1 + len < low.size() && std::isalnum(static_cast<unsigned char>(low[i + 1 + len]))) {
            continue;
        }
        auto hex_digit = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            return 10 + (c - 'a');
        };
        int r = 0, g = 0, b = 0;
        if (len == 3) {
            r = hex_digit(low[i + 1]) * 17;
            g = hex_digit(low[i + 2]) * 17;
            b = hex_digit(low[i + 3]) * 17;
        } else {
            r = hex_digit(low[i + 1]) * 16 + hex_digit(low[i + 2]);
            g = hex_digit(low[i + 3]) * 16 + hex_digit(low[i + 4]);
            b = hex_digit(low[i + 5]) * 16 + hex_digit(low[i + 6]);
        }
        const uint32_t rgb = (static_cast<uint32_t>(r) << 16) |
                             (static_cast<uint32_t>(g) << 8) |
                             static_cast<uint32_t>(b);
        distinct_colors.insert(rgb);
        if (is_chromatic_rgb(r, g, b)) {
            out_has_color = true;
        }
    }

    if (has_gradient && out_has_color) {
        out_is_mono_ui = false;
    } else if (!out_has_color && distinct_colors.size() <= 2) {
        out_is_mono_ui = true;
    } else if (out_has_color) {
        out_is_mono_ui = false;
    }
}

bool is_generic_folder_name(const std::string& raw) {
    const std::string low = to_lower(raw);
    return low == "app" || low == "apps" || low == "bin" || low == "dist" ||
           low == "build" || low == "release" || low == "linux" || low == "x64" ||
           low == "usr" || low == "opt" || low == "package" || low == "squashfs-root";
}

bool is_helper_binary_name(const std::string& base_lower) {
    return base_lower == "chrome-sandbox" || base_lower == "chrome_crashpad_handler" ||
           base_lower == "crashpad_handler" || base_lower == "xdg-open" ||
           base_lower == "xdg-mime" || base_lower == "uninstall" ||
           base_lower.find("helper") != std::string::npos ||
           base_lower.find("crashpad") != std::string::npos ||
           base_lower.find("sandbox") != std::string::npos ||
           base_lower.find("tunnel") != std::string::npos ||
           base_lower.find("nacl_") != std::string::npos;
}

int pre_score_icon_path(const std::string& rel_path,
                        uint64_t size_bytes,
                        const std::vector<std::string>& preferred_stems) {
    const std::string low = to_lower(rel_path);
    const std::filesystem::path p(low);
    const std::string stem = p.stem().string();
    const std::string ext = p.extension().string();
    const size_t depth = path_depth(rel_path);

    int score = 0;

    // Preferred icon names from metadata (.desktop Icon=, product.json, package.json, app name)
    for (size_t i = 0; i < preferred_stems.size(); ++i) {
        const std::string& ps = preferred_stems[i];
        if (ps.empty()) continue;
        if (stem == ps) {
            score += (i == 0) ? 75 : 50;
            break;
        }
        if (stem.rfind(ps, 0) == 0 || ps.rfind(stem, 0) == 0) {
            score += 25;
            break;
        }
    }

    // Standard Linux app icon locations
    if (low == ".diricon") score += 90;
    if (low.find("icons/hicolor/") != std::string::npos && low.find("/apps/") != std::string::npos) score += 70;
    if (low.find("resources/linux/") != std::string::npos) score += 65;
    if (low.find("share/pixmaps/") != std::string::npos) score += 55;
    if (low.find("share/icons/") != std::string::npos) score += 35;
    if (depth == 0) score += 45;
    else if (depth == 1) score += 20;
    else if (depth >= 5) score -= 12;

    if (low.find("512x512") != std::string::npos || low.find("256x256") != std::string::npos) score += 28;
    else if (low.find("128x128") != std::string::npos) score += 20;
    else if (low.find("16x16") != std::string::npos || low.find("22x22") != std::string::npos ||
             low.find("24x24") != std::string::npos) score -= 35;

    // Penalize UI chrome, media, themes, extensions, and symbolic assets
    static constexpr std::string_view kBadTokens[] = {
        "/out/media/", "/media/", "/node_modules/", "/themes/", "/cursors/",
        "/extensions/", "/symbolic/", "/status/", "/actions/", "/emblems/",
        "/mimetypes/", "/devices/", "/notifications/", "/toolbar/", "/sidebar/",
        "letterpress", "placeholder", "spinner", "loading", "watermark",
        "banner", "splash", "screenshot", "preview", "thumbnail",
        "-symbolic.", "-light.", "-dark.", "_light.", "_dark.",
        "cursor", "arrow", "chevron", "check", "close"
    };
    for (const auto tok : kBadTokens) {
        if (low.find(tok) != std::string::npos) {
            score -= 55;
        }
    }

    if (ext == ".png") score += 10;
    else if (ext == ".svg") score += 5;
    else if (ext == ".ico") score -= 10;

    if (size_bytes > 0 && size_bytes < 512) score -= 40;
    else if (size_bytes >= 4096 && size_bytes <= 512 * 1024) score += 12;

    return score;
}

int score_icon_bytes(const std::string& rel_path,
                     uint64_t size_bytes,
                     const std::string& raw_bytes,
                     const std::vector<std::string>& preferred_stems) {
    int score = pre_score_icon_path(rel_path, size_bytes, preferred_stems);
    const std::string ext = to_lower(std::filesystem::path(rel_path).extension().string());

    if (ext == ".png") {
        uint32_t w = 0, h = 0;
        if (parse_png_dimensions(raw_bytes, w, h)) {
            const uint32_t mx = std::max(w, h);
            const uint32_t mn = std::min(w, h);
            const double ratio = mn > 0 ? static_cast<double>(mx) / static_cast<double>(mn) : 99.0;
            if (ratio > 1.35) {
                score -= 70; // banner/landscape image, not an app icon
            } else {
                if (mx >= 256 && mx <= 1024) score += 45;
                else if (mx >= 128) score += 35;
                else if (mx >= 64) score += 15;
                else if (mx < 48) score -= 50;
                else if (mx > 1600) score -= 30;
            }
        }
    } else if (ext == ".svg") {
        bool has_color = false;
        bool is_mono_ui = false;
        analyze_svg_quality(raw_bytes, has_color, is_mono_ui);
        if (has_color && !is_mono_ui) {
            score += 35;
        } else if (is_mono_ui) {
            score -= 60;
        }
        if (raw_bytes.size() < 250) score -= 30;
    }

    return score;
}

std::string sanitize_single_line(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        const auto ch = static_cast<unsigned char>(c);
        if (ch < 0x20u || ch == 0x7Fu) continue;
        out.push_back(static_cast<char>(ch));
    }
    return trim(out);
}

bool is_url_handler_desktop(const std::string& file_name_low,
                            const std::string& mime_types,
                            const std::string& categories) {
    if (file_name_low.find("urlhandler") != std::string::npos ||
        file_name_low.find("url-handler") != std::string::npos ||
        file_name_low.find("uri-handler") != std::string::npos) {
        return true;
    }
    if (!mime_types.empty() && categories.empty()) {
        std::istringstream ms(mime_types);
        std::string tok;
        bool saw_any = false;
        bool only_scheme = true;
        while (std::getline(ms, tok, ';')) {
            const std::string m = to_lower(trim(tok));
            if (m.empty()) continue;
            saw_any = true;
            if (m.rfind("x-scheme-handler/", 0) != 0) {
                only_scheme = false;
                break;
            }
        }
        if (saw_any && only_scheme) return true;
    }
    return false;
}

bool read_deb_metadata_stream(const std::filesystem::path& deb_path,
                              const std::string& pkg_name,
                              std::atomic<bool>* cancel,
                              bool& out_cancelled,
                              std::string& out_error,
                              std::string& out_name,
                              std::string& out_comment,
                              std::string& out_desktop_id,
                              std::string& out_icon_rel,
                              std::filesystem::path& out_preview_icon,
                              const std::filesystem::path& preview_temp_dir) {
    out_cancelled = false;
    out_error.clear();
    out_name.clear();
    out_comment.clear();
    out_desktop_id.clear();
    out_icon_rel.clear();
    out_preview_icon.clear();

    if (!std::filesystem::exists("/usr/bin/dpkg-deb")) {
        return false;
    }

    int pfd[2]{-1, -1};
    if (::pipe2(pfd, O_CLOEXEC) != 0) {
        out_error = "Failed to create pipe for .deb inspection.";
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pfd[0]);
        ::close(pfd[1]);
        out_error = "Failed to start dpkg-deb for inspection.";
        return false;
    }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (devnull >= 0) {
            ::dup2(devnull, STDERR_FILENO);
            if (devnull != STDERR_FILENO) ::close(devnull);
        }
        ::dup2(pfd[1], STDOUT_FILENO);
        ::close(pfd[0]);
        ::close(pfd[1]);
        ::setenv("LC_ALL", "C", 1);
        const std::string path_s = deb_path.string();
        char* const argv[] = {
            const_cast<char*>("/usr/bin/dpkg-deb"),
            const_cast<char*>("--fsys-tarfile"),
            const_cast<char*>(path_s.c_str()),
            nullptr
        };
        ::execv(argv[0], argv);
        _exit(127);
    }
    ::close(pfd[1]);

    struct DesktopBlob {
        std::string rel;
        std::string bytes;
    };
    struct CapturedIcon {
        std::string rel;
        uint64_t size_bytes{0};
        int pre_score{0};
        std::string bytes;
    };

    std::vector<DesktopBlob> desktops;
    std::vector<CapturedIcon> icons;
    constexpr size_t kMaxDesktopBytes = 128u * 1024u;
    constexpr size_t kMaxIconBytes = 1536u * 1024u;
    constexpr size_t kMaxIconCache = 32;

    auto is_deb_desktop = [](const std::string& p) -> bool {
        const std::string low = to_lower(p);
        return low.rfind("usr/share/applications/", 0) == 0 && low.ends_with(".desktop");
    };

    auto capture_filter = [&](const ArchiveEntryInfo& e) -> size_t {
        const std::string low = to_lower(e.path);
        if (low.find("node_modules/") != std::string::npos) return 0;
        if (is_deb_desktop(e.path) && desktops.size() < 24 && e.size_bytes <= kMaxDesktopBytes) {
            return kMaxDesktopBytes;
        }
        if (is_icon_ext(e.path) && e.size_bytes > 0 && e.size_bytes <= kMaxIconBytes) {
            const int ps = pre_score_icon_path(e.path, e.size_bytes, {});
            if (icons.size() < kMaxIconCache) return kMaxIconBytes;
            int min_s = icons.front().pre_score;
            for (const auto& ci : icons) min_s = std::min(min_s, ci.pre_score);
            if (ps >= min_s) return kMaxIconBytes;
        }
        return 0;
    };

    auto capture_cb = [&](const ArchiveEntryInfo& e, std::string&& bytes) {
        if (is_deb_desktop(e.path) && desktops.size() < 24) {
            desktops.push_back({e.path, std::move(bytes)});
            return;
        }
        const int ps = pre_score_icon_path(e.path, e.size_bytes, {});
        CapturedIcon ci{e.path, e.size_bytes, ps, std::move(bytes)};
        if (icons.size() < kMaxIconCache) {
            icons.push_back(std::move(ci));
            return;
        }
        size_t worst = 0;
        for (size_t i = 1; i < icons.size(); ++i) {
            if (icons[i].pre_score < icons[worst].pre_score ||
                (icons[i].pre_score == icons[worst].pre_score && icons[i].size_bytes < icons[worst].size_bytes)) {
                worst = i;
            }
        }
        if (ci.pre_score > icons[worst].pre_score ||
            (ci.pre_score == icons[worst].pre_score && ci.size_bytes > icons[worst].size_bytes)) {
            icons[worst] = std::move(ci);
        }
    };

    ArchiveSafetyLimits limits;
    limits.max_entries = 250000;
    const bool stream_ok = SafeArchiveExtractor::read_tar_stream_fd(
        pfd[0], cancel, out_cancelled, out_error, limits, capture_filter, capture_cb);
    ::close(pfd[0]);

    if (out_cancelled) {
        ::kill(pid, SIGTERM);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (out_cancelled) {
        return false;
    }
    if (!stream_ok || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (out_error.empty()) {
            out_error = "This .deb package appears corrupted or unreadable.";
        }
        return false;
    }

    // Pick best main-app .desktop entry (skip NoDisplay, Hidden, URL handlers).
    int best_desk_score = -1000;
    std::string best_icon_hint;
    for (const auto& db : desktops) {
        const std::string fname = std::filesystem::path(db.rel).filename().string();
        std::string name, comment, icon_name, exec_str;
        int score = 0;
        if (AppPackageInspector::is_main_app_desktop(
                db.bytes, fname, name, comment, icon_name, exec_str, score, pkg_name)) {
            if (score > best_desk_score) {
                best_desk_score = score;
                out_name = name;
                out_comment = comment;
                out_desktop_id = fname;
                best_icon_hint = icon_name;
            }
        }
    }

    if (out_name.empty()) {
        // No main app .desktop file (e.g., CLI tool or library) -> keep package name & DEB badge.
        return true;
    }

    std::vector<std::string> pref_icons;
    if (!best_icon_hint.empty()) {
        pref_icons.push_back(to_lower(std::filesystem::path(trim(best_icon_hint)).stem().string()));
    }
    if (!pkg_name.empty()) {
        pref_icons.push_back(to_lower(pkg_name));
    }

    int best_icon_score = -1000;
    const CapturedIcon* best_icon = nullptr;
    for (const auto& ci : icons) {
        const int s = score_icon_bytes(ci.rel, ci.size_bytes, ci.bytes, pref_icons);
        if (!best_icon || s > best_icon_score || (s == best_icon_score && ci.size_bytes > best_icon->size_bytes)) {
            best_icon_score = s;
            best_icon = &ci;
        }
    }

    if (best_icon && best_icon_score >= 0) {
        out_icon_rel = best_icon->rel;
        if (!preview_temp_dir.empty() && !best_icon->bytes.empty()) {
            std::error_code ec;
            const std::filesystem::path idir = preview_temp_dir / "icons";
            std::filesystem::create_directories(idir, ec);
            if (!ec) {
                ::chmod(idir.c_str(), 0700);
                std::string ext = to_lower(std::filesystem::path(best_icon->rel).extension().string());
                if (ext == ".png" || ext == ".svg" || ext == ".ico") {
                    const std::filesystem::path out_p = idir / ("deb_preview" + ext);
                    std::ofstream ofs(out_p, std::ios::binary | std::ios::trunc);
                    if (ofs.is_open()) {
                        ofs.write(best_icon->bytes.data(), static_cast<std::streamsize>(best_icon->bytes.size()));
                        ofs.close();
                        ::chmod(out_p.c_str(), 0600);
                        out_preview_icon = out_p;
                    }
                }
            }
        }
    }
    return true;
}

std::string format_source_label(const std::filesystem::path& p) {
    const std::string ext = to_lower(p.filename().string());
    if (ext.ends_with(".appimage")) return "Local AppImage package";
    if (ext.ends_with(".deb")) return "Local Debian package (.deb)";
    if (ext.ends_with(".tar.gz") || ext.ends_with(".tgz")) return "Local compressed archive (.tar.gz)";
    if (ext.ends_with(".tar.xz")) return "Local compressed archive (.tar.xz)";
    if (ext.ends_with(".tar.bz2")) return "Local compressed archive (.tar.bz2)";
    if (ext.ends_with(".tar.zst")) return "Local compressed archive (.tar.zst)";
    return "Local file";
}

} // namespace

std::string AppPackageInspector::sanitize_app_id(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    bool last_dash = false;
    for (char c : raw) {
        const auto ch = static_cast<unsigned char>(c);
        if (std::isalnum(ch)) {
            out.push_back(static_cast<char>(std::tolower(ch)));
            last_dash = false;
        } else if (!out.empty() && !last_dash && (ch == '-' || ch == '_' || ch == ' ' || ch == '.')) {
            out.push_back('-');
            last_dash = true;
        }
        if (out.size() >= 48) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.empty()) out = "user-app";
    return out;
}

bool AppPackageInspector::is_elf_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    std::array<unsigned char, 4> hdr{};
    f.read(reinterpret_cast<char*>(hdr.data()), 4);
    return f.gcount() == 4 && hdr[0] == 0x7Fu && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F';
}

bool AppPackageInspector::find_appimage_squashfs_offset(const std::filesystem::path& path, uint64_t& out_offset) {
    out_offset = 0;
    std::error_code ec;
    const uint64_t file_size = std::filesystem::file_size(path, ec);
    if (ec || file_size < 68u) return false;

    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    std::array<uint8_t, 64> ehdr{};
    f.read(reinterpret_cast<char*>(ehdr.data()), 64);
    if (f.gcount() != 64) return false;
    if (ehdr[0] != 0x7Fu || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F') return false;
    if (ehdr[4] != 2 || ehdr[5] != 1) return false; // ELF64 little-endian

    const uint64_t e_shoff = read_le64(ehdr.data() + 40);
    const uint16_t e_shentsize = read_le16(ehdr.data() + 58);
    const uint16_t e_shnum = read_le16(ehdr.data() + 60);
    if (e_shentsize == 0 || e_shnum == 0 || e_shoff == 0) return false;

    const uint64_t offset = e_shoff + static_cast<uint64_t>(e_shentsize) * static_cast<uint64_t>(e_shnum);
    if (offset + 4u > file_size) return false;

    f.seekg(static_cast<std::streamoff>(offset));
    std::array<char, 4> magic{};
    f.read(magic.data(), 4);
    if (f.gcount() == 4 && magic[0] == 'h' && magic[1] == 's' && magic[2] == 'q' && magic[3] == 's') {
        out_offset = offset;
        return true;
    }
    return false;
}

PackageKind AppPackageInspector::detect_kind(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
        return PackageKind::NotAnApp;
    }
    const std::string low = to_lower(path.filename().string());
    if (low.ends_with(".deb")) {
        return PackageKind::DebPackage;
    }
    if (low.ends_with(".appimage")) {
        return PackageKind::AppImage;
    }
    if (low.ends_with(".tar.gz") || low.ends_with(".tgz") ||
        low.ends_with(".tar.xz") || low.ends_with(".tar.bz2") ||
        low.ends_with(".tar.zst") || low.ends_with(".tar")) {
        return PackageKind::TarArchive;
    }

    // Check magic bytes for renamed AppImage Type 2.
    std::ifstream f(path, std::ios::binary);
    if (f.is_open()) {
        std::array<uint8_t, 12> hdr{};
        f.read(reinterpret_cast<char*>(hdr.data()), 12);
        if (f.gcount() >= 11 &&
            hdr[0] == 0x7Fu && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F' &&
            hdr[8] == 'A' && hdr[9] == 'I' && hdr[10] == 0x02u) {
            return PackageKind::AppImage;
        }
    }
    return PackageKind::NotAnApp;
}

BundledDesktopInfo AppPackageInspector::parse_and_validate_desktop_bytes(
    const std::string& content,
    const std::string& file_name,
    const std::vector<std::string>& allowed_rel_files,
    const std::string& common_root_to_strip) {
    BundledDesktopInfo info;
    info.file_name = file_name;

    std::istringstream ss(content);
    std::string line;
    bool in_desktop_entry = false;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            in_desktop_entry = (t == "[Desktop Entry]");
            continue;
        }
        if (!in_desktop_entry) continue;
        const auto eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(t.substr(0, eq));
        const std::string val = trim(t.substr(eq + 1));
        if (key == "Name" && info.name.empty()) info.name = val;
        else if (key == "Comment" && info.comment.empty()) info.comment = val;
        else if (key == "Icon" && info.icon.empty()) info.icon = val;
        else if (key == "Categories" && info.categories.empty()) info.categories = val;
        else if (key == "Exec" && info.raw_exec.empty()) info.raw_exec = val;
        else if (key == "Terminal") info.terminal = (to_lower(val) == "true" || val == "1");
    }

    if (info.raw_exec.empty() || has_shell_metachars(info.raw_exec)) {
        return info;
    }
    const std::string tok = first_exec_token(info.raw_exec);
    if (tok.empty() || is_shell_wrapper(tok)) {
        return info;
    }
    // Reject absolute paths escaping the app folder and any traversal components.
    if (tok.front() == '/' || tok.find('\\') != std::string::npos) {
        return info;
    }

    std::string clean_tok;
    if (!SafeArchiveExtractor::normalize_relative_path(tok, clean_tok) || clean_tok.empty()) {
        return info;
    }

    // Match directly or after stripping common_root, or by unique basename only if unambiguous.
    for (const auto& f : allowed_rel_files) {
        const std::string stripped = strip_root(f, common_root_to_strip);
        if (stripped == clean_tok || f == clean_tok) {
            info.resolved_rel_exec = stripped;
            info.valid = true;
            return info;
        }
    }

    // Many AppImage .desktop files use bare basename (e.g. "Exec=AppRun" or "Exec=myapp").
    if (clean_tok.find('/') == std::string::npos) {
        for (const auto& f : allowed_rel_files) {
            const std::string stripped = strip_root(f, common_root_to_strip);
            if (std::filesystem::path(stripped).filename().string() == clean_tok) {
                info.resolved_rel_exec = stripped;
                info.valid = true;
                return info;
            }
        }
    }
    return info;
}

bool AppPackageInspector::validate_exec_inside_dir(const std::filesystem::path& app_dir,
                                                   const std::filesystem::path& candidate_exec,
                                                   std::string& out_error) {
    out_error.clear();
    std::error_code ec;
    const auto canon_root = std::filesystem::weakly_canonical(app_dir, ec);
    if (ec || canon_root.empty()) {
        out_error = "Invalid application directory.";
        return false;
    }
    const auto canon_exec = std::filesystem::weakly_canonical(candidate_exec, ec);
    if (ec || canon_exec.empty()) {
        out_error = "Selected executable path is invalid.";
        return false;
    }
    const std::string root_s = canon_root.string();
    const std::string exec_s = canon_exec.string();
    if (exec_s.size() <= root_s.size() || exec_s.rfind(root_s + "/", 0) != 0) {
        out_error = "Executable must reside inside the application folder.";
        return false;
    }
    struct stat st {};
    if (::stat(canon_exec.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        out_error = "Selected executable is not a regular file.";
        return false;
    }
    return true;
}

bool AppPackageInspector::extract_appimage_metadata(const std::filesystem::path& appimage_path,
                                                    uint64_t squashfs_offset,
                                                    const std::filesystem::path& dst_dir,
                                                    std::string& out_icon_path,
                                                    std::string& out_desktop_content,
                                                    std::string& out_desktop_name,
                                                    std::atomic<bool>* cancel) {
    out_icon_path.clear();
    out_desktop_content.clear();
    out_desktop_name.clear();
    if (squashfs_offset == 0 || !std::filesystem::exists("/usr/bin/unsquashfs")) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(dst_dir, ec);
    if (ec) return false;
    ::chmod(dst_dir.c_str(), 0700);

    // List top-level SquashFS entries strictly read-only without executing the AppImage.
    const auto ls = run_argv({
        "/usr/bin/unsquashfs", "-o", std::to_string(squashfs_offset),
        "-ls", appimage_path.string()
    }, cancel, 2u * 1024u * 1024u);
    if (!ls.started || ls.exit_code != 0) {
        return false;
    }

    std::string desktop_entry;
    std::string icon_entry;
    std::istringstream iss(ls.stdout_data);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = trim(line);
        if (t.rfind("squashfs-root/", 0) != 0) continue;
        const std::string rel = t.substr(std::string("squashfs-root/").size());
        std::string clean;
        if (rel.empty() || !SafeArchiveExtractor::normalize_relative_path(rel, clean)) continue;
        if (clean.find('/') == std::string::npos) {
            if (desktop_entry.empty() && to_lower(clean).ends_with(".desktop")) {
                desktop_entry = clean;
            }
            if (clean == ".DirIcon") {
                icon_entry = clean;
            } else if (icon_entry.empty() && is_icon_ext(clean)) {
                icon_entry = clean;
            }
        }
    }

    if (desktop_entry.empty() && icon_entry.empty()) {
        return false;
    }

    const std::filesystem::path extract_out = dst_dir / "sqfs";
    std::vector<std::string> argv = {
        "/usr/bin/unsquashfs", "-f", "-o", std::to_string(squashfs_offset),
        "-d", extract_out.string(), appimage_path.string()
    };
    if (!desktop_entry.empty()) argv.push_back(desktop_entry);
    if (!icon_entry.empty()) argv.push_back(icon_entry);

    const auto ex = run_argv(argv, cancel, 512u * 1024u);
    if (!ex.started || ex.exit_code != 0) {
        std::filesystem::remove_all(extract_out, ec);
        return false;
    }

    if (!desktop_entry.empty()) {
        const auto dp = extract_out / desktop_entry;
        struct stat st {};
        if (::lstat(dp.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            out_desktop_content = read_small_file(dp);
            out_desktop_name = desktop_entry;
        }
    }

    if (!icon_entry.empty()) {
        const auto ip = extract_out / icon_entry;
        struct stat st {};
        if (::lstat(ip.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            out_icon_path = ip.string();
        } else if (::lstat(ip.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
            // .DirIcon is often a symlink to e.g. usr/share/icons/.../app.png — resolve safely & extract target only.
            std::vector<char> lbuf(1024, '\0');
            const ssize_t ln = ::readlink(ip.c_str(), lbuf.data(), lbuf.size() - 1);
            if (ln > 0) {
                std::string target(lbuf.data(), static_cast<size_t>(ln));
                std::string clean_target;
                if (SafeArchiveExtractor::normalize_relative_path(target, clean_target) && is_icon_ext(clean_target)) {
                    const auto ex2 = run_argv({
                        "/usr/bin/unsquashfs", "-f", "-o", std::to_string(squashfs_offset),
                        "-d", extract_out.string(), appimage_path.string(), clean_target
                    }, cancel, 256u * 1024u);
                    if (ex2.started && ex2.exit_code == 0) {
                        const auto real_ip = extract_out / clean_target;
                        struct stat rst {};
                        if (::lstat(real_ip.c_str(), &rst) == 0 && S_ISREG(rst.st_mode)) {
                            out_icon_path = real_ip.string();
                        }
                    }
                }
            }
        }
    }

    return !out_icon_path.empty() || !out_desktop_content.empty();
}

std::vector<std::string> AppPackageInspector::find_executables_in_dir(const std::filesystem::path& app_dir) {
    std::vector<std::string> execs;
    std::error_code ec;
    if (!std::filesystem::exists(app_dir, ec) || !std::filesystem::is_directory(app_dir, ec)) {
        return execs;
    }
    const auto canon_root = std::filesystem::weakly_canonical(app_dir, ec);
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             app_dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        struct stat st {};
        if (::lstat(entry.path().c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        const bool has_x = (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0;
        const std::string ext = to_lower(entry.path().extension().string());
        if (ext == ".so" || ext == ".a" || ext == ".png" || ext == ".svg" ||
            ext == ".json" || ext == ".txt" || ext == ".md" || ext == ".desktop") {
            continue;
        }
        if (has_x || is_elf_file(entry.path())) {
            const auto rel = std::filesystem::relative(entry.path(), canon_root, ec);
            if (!ec && !rel.empty()) {
                execs.push_back(rel.string());
            }
        }
        if (execs.size() >= 64) break;
    }
    std::sort(execs.begin(), execs.end(), [](const std::string& a, const std::string& b) {
        const bool a_bin = a.find("bin/") != std::string::npos || a.find('/') == std::string::npos;
        const bool b_bin = b.find("bin/") != std::string::npos || b.find('/') == std::string::npos;
        if (a_bin != b_bin) return a_bin;
        return a.size() < b.size();
    });
    return execs;
}

std::vector<std::string> AppPackageInspector::find_icons_in_dir(const std::filesystem::path& app_dir) {
    std::vector<std::string> icons;
    std::error_code ec;
    if (!std::filesystem::exists(app_dir, ec) || !std::filesystem::is_directory(app_dir, ec)) {
        return icons;
    }
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             app_dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        if (is_icon_ext(entry.path().string())) {
            const auto rel = std::filesystem::relative(entry.path(), app_dir, ec);
            if (!ec && !rel.empty()) {
                icons.push_back(rel.string());
            }
        }
        if (icons.size() >= 32) break;
    }
    return icons;
}

bool AppPackageInspector::is_main_app_desktop(const std::string& content,
                                              const std::string& file_name,
                                              std::string& out_name,
                                              std::string& out_comment,
                                              std::string& out_icon,
                                              std::string& out_exec,
                                              int& out_score,
                                              const std::string& pkg_hint) {
    out_name.clear();
    out_comment.clear();
    out_icon.clear();
    out_exec.clear();
    out_score = 0;

    std::string type, categories, mime_types, wm_class;
    bool hidden = false;
    bool no_display = false;
    bool in_main = false;

    std::istringstream ss(content);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            in_main = (t == "[Desktop Entry]");
            continue;
        }
        if (!in_main) continue;
        const auto eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(t.substr(0, eq));
        const std::string val = trim(t.substr(eq + 1));
        if (key == "Type") type = val;
        else if (key == "Name" && out_name.empty()) out_name = sanitize_single_line(val);
        else if (key == "Comment" && out_comment.empty()) out_comment = sanitize_single_line(val);
        else if (key == "Icon" && out_icon.empty()) out_icon = sanitize_single_line(val);
        else if (key == "Exec" && out_exec.empty()) out_exec = sanitize_single_line(val);
        else if (key == "Categories" && categories.empty()) categories = val;
        else if (key == "MimeType" && mime_types.empty()) mime_types = val;
        else if (key == "StartupWMClass" && wm_class.empty()) wm_class = val;
        else if (key == "Hidden") hidden = (to_lower(val) == "true" || val == "1");
        else if (key == "NoDisplay") no_display = (to_lower(val) == "true" || val == "1");
    }

    if (hidden || no_display || out_name.empty()) return false;
    if (!type.empty() && type != "Application") return false;
    const std::string fname_low = to_lower(file_name);
    if (is_url_handler_desktop(fname_low, mime_types, categories)) return false;

    const std::string pkg_low = to_lower(pkg_hint);
    if (!out_icon.empty()) out_score += 30;
    if (!categories.empty()) out_score += 20;
    if (!wm_class.empty()) out_score += 10;
    if (!pkg_low.empty()) {
        if (std::filesystem::path(fname_low).stem().string() == pkg_low) out_score += 45;
        else if (fname_low.find(pkg_low) != std::string::npos) out_score += 20;
        if (to_lower(out_exec).find(pkg_low) != std::string::npos) out_score += 25;
        if (to_lower(out_icon) == pkg_low) out_score += 15;
    }
    return true;
}

PackageInfo AppPackageInspector::inspect(const std::filesystem::path& path,
                                         const std::filesystem::path& preview_temp_dir,
                                         std::atomic<bool>* cancel) {
    PackageInfo info;
    info.source_path = path;
    info.source_label = format_source_label(path);
    info.display_name = strip_archive_suffix(path.filename().string());
    info.suggested_app_id = sanitize_app_id(info.display_name);

    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
        info.kind = PackageKind::NotAnApp;
        info.error = "File does not exist or is not a regular file.";
        return info;
    }
    info.archive_size_bytes = std::filesystem::file_size(path, ec);
    info.kind = detect_kind(path);

    if (info.archive_size_bytes == 0) {
        info.ok = false;
        info.error = (info.kind == PackageKind::DebPackage)
            ? "This .deb file is empty (0 bytes). The download may be incomplete."
            : "This file is empty (0 bytes). The download may be incomplete.";
        return info;
    }

    if (info.kind == PackageKind::NotAnApp) {
        info.ok = false;
        info.error = "This file does not appear to be an installable app (.tar.gz, .AppImage, or .deb).";
        return info;
    }

    if (info.kind == PackageKind::DebPackage) {
        // Verify Debian archive magic ("!<arch>\n") before invoking dpkg-deb so
        // truncated/incomplete downloads get a clear message instead of a generic error.
        {
            std::ifstream mf(path, std::ios::binary);
            char magic[8]{};
            mf.read(magic, sizeof(magic));
            if (mf.gcount() < 8 || std::string_view(magic, 8) != "!<arch>\n") {
                info.ok = false;
                info.error = "This .deb file is empty or incomplete. Please check that the download finished completely.";
                return info;
            }
        }
        const auto res = run_argv({
            "/usr/bin/dpkg-deb", "-f", path.string(),
            "Package", "Version", "Architecture", "Description", "Maintainer", "Installed-Size"
        }, cancel, 256u * 1024u);
        if (!res.started || res.cancelled || res.exit_code != 0) {
            info.ok = false;
            info.cancelled = res.cancelled;
            info.error = res.cancelled
                ? "Reading cancelled."
                : "This .deb file is empty or incomplete. Please check that the download finished completely.";
            return info;
        }
        std::istringstream iss(res.stdout_data);
        std::string line;
        while (std::getline(iss, line)) {
            const auto colon = line.find(':');
            if (colon == std::string::npos) continue;
            const std::string k = trim(line.substr(0, colon));
            const std::string v = trim(line.substr(colon + 1));
            if (k == "Package") info.deb_package = v;
            else if (k == "Version") info.version = v;
            else if (k == "Architecture") info.deb_arch = v;
            else if (k == "Description") info.description = v;
            else if (k == "Maintainer") info.deb_maintainer = v;
            else if (k == "Installed-Size") {
                try {
                    info.extracted_size_bytes = static_cast<uint64_t>(std::stoull(v)) * 1024ull;
                } catch (...) {}
            }
        }
        if (info.deb_package.empty()) {
            info.ok = false;
            info.error = "Invalid .deb package: missing Package field.";
            return info;
        }
        info.display_name = info.deb_package;
        info.suggested_app_id = sanitize_app_id(info.deb_package);

        // Read-only streaming inspection of .deb payload for main .desktop name & icon (zero scripts).
        bool deb_cancelled = false;
        std::string deb_err, desk_name, desk_comment, desk_id, icon_rel;
        std::filesystem::path preview_icon;
        if (!read_deb_metadata_stream(path, info.deb_package, cancel, deb_cancelled, deb_err,
                                      desk_name, desk_comment, desk_id, icon_rel, preview_icon,
                                      preview_temp_dir)) {
            info.ok = false;
            info.cancelled = deb_cancelled;
            info.error = deb_err.empty() ? "Failed to read .deb package contents." : deb_err;
            return info;
        }
        if (!desk_name.empty()) {
            info.display_name = desk_name;
            if (!desk_comment.empty()) info.description = desk_comment;
            info.deb_desktop_id = desk_id;
            info.metadata_source = ".desktop";
            info.metadata_confident = !preview_icon.empty();
            if (!icon_rel.empty()) info.icon_rel_path = icon_rel;
            if (!preview_icon.empty()) {
                info.extracted_icon_preview_path = preview_icon;
                info.candidate_icon_previews.push_back(preview_icon.string());
            }
        } else {
            info.metadata_source = "deb";
            info.metadata_confident = true;
        }

        const auto gate = check_host_packagekit_cve_gate();
        info.deb_allowed = gate.allowed;
        if (!gate.allowed) {
            info.warning = gate.reason;
        } else {
            info.warning = "Installing a .deb package requires administrator permission (polkit) and runs package maintainer scripts as root.";
        }
        info.ok = true;
        return info;
    }

    if (info.kind == PackageKind::AppImage) {
        info.extracted_size_bytes = info.archive_size_bytes;
        info.warning = "This AppImage is from an unverified local file. It will be copied to your personal Applications folder without running it during install.";
        if (!is_elf_file(path)) {
            info.ok = false;
            info.kind = PackageKind::NotAnApp;
            info.error = "This .AppImage file is not a valid Linux executable.";
            return info;
        }
        info.selected_rel_exec = path.filename().string();
        if (find_appimage_squashfs_offset(path, info.appimage_squashfs_offset) && !preview_temp_dir.empty()) {
            std::string icon_path, desk_content, desk_name;
            if (extract_appimage_metadata(path, info.appimage_squashfs_offset, preview_temp_dir,
                                          icon_path, desk_content, desk_name, cancel)) {
                if (!icon_path.empty()) {
                    info.extracted_icon_preview_path = icon_path;
                }
                if (!desk_content.empty()) {
                    auto dinfo = parse_and_validate_desktop_bytes(
                        desk_content, desk_name, {info.selected_rel_exec}, "");
                    if (!dinfo.name.empty()) {
                        info.display_name = dinfo.name;
                        info.suggested_app_id = sanitize_app_id(dinfo.name);
                    }
                    if (!dinfo.comment.empty()) {
                        info.description = dinfo.comment;
                    }
                    info.bundled_desktop = std::move(dinfo);
                }
            }
        }
        info.ok = true;
        return info;
    }

    // TarArchive inspection: SINGLE streaming pass (read-only via libarchive, no 512-icon cap!)
    std::unordered_map<std::string, std::string> captured_meta;
    struct CapturedIcon {
        std::string raw_path;
        uint64_t size_bytes{0};
        int pre_score{0};
        std::string bytes;
    };
    std::vector<CapturedIcon> captured_icons;
    constexpr size_t kMaxIconCache = 32;
    constexpr size_t kMaxIconBytes = 1536u * 1024u;
    constexpr size_t kMaxMetaBytes = 512u * 1024u;

    auto is_meta_candidate = [](const std::string& raw_path) -> bool {
        const std::string low = to_lower(raw_path);
        if (low.find("node_modules/") != std::string::npos) return false;
        const std::string base = to_lower(std::filesystem::path(raw_path).filename().string());
        if (base.ends_with(".desktop") || base.ends_with(".metainfo.xml") ||
            base.ends_with(".appdata.xml") || base == "product.json") {
            return true;
        }
        if (base == "package.json" && path_depth(raw_path) <= 4) {
            return true;
        }
        return false;
    };

    auto capture_filter = [&](const ArchiveEntryInfo& e) -> size_t {
        const std::string low = to_lower(e.path);
        if (low.find("node_modules/") != std::string::npos) return 0;
        if (is_meta_candidate(e.path) && e.size_bytes <= kMaxMetaBytes && captured_meta.size() < 48) {
            return kMaxMetaBytes;
        }
        if (is_icon_ext(e.path) && e.size_bytes <= kMaxIconBytes && e.size_bytes > 0) {
            const int ps = pre_score_icon_path(e.path, e.size_bytes, {});
            if (captured_icons.size() < kMaxIconCache) {
                return kMaxIconBytes;
            }
            // Only read bytes if this icon can beat the weakest cached icon.
            int min_score = captured_icons.front().pre_score;
            for (const auto& ci : captured_icons) {
                if (ci.pre_score < min_score) min_score = ci.pre_score;
            }
            if (ps >= min_score) {
                return kMaxIconBytes;
            }
        }
        return 0;
    };

    auto capture_cb = [&](const ArchiveEntryInfo& e, std::string&& bytes) {
        if (is_meta_candidate(e.path) && captured_meta.size() < 48) {
            captured_meta.emplace(e.path, std::move(bytes));
            return;
        }
        const int ps = pre_score_icon_path(e.path, e.size_bytes, {});
        CapturedIcon ci{e.path, e.size_bytes, ps, std::move(bytes)};
        if (captured_icons.size() < kMaxIconCache) {
            captured_icons.push_back(std::move(ci));
            return;
        }
        size_t worst_idx = 0;
        for (size_t i = 1; i < captured_icons.size(); ++i) {
            if (captured_icons[i].pre_score < captured_icons[worst_idx].pre_score ||
                (captured_icons[i].pre_score == captured_icons[worst_idx].pre_score &&
                 captured_icons[i].size_bytes < captured_icons[worst_idx].size_bytes)) {
                worst_idx = i;
            }
        }
        if (ci.pre_score > captured_icons[worst_idx].pre_score ||
            (ci.pre_score == captured_icons[worst_idx].pre_score &&
             ci.size_bytes > captured_icons[worst_idx].size_bytes)) {
            captured_icons[worst_idx] = std::move(ci);
        }
    };

    std::vector<ArchiveEntryInfo> entries;
    if (!SafeArchiveExtractor::list_entries(path, entries, info.extracted_size_bytes,
                                            info.common_root, info.error, {},
                                            capture_filter, capture_cb)) {
        info.ok = false;
        return info;
    }

    std::vector<std::string> rel_files;
    std::vector<std::string> desktop_candidates;
    std::vector<std::string> metainfo_candidates;
    std::vector<std::string> product_json_candidates;
    std::vector<std::string> package_json_candidates;
    std::unordered_map<std::string, std::string> meta_bytes;

    for (auto& [raw_p, body] : captured_meta) {
        const std::string stripped = strip_root(raw_p, info.common_root);
        if (stripped.empty()) continue;
        const std::string base_low = to_lower(std::filesystem::path(stripped).filename().string());
        if (base_low.ends_with(".desktop")) desktop_candidates.push_back(stripped);
        else if (base_low.ends_with(".metainfo.xml") || base_low.ends_with(".appdata.xml")) metainfo_candidates.push_back(stripped);
        else if (base_low == "product.json") product_json_candidates.push_back(stripped);
        else if (base_low == "package.json" && path_depth(stripped) <= 3) package_json_candidates.push_back(stripped);
        else continue;
        meta_bytes.emplace(stripped, std::move(body));
    }

    for (const auto& e : entries) {
        if (e.is_dir || e.is_symlink) continue;
        const std::string stripped = strip_root(e.path, info.common_root);
        if (stripped.empty()) continue;
        rel_files.push_back(stripped);

        if (e.is_executable) {
            const std::string ext = to_lower(std::filesystem::path(stripped).extension().string());
            if (ext != ".so" && ext != ".sh" && ext != ".py" && ext != ".desktop" &&
                ext != ".js" && ext != ".mjs" && ext != ".node") {
                info.candidate_execs.push_back(stripped);
            }
        }
    }

    // Sort shallowest metadata files first.
    auto by_depth = [](const std::string& a, const std::string& b) {
        const size_t da = path_depth(a), db = path_depth(b);
        if (da != db) return da < db;
        return a.size() < b.size();
    };
    std::sort(desktop_candidates.begin(), desktop_candidates.end(), by_depth);
    std::sort(metainfo_candidates.begin(), metainfo_candidates.end(), by_depth);
    std::sort(product_json_candidates.begin(), product_json_candidates.end(), by_depth);
    std::sort(package_json_candidates.begin(), package_json_candidates.end(), by_depth);

    bool name_from_metadata = false;
    std::vector<std::string> preferred_icon_stems;
    std::vector<std::string> preferred_exec_names;

    auto add_preferred_icon = [&](const std::string& raw) {
        const std::string clean = to_lower(std::filesystem::path(trim(raw)).stem().string());
        if (!clean.empty() && std::find(preferred_icon_stems.begin(), preferred_icon_stems.end(), clean) == preferred_icon_stems.end()) {
            preferred_icon_stems.push_back(clean);
        }
    };

    // Priority 1: Bundled .desktop file (Exec= accepted ONLY if it resolves inside app dir)
    for (const auto& rel : desktop_candidates) {
        auto it = meta_bytes.find(rel);
        if (it == meta_bytes.end()) continue;
        auto dinfo = parse_and_validate_desktop_bytes(
            it->second, std::filesystem::path(rel).filename().string(), rel_files, "");
        if (dinfo.valid) {
            info.bundled_desktop = dinfo;
            if (!dinfo.name.empty()) {
                info.display_name = sanitize_single_line(dinfo.name);
                info.suggested_app_id = sanitize_app_id(info.display_name);
                name_from_metadata = true;
                info.metadata_source = ".desktop";
            }
            if (!dinfo.comment.empty()) info.description = sanitize_single_line(dinfo.comment);
            if (!dinfo.icon.empty()) add_preferred_icon(dinfo.icon);
            if (!dinfo.resolved_rel_exec.empty()) preferred_exec_names.push_back(dinfo.resolved_rel_exec);
            break;
        }
        if (!name_from_metadata && !dinfo.name.empty()) {
            info.display_name = sanitize_single_line(dinfo.name);
            info.suggested_app_id = sanitize_app_id(info.display_name);
            name_from_metadata = true;
            info.metadata_source = ".desktop";
            if (!dinfo.comment.empty() && info.description.empty()) info.description = sanitize_single_line(dinfo.comment);
            if (!dinfo.icon.empty()) add_preferred_icon(dinfo.icon);
            info.bundled_desktop.categories = dinfo.categories;
            info.bundled_desktop.terminal = dinfo.terminal;
        }
    }

    // Priority 2: AppStream *.metainfo.xml / *.appdata.xml
    for (const auto& rel : metainfo_candidates) {
        auto it = meta_bytes.find(rel);
        if (it == meta_bytes.end()) continue;
        const std::string xml_name = sanitize_single_line(parse_xml_tag_text(it->second, "name"));
        const std::string xml_sum = sanitize_single_line(parse_xml_tag_text(it->second, "summary"));
        const std::string xml_ver = sanitize_single_line(parse_xml_release_version(it->second));
        if (!name_from_metadata && !xml_name.empty()) {
            info.display_name = xml_name;
            info.suggested_app_id = sanitize_app_id(xml_name);
            name_from_metadata = true;
            info.metadata_source = "metainfo.xml";
        }
        if (info.description.empty() && !xml_sum.empty()) info.description = xml_sum;
        if (info.version.empty() && !xml_ver.empty()) info.version = xml_ver;
    }

    // Priority 3: product.json (generic metadata used by Electron/desktop IDE tarballs)
    for (const auto& rel : product_json_candidates) {
        auto it = meta_bytes.find(rel);
        if (it == meta_bytes.end()) continue;
        const std::string name_long = sanitize_single_line(parse_json_top_string(it->second, "nameLong"));
        const std::string name_short = sanitize_single_line(parse_json_top_string(it->second, "nameShort"));
        const std::string app_name = sanitize_single_line(parse_json_top_string(it->second, "applicationName"));
        const std::string ver = sanitize_single_line(parse_json_top_string(it->second, "version"));
        const std::string icon_name = sanitize_single_line(parse_json_top_string(it->second, "linuxIconName"));
        const std::string best_name = !name_long.empty() ? name_long : (!name_short.empty() ? name_short : app_name);
        if (!name_from_metadata && !best_name.empty()) {
            info.display_name = best_name;
            info.suggested_app_id = sanitize_app_id(!app_name.empty() ? app_name : best_name);
            name_from_metadata = true;
            info.metadata_source = "product.json";
        }
        if (info.version.empty() && !ver.empty()) info.version = ver;
        if (!icon_name.empty()) add_preferred_icon(icon_name);
        if (!app_name.empty()) {
            add_preferred_icon(app_name);
            preferred_exec_names.push_back("bin/" + app_name);
            preferred_exec_names.push_back(app_name);
        }
    }

    // Priority 4: shallowest package.json (non-node_modules)
    for (const auto& rel : package_json_candidates) {
        auto it = meta_bytes.find(rel);
        if (it == meta_bytes.end()) continue;
        const std::string prod = sanitize_single_line(parse_json_top_string(it->second, "productName"));
        const std::string pkg_name = sanitize_single_line(parse_json_top_string(it->second, "name"));
        const std::string ver = sanitize_single_line(parse_json_top_string(it->second, "version"));
        const std::string desc = sanitize_single_line(parse_json_top_string(it->second, "description"));
        const std::string best_name = !prod.empty() ? prod : pkg_name;
        if (!name_from_metadata && !best_name.empty()) {
            info.display_name = best_name;
            info.suggested_app_id = sanitize_app_id(best_name);
            name_from_metadata = true;
            info.metadata_source = "package.json";
        }
        if (info.version.empty() && !ver.empty()) info.version = ver;
        if (info.description.empty() && !desc.empty()) info.description = desc;
        if (!pkg_name.empty()) {
            add_preferred_icon(pkg_name);
            preferred_exec_names.push_back(pkg_name);
            preferred_exec_names.push_back("bin/" + pkg_name);
        }
    }

    if (!name_from_metadata) {
        if (!info.common_root.empty() && !is_generic_folder_name(info.common_root)) {
            info.metadata_source = "folder";
        } else {
            info.metadata_source = "filename";
        }
    }
    add_preferred_icon(info.suggested_app_id);
    if (!info.common_root.empty()) add_preferred_icon(info.common_root);

    // Sort candidate executables preferring bundled desktop Exec=, metadata applicationName,
    // and top-level/bin binaries while deprioritizing sandbox/crashpad helper binaries.
    std::sort(info.candidate_execs.begin(), info.candidate_execs.end(),
              [&](const std::string& a, const std::string& b) {
                  auto exec_rank = [&](const std::string& r) -> int {
                      const std::string base_low = to_lower(std::filesystem::path(r).filename().string());
                      int rank = 0;
                      if (std::find(preferred_exec_names.begin(), preferred_exec_names.end(), r) != preferred_exec_names.end()) {
                          rank += 200;
                      }
                      if (is_helper_binary_name(base_low)) rank -= 150;
                      if (r.find('/') == std::string::npos) rank += 40;
                      else if (r.rfind("bin/", 0) == 0) rank += 35;
                      if (base_low == info.suggested_app_id) rank += 25;
                      return rank;
                  };
                  const int ra = exec_rank(a);
                  const int rb = exec_rank(b);
                  if (ra != rb) return ra > rb;
                  return a.size() < b.size();
              });

    if (!info.candidate_execs.empty()) {
        info.selected_rel_exec = info.candidate_execs.front();
    } else {
        info.needs_exec_picker = true;
    }

    // Score all captured icons using metadata names + PNG dimensions + SVG color analysis.
    struct ScoredIcon {
        std::string rel;
        int score;
        uint64_t size;
        const std::string* bytes;
    };
    std::vector<ScoredIcon> scored_icons;
    scored_icons.reserve(captured_icons.size());
    for (const auto& ci : captured_icons) {
        const std::string rel = strip_root(ci.raw_path, info.common_root);
        if (rel.empty()) continue;
        const int s = score_icon_bytes(rel, ci.size_bytes, ci.bytes, preferred_icon_stems);
        scored_icons.push_back({rel, s, ci.size_bytes, &ci.bytes});
    }
    std::sort(scored_icons.begin(), scored_icons.end(), [](const ScoredIcon& a, const ScoredIcon& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.size > b.size;
    });

    int best_icon_score = -999;
    const size_t keep_limit = std::min<size_t>(scored_icons.size(), 12);
    for (size_t i = 0; i < keep_limit; ++i) {
        if (i == 0) best_icon_score = scored_icons[i].score;
        info.candidate_icons.push_back(scored_icons[i].rel);
    }
    if (!info.candidate_icons.empty()) {
        info.icon_rel_path = info.candidate_icons.front();
    }

    // Extract preview images for top candidate icons into preview_temp_dir.
    if (!preview_temp_dir.empty() && !scored_icons.empty()) {
        const std::filesystem::path icon_dir = preview_temp_dir / "icons";
        std::filesystem::create_directories(icon_dir, ec);
        if (!ec) {
            ::chmod(icon_dir.c_str(), 0700);
            const size_t prev_limit = std::min<size_t>(scored_icons.size(), 8);
            for (size_t i = 0; i < prev_limit; ++i) {
                const auto& sc = scored_icons[i];
                if (!sc.bytes || sc.bytes->empty()) continue;
                std::string ext = to_lower(std::filesystem::path(sc.rel).extension().string());
                if (ext != ".png" && ext != ".svg" && ext != ".ico") continue;
                const std::filesystem::path out_p = icon_dir / ("cand_" + std::to_string(i) + ext);
                std::ofstream ofs(out_p, std::ios::binary | std::ios::trunc);
                if (ofs.is_open()) {
                    ofs.write(sc.bytes->data(), static_cast<std::streamsize>(sc.bytes->size()));
                    ofs.close();
                    ::chmod(out_p.c_str(), 0600);
                    info.candidate_icon_previews.push_back(out_p.string());
                    if (i == 0) {
                        info.extracted_icon_preview_path = out_p;
                    }
                }
            }
        }
    }

    info.metadata_confident = (name_from_metadata && best_icon_score >= 20);
    info.warning = "This archive is from an unverified local file. Nothing inside it will be run during install.";
    info.ok = true;
    return info;
}

} // namespace tinexus::app_installer
