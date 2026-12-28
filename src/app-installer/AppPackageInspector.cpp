// SPDX-License-Identifier: GPL-2.0-or-later
#include "AppPackageInspector.hpp"
#include "DebVersionGate.hpp"
#include "SubprocessHelper.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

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

    if (info.kind == PackageKind::NotAnApp) {
        info.ok = false;
        info.error = "This file does not appear to be an installable app (.tar.gz, .AppImage, or .deb).";
        return info;
    }

    if (info.kind == PackageKind::DebPackage) {
        const auto res = run_argv({
            "/usr/bin/dpkg-deb", "-f", path.string(),
            "Package", "Version", "Architecture", "Description", "Maintainer", "Installed-Size"
        }, cancel, 256u * 1024u);
        if (!res.started || res.exit_code != 0) {
            info.ok = false;
            info.error = "Failed to read .deb package metadata.";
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

    // TarArchive inspection (strictly read-only via libarchive)
    std::vector<ArchiveEntryInfo> entries;
    if (!SafeArchiveExtractor::list_entries(path, entries, info.extracted_size_bytes,
                                            info.common_root, info.error)) {
        info.ok = false;
        return info;
    }

    std::vector<std::string> rel_files;
    for (const auto& e : entries) {
        if (e.is_dir || e.is_symlink) continue;
        const std::string stripped = strip_root(e.path, info.common_root);
        if (stripped.empty()) continue;
        rel_files.push_back(stripped);
        if (e.is_executable) {
            const std::string ext = to_lower(std::filesystem::path(stripped).extension().string());
            if (ext != ".so" && ext != ".sh" && ext != ".py" && ext != ".desktop") {
                info.candidate_execs.push_back(stripped);
            }
        }
        if (is_icon_ext(stripped) && info.candidate_icons.size() < 24) {
            info.candidate_icons.push_back(stripped);
        }
    }

    std::sort(info.candidate_execs.begin(), info.candidate_execs.end(), [](const std::string& a, const std::string& b) {
        const bool a_top = (a.find('/') == std::string::npos || a.rfind("bin/", 0) == 0);
        const bool b_top = (b.find('/') == std::string::npos || b.rfind("bin/", 0) == 0);
        if (a_top != b_top) return a_top;
        return a.size() < b.size();
    });

    if (!info.candidate_execs.empty()) {
        info.selected_rel_exec = info.candidate_execs.front();
    } else {
        info.needs_exec_picker = true;
    }
    if (!info.candidate_icons.empty()) {
        info.icon_rel_path = info.candidate_icons.front();
    }

    info.warning = "This archive is from an unverified local file. Nothing inside it will be run during install.";
    info.ok = true;
    return info;
}

} // namespace tinexus::app_installer
