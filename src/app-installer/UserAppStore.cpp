// SPDX-License-Identifier: GPL-2.0-or-later
#include "UserAppStore.hpp"
#include "SafeArchiveExtractor.hpp"
#include "SubprocessHelper.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace tinexus::app_installer {
namespace {

std::string make_uuid_token() {
    std::random_device rd;
    uint64_t a = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    uint64_t b = static_cast<uint64_t>(::getpid());
    std::ostringstream oss;
    oss << std::hex << a << "-" << b;
    return oss.str();
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        const auto ch = static_cast<unsigned char>(c);
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20u) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

std::string json_get_string(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            ++pos;
            switch (json[pos]) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(json[pos]); break;
            }
        } else {
            out.push_back(json[pos]);
        }
        ++pos;
    }
    return out;
}

int64_t json_get_int(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return 0;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return 0;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    try {
        return std::stoll(json.substr(pos));
    } catch (...) {
        return 0;
    }
}

bool write_file_atomic(const std::filesystem::path& path, const std::string& content, mode_t mode, std::string& err) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        err = "Failed to create directory: " + path.parent_path().string();
        return false;
    }
    const std::filesystem::path tmp = path.string() + ".tmp." + make_uuid_token();
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) {
        err = std::string("Failed to open temp file: ") + std::strerror(errno);
        return false;
    }
    const char* p = content.data();
    size_t left = content.size();
    while (left > 0) {
        const ssize_t w = ::write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            const int saved = errno;
            ::close(fd);
            ::unlink(tmp.c_str());
            err = (saved == ENOSPC) ? "Disk full while saving file." : std::string("Write failed: ") + std::strerror(saved);
            return false;
        }
        p += w;
        left -= static_cast<size_t>(w);
    }
    ::fsync(fd);
    ::fchmod(fd, mode);
    ::close(fd);
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        const int saved = errno;
        ::unlink(tmp.c_str());
        err = std::string("Atomic rename failed: ") + std::strerror(saved);
        return false;
    }
    return true;
}

bool copy_file_atomic(const std::filesystem::path& src,
                      const std::filesystem::path& dst,
                      mode_t mode,
                      std::atomic<bool>* cancel,
                      const std::function<void(uint64_t, uint64_t, const std::string&)>& progress,
                      std::string& err,
                      bool& out_cancelled,
                      bool no_follow = false) {
    out_cancelled = false;
    std::error_code ec;
    const uint64_t total = std::filesystem::file_size(src, ec);
    if (ec) {
        err = "Failed to stat source file.";
        return false;
    }
    std::filesystem::create_directories(dst.parent_path(), ec);
    if (ec) {
        err = "Failed to create destination folder.";
        return false;
    }

    const int in_flags = O_RDONLY | O_CLOEXEC | (no_follow ? O_NOFOLLOW : 0);
    const int in_fd = ::open(src.c_str(), in_flags);
    if (in_fd < 0) {
        err = std::string("Failed to open source file: ") + std::strerror(errno);
        return false;
    }
    struct stat in_st {};
    if (::fstat(in_fd, &in_st) != 0 || !S_ISREG(in_st.st_mode)) {
        ::close(in_fd);
        err = "Source file is not a regular file.";
        return false;
    }
    const std::filesystem::path tmp = dst.string() + ".tmp." + make_uuid_token();
    const int out_fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    if (out_fd < 0) {
        const int saved = errno;
        ::close(in_fd);
        err = std::string("Failed to create temp file: ") + std::strerror(saved);
        return false;
    }

    char buf[65536];
    uint64_t done = 0;
    const std::string fname = src.filename().string();
    while (true) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            ::close(in_fd);
            ::close(out_fd);
            ::unlink(tmp.c_str());
            out_cancelled = true;
            err = "Installation cancelled.";
            return false;
        }
        const ssize_t n = ::read(in_fd, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            const int saved = errno;
            ::close(in_fd);
            ::close(out_fd);
            ::unlink(tmp.c_str());
            err = std::string("Read failed: ") + std::strerror(saved);
            return false;
        }
        const char* p = buf;
        size_t left = static_cast<size_t>(n);
        while (left > 0) {
            const ssize_t w = ::write(out_fd, p, left);
            if (w < 0) {
                if (errno == EINTR) continue;
                const int saved = errno;
                ::close(in_fd);
                ::close(out_fd);
                ::unlink(tmp.c_str());
                err = (saved == ENOSPC) ? "Disk full while copying file." : std::string("Write failed: ") + std::strerror(saved);
                return false;
            }
            p += w;
            left -= static_cast<size_t>(w);
        }
        done += static_cast<uint64_t>(n);
        if (progress) {
            progress(done, total, fname);
        }
    }
    ::close(in_fd);
    ::fsync(out_fd);
    ::fchmod(out_fd, mode);
    ::close(out_fd);
    if (::rename(tmp.c_str(), dst.c_str()) != 0) {
        const int saved = errno;
        ::unlink(tmp.c_str());
        err = std::string("Atomic rename failed: ") + std::strerror(saved);
        return false;
    }
    return true;
}

std::string quote_desktop_exec_path(const std::filesystem::path& exec_path) {
    // Freedesktop Desktop Entry Spec Exec quoting: escape \, ", `, $, and % -> %%.
    std::string out = "\"";
    for (char ch : exec_path.string()) {
        if (ch == '\\' || ch == '"' || ch == '`' || ch == '$') {
            out.push_back('\\');
            out.push_back(ch);
        } else if (ch == '%') {
            out += "%%";
        } else {
            out.push_back(ch);
        }
    }
    out.push_back('"');
    return out;
}

std::string serialize_manifest(const InstalledAppRecord& r) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"app_id\": \"" << json_escape(r.app_id) << "\",\n"
        << "  \"name\": \"" << json_escape(r.name) << "\",\n"
        << "  \"kind\": \"" << json_escape(r.kind) << "\",\n"
        << "  \"version\": \"" << json_escape(r.version) << "\",\n"
        << "  \"source_path\": \"" << json_escape(r.source_path) << "\",\n"
        << "  \"app_dir\": \"" << json_escape(r.app_dir) << "\",\n"
        << "  \"desktop_file\": \"" << json_escape(r.desktop_file) << "\",\n"
        << "  \"icon_file\": \"" << json_escape(r.icon_file) << "\",\n"
        << "  \"exec_path\": \"" << json_escape(r.exec_path) << "\",\n"
        << "  \"deb_package\": \"" << json_escape(r.deb_package) << "\",\n"
        << "  \"size_bytes\": " << r.size_bytes << ",\n"
        << "  \"installed_at_epoch\": " << r.installed_at_epoch << "\n"
        << "}\n";
    return oss.str();
}

bool parse_manifest_file(const std::filesystem::path& p, InstalledAppRecord& out) {
    std::ifstream in(p, std::ios::binary);
    if (!in.is_open()) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string body = ss.str();
    out.app_id = json_get_string(body, "app_id");
    if (out.app_id.empty()) return false;
    out.name = json_get_string(body, "name");
    out.kind = json_get_string(body, "kind");
    out.version = json_get_string(body, "version");
    out.source_path = json_get_string(body, "source_path");
    out.app_dir = json_get_string(body, "app_dir");
    out.desktop_file = json_get_string(body, "desktop_file");
    out.icon_file = json_get_string(body, "icon_file");
    out.exec_path = json_get_string(body, "exec_path");
    out.deb_package = json_get_string(body, "deb_package");
    out.size_bytes = static_cast<uint64_t>(std::max<int64_t>(0, json_get_int(body, "size_bytes")));
    out.installed_at_epoch = json_get_int(body, "installed_at_epoch");
    return true;
}

bool is_direct_child_under(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    std::error_code ec;
    const auto cr = std::filesystem::weakly_canonical(root, ec);
    if (ec) return false;
    const auto cc = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) return false;
    return cc.parent_path() == cr && !cc.filename().empty() && cc.filename() != "." && cc.filename() != "..";
}

bool is_nested_under(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    std::error_code ec;
    const auto cr = std::filesystem::weakly_canonical(root, ec);
    if (ec) return false;
    const auto cc = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) return false;
    const std::string rs = cr.string();
    const std::string cs = cc.string();
    return cs.size() > rs.size() && cs.rfind(rs + "/", 0) == 0;
}

std::string unique_app_id(const std::string& base_id) {
    std::string safe = AppPackageInspector::sanitize_app_id(base_id);
    std::error_code ec;
    if (!std::filesystem::exists(UserAppStore::apps_root() / safe, ec) &&
        !std::filesystem::exists(UserAppStore::manifests_dir() / (safe + ".json"), ec)) {
        return safe;
    }
    for (int i = 2; i < 1000; ++i) {
        std::string cand = safe + "-" + std::to_string(i);
        if (!std::filesystem::exists(UserAppStore::apps_root() / cand, ec) &&
            !std::filesystem::exists(UserAppStore::manifests_dir() / (cand + ".json"), ec)) {
            return cand;
        }
    }
    return safe + "-" + make_uuid_token();
}

std::filesystem::path install_icon_for_app(const std::string& app_id,
                                           const std::filesystem::path& src_icon,
                                           const std::filesystem::path& must_stay_under,
                                           std::string& out_error) {
    if (src_icon.empty()) return {};
    // Reject symlinks and non-regular files outright before opening.
    struct stat lst {};
    if (::lstat(src_icon.c_str(), &lst) != 0 || !S_ISREG(lst.st_mode)) {
        return {};
    }
    if (!must_stay_under.empty()) {
        std::error_code ec;
        const auto canon_root = std::filesystem::canonical(must_stay_under, ec);
        if (ec || canon_root.empty()) return {};
        const auto canon_icon = std::filesystem::canonical(src_icon, ec);
        if (ec || canon_icon.empty()) return {};
        const std::string rs = canon_root.string();
        const std::string is = canon_icon.string();
        if (is.size() <= rs.size() || is.rfind(rs + "/", 0) != 0) {
            return {};
        }
    }
    std::string ext = src_icon.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (ext != ".svg" && ext != ".png") {
        ext = ".png";
    }
    const std::string size_dir = (ext == ".svg") ? "scalable" : "256x256";
    const std::filesystem::path dst =
        UserAppStore::icons_root() / size_dir / "apps" / ("tinexus-user-" + app_id + ext);
    bool cancelled = false;
    if (!copy_file_atomic(src_icon, dst, 0644, nullptr, {}, out_error, cancelled, /*no_follow=*/true)) {
        return {};
    }
    return dst;
}

std::string build_desktop_entry(const std::string& app_id,
                                const std::string& name,
                                const std::string& comment,
                                const std::filesystem::path& exec_path,
                                const std::string& icon_name,
                                const std::string& categories,
                                bool terminal) {
    std::ostringstream oss;
    oss << "[Desktop Entry]\n"
        << "Type=Application\n"
        << "Version=1.0\n"
        << "Name=" << name << "\n";
    if (!comment.empty()) {
        oss << "Comment=" << comment << "\n";
    }
    oss << "Exec=" << quote_desktop_exec_path(exec_path) << "\n";
    if (!icon_name.empty()) {
        oss << "Icon=" << icon_name << "\n";
    } else {
        oss << "Icon=application-x-executable\n";
    }
    oss << "Terminal=" << (terminal ? "true" : "false") << "\n"
        << "Categories=" << (categories.empty() ? "Utility;" : categories) << "\n"
        << "X-Tinexus-Installer-Id=" << app_id << "\n";
    return oss.str();
}

} // namespace

std::filesystem::path UserAppStore::data_home() {
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) return p;
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".local" / "share";
    }
    return {};
}

std::filesystem::path UserAppStore::apps_root() {
    return data_home() / "tinexus" / "apps";
}

std::filesystem::path UserAppStore::manifests_dir() {
    return data_home() / "tinexus" / "app-installer" / "manifests";
}

std::filesystem::path UserAppStore::deb_icons_dir() {
    return data_home() / "tinexus" / "app-installer" / "icons";
}

std::filesystem::path UserAppStore::desktop_dir() {
    return data_home() / "applications";
}

std::filesystem::path UserAppStore::icons_root() {
    return data_home() / "icons" / "hicolor";
}

size_t UserAppStore::sweep_orphan_staging_dirs() {
    const auto root = apps_root();
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) {
        return 0;
    }
    size_t swept = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind(".staging-", 0) != 0 || name.ends_with(".lock")) continue;
        if (!entry.is_directory(ec)) continue;
        const std::filesystem::path lock_path = root / (name + ".lock");
        const int lfd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (lfd >= 0) {
            if (::flock(lfd, LOCK_EX | LOCK_NB) == 0) {
                std::filesystem::remove_all(entry.path(), ec);
                ::unlink(lock_path.c_str());
                ++swept;
            }
            ::close(lfd);
        }
    }
    return swept;
}

InstallResult UserAppStore::install_user_package(
    const PackageInfo& info,
    const std::string& chosen_rel_exec,
    std::atomic<bool>* cancel,
    const std::function<void(uint64_t, uint64_t, const std::string&)>& progress,
    uint64_t simulated_free_bytes_override) {
    InstallResult out;
    if (info.kind != PackageKind::TarArchive && info.kind != PackageKind::AppImage) {
        out.error = "Unsupported package type for per-user install.";
        return out;
    }
    if (data_home().empty()) {
        out.error = "XDG_DATA_HOME and HOME are not set.";
        return out;
    }

    std::error_code ec;
    const auto root = apps_root();
    std::filesystem::create_directories(root, ec);
    if (ec) {
        out.error = "Failed to create personal Applications folder.";
        return out;
    }
    ::chmod(root.c_str(), 0700);

    // Pre-flight disk space check before creating staging directory.
    constexpr uint64_t kHeadroom = 64ull * 1024ull * 1024ull;
    uint64_t free_bytes = simulated_free_bytes_override;
    if (free_bytes == UINT64_MAX) {
        struct statvfs st {};
        if (::statvfs(root.c_str(), &st) != 0) {
            out.error = "Unable to check available disk space.";
            return out;
        }
        free_bytes = static_cast<uint64_t>(st.f_bavail) * static_cast<uint64_t>(st.f_frsize);
    }
    const uint64_t need = (info.kind == PackageKind::AppImage) ? info.archive_size_bytes : info.extracted_size_bytes;
    if (free_bytes < need + kHeadroom) {
        out.error = "Not enough free disk space to install this app safely.";
        return out;
    }

    const std::string token = make_uuid_token();
    const std::filesystem::path staging = root / (".staging-" + token);
    const std::filesystem::path lock_path = root / (".staging-" + token + ".lock");
    const int lock_fd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (lock_fd >= 0) {
        (void)::flock(lock_fd, LOCK_EX | LOCK_NB);
    }
    auto cleanup_staging = [&]() {
        std::error_code rem_ec;
        std::filesystem::remove_all(staging, rem_ec);
        if (lock_fd >= 0) {
            ::close(lock_fd);
            ::unlink(lock_path.c_str());
        }
    };

    if (::mkdir(staging.c_str(), 0755) != 0) {
        out.error = std::string("Failed to create staging folder: ") + std::strerror(errno);
        cleanup_staging();
        return out;
    }

    std::string chosen_exec = chosen_rel_exec.empty() ? info.selected_rel_exec : chosen_rel_exec;
    std::filesystem::path staged_icon;

    if (info.kind == PackageKind::AppImage) {
        const std::string fname = info.source_path.filename().string();
        bool cancelled = false;
        if (!copy_file_atomic(info.source_path, staging / fname, 0755, cancel, progress, out.error, cancelled)) {
            out.cancelled = cancelled;
            cleanup_staging();
            return out;
        }
        chosen_exec = fname;
        if (!info.extracted_icon_preview_path.empty()) {
            staged_icon = info.extracted_icon_preview_path;
        }
    } else {
        ArchiveSafetyLimits limits;
        const bool strip_root = !info.common_root.empty();
        const auto ex = SafeArchiveExtractor::extract_to_dir(
            info.source_path, staging, strip_root, limits, cancel, progress,
            info.extracted_size_bytes, simulated_free_bytes_override);
        if (!ex.ok) {
            out.cancelled = ex.cancelled;
            out.error = ex.error;
            cleanup_staging();
            return out;
        }

        // Check for a bundled .desktop file inside the extracted archive and accept it ONLY
        // if Exec= resolves strictly inside the staging directory.
        std::vector<std::string> staged_files;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 staging, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (ec || !entry.is_regular_file(ec)) continue;
            const auto rel = std::filesystem::relative(entry.path(), staging, ec);
            if (!ec) staged_files.push_back(rel.string());
        }

        if (chosen_exec.empty()) {
            for (const auto& rel : staged_files) {
                if (rel.size() > 8 && rel.substr(rel.size() - 8) == ".desktop") {
                    std::ifstream df(staging / rel, std::ios::binary);
                    std::stringstream ss;
                    ss << df.rdbuf();
                    const auto parsed = AppPackageInspector::parse_and_validate_desktop_bytes(
                        ss.str(), std::filesystem::path(rel).filename().string(), staged_files, "");
                    if (parsed.valid) {
                        chosen_exec = parsed.resolved_rel_exec;
                        break;
                    }
                }
            }
        }
        if (chosen_exec.empty()) {
            const auto found_execs = AppPackageInspector::find_executables_in_dir(staging);
            if (found_execs.empty()) {
                out.needs_exec_picker = true;
                out.error = "No executable program was identified inside this archive.";
                cleanup_staging();
                return out;
            }
            chosen_exec = found_execs.front();
        }
        if (!info.icon_rel_path.empty() && std::filesystem::exists(staging / info.icon_rel_path, ec)) {
            staged_icon = staging / info.icon_rel_path;
        }
    }

    // Validate chosen executable strictly inside staging BEFORE committing.
    std::string clean_rel_exec;
    if (!SafeArchiveExtractor::normalize_relative_path(chosen_exec, clean_rel_exec) || clean_rel_exec.empty()) {
        out.error = "Executable path escapes the application folder.";
        cleanup_staging();
        return out;
    }
    if (!AppPackageInspector::validate_exec_inside_dir(staging, staging / clean_rel_exec, out.error)) {
        cleanup_staging();
        return out;
    }
    // Ensure executable bit on the chosen program.
    ::chmod((staging / clean_rel_exec).c_str(), 0755);

    const std::string app_id = unique_app_id(info.suggested_app_id);
    const std::filesystem::path final_dir = root / app_id;

    // Atomic commit into $XDG_DATA_HOME/tinexus/apps/<app-id>
    if (::rename(staging.c_str(), final_dir.c_str()) != 0) {
        out.error = std::string("Failed to commit application folder: ") + std::strerror(errno);
        cleanup_staging();
        return out;
    }
    if (lock_fd >= 0) {
        ::close(lock_fd);
        ::unlink(lock_path.c_str());
    }

    // Write icon FIRST so Shell/Launcher/Dock watchers already find it when .desktop appears.
    std::filesystem::path icon_src = staged_icon;
    std::filesystem::path icon_root_bound;
    if (info.kind == PackageKind::TarArchive) {
        if (!info.icon_rel_path.empty()) {
            icon_src = final_dir / info.icon_rel_path;
            icon_root_bound = final_dir;
        } else if (!info.extracted_icon_preview_path.empty()) {
            icon_src = info.extracted_icon_preview_path;
        }
    }
    std::string icon_err;
    const std::filesystem::path installed_icon = install_icon_for_app(app_id, icon_src, icon_root_bound, icon_err);
    const std::string icon_name = installed_icon.empty() ? std::string() : ("tinexus-user-" + app_id);

    std::string safe_name;
    for (char c : info.display_name) {
        const auto ch = static_cast<unsigned char>(c);
        if (ch < 0x20u || ch == 0x7Fu) continue;
        safe_name.push_back(static_cast<char>(ch));
    }
    if (safe_name.empty()) safe_name = app_id;

    const std::filesystem::path final_exec = final_dir / clean_rel_exec;
    const std::filesystem::path desktop_path = desktop_dir() / ("tinexus-user-" + app_id + ".desktop");
    const std::string desktop_body = build_desktop_entry(
        app_id, safe_name, info.description, final_exec, icon_name,
        info.bundled_desktop.categories, info.bundled_desktop.terminal);

    if (!write_file_atomic(desktop_path, desktop_body, 0644, out.error)) {
        std::filesystem::remove_all(final_dir, ec);
        if (!installed_icon.empty()) ::unlink(installed_icon.c_str());
        return out;
    }

    InstalledAppRecord rec;
    rec.app_id = app_id;
    rec.name = safe_name;
    rec.kind = (info.kind == PackageKind::AppImage) ? "appimage" : "tar";
    rec.version = info.version;
    rec.source_path = info.source_path.string();
    rec.app_dir = final_dir.string();
    rec.desktop_file = desktop_path.string();
    rec.icon_file = installed_icon.string();
    rec.exec_path = final_exec.string();
    rec.size_bytes = need;
    rec.installed_at_epoch = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    const std::filesystem::path manifest_path = manifests_dir() / (app_id + ".json");
    if (!write_file_atomic(manifest_path, serialize_manifest(rec), 0600, out.error)) {
        ::unlink(desktop_path.c_str());
        if (!installed_icon.empty()) ::unlink(installed_icon.c_str());
        std::filesystem::remove_all(final_dir, ec);
        return out;
    }

    out.ok = true;
    out.record = std::move(rec);
    return out;
}

InstallResult UserAppStore::extract_only(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& destination_parent,
    std::atomic<bool>* cancel,
    const std::function<void(uint64_t, uint64_t, const std::string&)>& progress,
    uint64_t simulated_free_bytes_override) {
    InstallResult out;
    std::error_code ec;
    if (!std::filesystem::exists(destination_parent, ec) || !std::filesystem::is_directory(destination_parent, ec)) {
        out.error = "Destination folder does not exist.";
        return out;
    }
    const std::string stem = AppPackageInspector::sanitize_app_id(archive_path.stem().string());
    std::filesystem::path target = destination_parent / stem;
    for (int i = 2; std::filesystem::exists(target, ec) && i < 1000; ++i) {
        target = destination_parent / (stem + "-" + std::to_string(i));
    }
    if (::mkdir(target.c_str(), 0755) != 0) {
        out.error = std::string("Failed to create folder: ") + std::strerror(errno);
        return out;
    }
    const auto ex = SafeArchiveExtractor::extract_to_dir(
        archive_path, target, true, {}, cancel, progress, 0, simulated_free_bytes_override);
    if (!ex.ok) {
        std::filesystem::remove_all(target, ec);
        out.cancelled = ex.cancelled;
        out.error = ex.error;
        return out;
    }
    out.ok = true;
    out.extracted_dir = target;
    return out;
}

bool UserAppStore::record_deb_install(const PackageInfo& info, std::string& out_error) {
    InstalledAppRecord rec;
    rec.app_id = "deb-" + AppPackageInspector::sanitize_app_id(info.deb_package);
    rec.name = info.display_name.empty() ? info.deb_package : info.display_name;
    rec.kind = "deb";
    rec.version = info.version;
    rec.source_path = info.source_path.string();
    rec.deb_package = info.deb_package;
    if (!info.deb_desktop_id.empty()) {
        rec.desktop_file = (std::filesystem::path("/usr/share/applications") / info.deb_desktop_id).string();
    }
    rec.size_bytes = info.extracted_size_bytes;
    rec.installed_at_epoch = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    // Persist a private copy of the extracted preview icon so Applications shows it after install
    // and remove_manifest_only() deletes ONLY our private copy on uninstall (never /usr/share).
    if (!info.extracted_icon_preview_path.empty()) {
        struct stat ic_st {};
        if (::lstat(info.extracted_icon_preview_path.c_str(), &ic_st) == 0 && S_ISREG(ic_st.st_mode)) {
            std::string ext = info.extracted_icon_preview_path.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (ext != ".png" && ext != ".svg" && ext != ".ico") ext = ".png";
            const std::filesystem::path dst = deb_icons_dir() / (rec.app_id + ext);
            std::string icon_err;
            bool cancelled = false;
            if (copy_file_atomic(info.extracted_icon_preview_path, dst, 0644, nullptr, {}, icon_err, cancelled, /*no_follow=*/true)) {
                rec.icon_file = dst.string();
            }
        }
    }
    return write_file_atomic(manifests_dir() / (rec.app_id + ".json"), serialize_manifest(rec), 0600, out_error);
}

bool UserAppStore::remove_manifest_only(const std::string& app_id) {
    const std::filesystem::path m = manifests_dir() / (app_id + ".json");
    if (!is_direct_child_under(manifests_dir(), m)) return false;

    InstalledAppRecord rec;
    if (parse_manifest_file(m, rec) && !rec.icon_file.empty()) {
        const std::filesystem::path ic(rec.icon_file);
        // Only remove icons owned by our app-installer cache dir; never touch system icons.
        if (is_direct_child_under(deb_icons_dir(), ic)) {
            ::unlink(ic.c_str());
        }
    }
    return ::unlink(m.c_str()) == 0;
}

void UserAppStore::enrich_deb_record(InstalledAppRecord& rec,
                                     const std::vector<std::filesystem::path>& extra_data_roots) {
    if (rec.kind != "deb" || rec.deb_package.empty()) return;
    std::error_code ec;
    const bool needs_name = (rec.name.empty() || rec.name == rec.deb_package);
    const bool needs_icon = (rec.icon_file.empty() || !std::filesystem::exists(rec.icon_file, ec));
    if (!needs_name && !needs_icon) return;

    auto find_system_icon = [](const std::string& icon_name,
                               const std::vector<std::filesystem::path>& roots) -> std::string {
        if (icon_name.empty()) return {};
        if (icon_name.front() == '/') {
            std::error_code fec;
            return std::filesystem::is_regular_file(icon_name, fec) ? icon_name : std::string{};
        }
        static constexpr const char* kSizes[] = {"256x256", "512x512", "128x128", "scalable", "64x64", "48x48"};
        static constexpr const char* kExts[] = {".png", ".svg", ""};
        for (const auto& root : roots) {
            for (const char* sz : kSizes) {
                for (const char* ext : kExts) {
                    const auto cand = root / "icons" / "hicolor" / sz / "apps" / (icon_name + ext);
                    std::error_code fec;
                    if (std::filesystem::is_regular_file(cand, fec)) return cand.string();
                }
            }
            for (const char* ext : kExts) {
                const auto cand = root / "pixmaps" / (icon_name + ext);
                std::error_code fec;
                if (std::filesystem::is_regular_file(cand, fec)) return cand.string();
            }
        }
        return {};
    };

    std::vector<std::filesystem::path> roots = extra_data_roots;
    std::vector<std::filesystem::path> desktop_files;
    if (roots.empty()) {
        roots.emplace_back("/usr/share");
        roots.emplace_back("/usr/local/share");
        if (std::filesystem::exists("/usr/bin/dpkg-query", ec)) {
            const auto qr = run_argv({"/usr/bin/dpkg-query", "-L", rec.deb_package}, nullptr, 256u * 1024u);
            if (qr.started && qr.exit_code == 0) {
                std::istringstream iss(qr.stdout_data);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.rfind("/usr/share/applications/", 0) == 0 && line.ends_with(".desktop")) {
                        desktop_files.emplace_back(line);
                    }
                }
            }
        }
    } else {
        for (const auto& root : roots) {
            const auto ad = root / "applications";
            if (!std::filesystem::is_directory(ad, ec)) continue;
            for (const auto& e : std::filesystem::directory_iterator(ad, ec)) {
                if (!ec && e.is_regular_file(ec) && e.path().extension() == ".desktop") {
                    desktop_files.push_back(e.path());
                }
            }
        }
    }

    int best_score = -1000;
    std::string best_name, best_icon_hint, best_desk;
    for (const auto& df : desktop_files) {
        std::ifstream ifs(df, std::ios::binary);
        if (!ifs.is_open()) continue;
        std::stringstream ss;
        ss << ifs.rdbuf();
        std::string nm, cm, ic, ex;
        int sc = 0;
        if (AppPackageInspector::is_main_app_desktop(
                ss.str(), df.filename().string(), nm, cm, ic, ex, sc, rec.deb_package)) {
            if (sc > best_score) {
                best_score = sc;
                best_name = nm;
                best_icon_hint = ic;
                best_desk = df.string();
            }
        }
    }
    if (needs_name && !best_name.empty()) rec.name = best_name;
    if (rec.desktop_file.empty() && !best_desk.empty()) rec.desktop_file = best_desk;
    if (needs_icon) {
        const std::string resolved = find_system_icon(
            best_icon_hint.empty() ? rec.deb_package : best_icon_hint, roots);
        if (!resolved.empty()) rec.icon_file = resolved;
    }
}

std::vector<InstalledAppRecord> UserAppStore::list_installed() {
    std::vector<InstalledAppRecord> out;
    const auto dir = manifests_dir();
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        return out;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != ".json") continue;
        InstalledAppRecord rec;
        if (parse_manifest_file(entry.path(), rec)) {
            if (rec.kind == "deb") {
                enrich_deb_record(rec);
            }
            out.push_back(std::move(rec));
        }
    }
    std::sort(out.begin(), out.end(), [](const InstalledAppRecord& a, const InstalledAppRecord& b) {
        return a.installed_at_epoch > b.installed_at_epoch;
    });
    return out;
}

bool UserAppStore::find_by_id_or_desktop(const std::string& id_or_desktop, InstalledAppRecord& out_record) {
    if (id_or_desktop.empty()) return false;
    std::string needle = id_or_desktop;
    if (needle.size() > 8 && needle.substr(needle.size() - 8) == ".desktop") {
        needle = needle.substr(0, needle.size() - 8);
    }
    if (needle.rfind("tinexus-user-", 0) == 0) {
        needle = needle.substr(std::string("tinexus-user-").size());
    }
    for (const auto& rec : list_installed()) {
        if (rec.app_id == id_or_desktop || rec.app_id == needle ||
            std::filesystem::path(rec.desktop_file).filename().string() == id_or_desktop) {
            out_record = rec;
            return true;
        }
    }
    return false;
}

bool UserAppStore::can_uninstall(const std::string& id_or_desktop) {
    InstalledAppRecord rec;
    return find_by_id_or_desktop(id_or_desktop, rec);
}

UninstallResult UserAppStore::uninstall_user_app(const std::string& app_id) {
    UninstallResult out;
    InstalledAppRecord rec;
    if (!find_by_id_or_desktop(app_id, rec)) {
        out.error = "This app was not installed by Tinexus App Installer and cannot be uninstalled here.";
        return out;
    }
    if (rec.kind == "deb") {
        out.error = "System .deb packages must be removed through PackageKit.";
        return out;
    }

    std::error_code ec;
    // Remove strictly verified paths under our owned XDG directories.
    if (!rec.desktop_file.empty()) {
        const std::filesystem::path df(rec.desktop_file);
        if (is_direct_child_under(desktop_dir(), df) &&
            df.filename().string().rfind("tinexus-user-", 0) == 0) {
            ::unlink(df.c_str());
        }
    }
    if (!rec.icon_file.empty()) {
        const std::filesystem::path ic(rec.icon_file);
        if (is_nested_under(icons_root(), ic) &&
            ic.filename().string().rfind("tinexus-user-", 0) == 0) {
            ::unlink(ic.c_str());
        }
    }
    if (!rec.app_dir.empty()) {
        const std::filesystem::path ad(rec.app_dir);
        if (is_direct_child_under(apps_root(), ad)) {
            std::filesystem::remove_all(ad, ec);
        }
    }
    remove_manifest_only(rec.app_id);
    out.ok = true;
    return out;
}

namespace {

std::string to_lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string trim_copy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string strip_deb_arch(const std::string& pkg) {
    const auto colon = pkg.find(':');
    return (colon == std::string::npos) ? pkg : pkg.substr(0, colon);
}

bool starts_with_any(const std::string& s, std::initializer_list<const char*> prefixes) {
    for (const char* p : prefixes) {
        const size_t len = std::strlen(p);
        if (s.size() >= len && s.compare(0, len, p) == 0) return true;
    }
    return false;
}

std::string desktop_value(const std::string& content, const std::string& key) {
    std::istringstream iss(content);
    std::string line;
    bool in_entry = false;
    const std::string prefix = key + "=";
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim_copy(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.front() == '[') {
            in_entry = (t == "[Desktop Entry]");
            continue;
        }
        if (in_entry && t.rfind(prefix, 0) == 0) {
            return trim_copy(t.substr(prefix.size()));
        }
    }
    return {};
}

bool executable_exists_in_path(const std::string& bin) {
    if (bin.empty()) return false;
    std::error_code ec;
    if (bin.find('/') != std::string::npos) {
        return std::filesystem::is_regular_file(bin, ec) && ::access(bin.c_str(), X_OK) == 0;
    }
    const char* path_env = std::getenv("PATH");
    if (!path_env || !*path_env) path_env = "/usr/local/bin:/usr/bin:/bin";
    std::istringstream iss(path_env);
    std::string dir;
    while (std::getline(iss, dir, ':')) {
        if (dir.empty()) continue;
        const std::filesystem::path cand = std::filesystem::path(dir) / bin;
        if (std::filesystem::is_regular_file(cand, ec) && ::access(cand.c_str(), X_OK) == 0) {
            return true;
        }
    }
    return false;
}

std::string resolve_icon_across_roots(const std::string& icon_name,
                                      const std::vector<std::filesystem::path>& roots) {
    if (icon_name.empty()) return {};
    if (icon_name.front() == '/') {
        std::error_code fec;
        return std::filesystem::is_regular_file(icon_name, fec) ? icon_name : std::string{};
    }
    static constexpr const char* kSizes[] = {"256x256", "512x512", "128x128", "scalable", "64x64", "48x48", "32x32"};
    static constexpr const char* kExts[] = {".png", ".svg", ""};
    for (const auto& root : roots) {
        for (const char* sz : kSizes) {
            for (const char* ext : kExts) {
                const auto cand = root / "icons" / "hicolor" / sz / "apps" / (icon_name + ext);
                std::error_code fec;
                if (std::filesystem::is_regular_file(cand, fec)) return cand.string();
            }
        }
        for (const char* ext : kExts) {
            const auto cand = root / "pixmaps" / (icon_name + ext);
            std::error_code fec;
            if (std::filesystem::is_regular_file(cand, fec)) return cand.string();
        }
    }
    return {};
}

DebPackageMeta parse_dpkg_meta_line(const std::string& line) {
    DebPackageMeta meta;
    std::vector<std::string> parts;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, '|')) {
        parts.push_back(trim_copy(field));
    }
    while (parts.size() < 8) parts.emplace_back();
    // Format: Package|Status|Essential|Protected|Priority|Section|Source|Version
    meta.status = parts[1];
    meta.installed = (meta.status.find("installed") != std::string::npos);
    meta.essential = (to_lower_copy(parts[2]) == "yes");
    meta.is_protected_flag = (to_lower_copy(parts[3]) == "yes");
    meta.priority = to_lower_copy(parts[4]);
    meta.section = to_lower_copy(parts[5]);
    meta.source = to_lower_copy(parts[6]);
    meta.version = parts[7];
    return meta;
}

bool valid_deb_package_name(const std::string& pkg) {
    if (pkg.empty() || pkg.size() > 160) return false;
    if (pkg.front() == '-' || pkg.front() == '.') return false;
    for (char c : pkg) {
        const auto ch = static_cast<unsigned char>(c);
        if (!(std::isalnum(ch) || ch == '-' || ch == '+' || ch == '.' || ch == ':')) {
            return false;
        }
    }
    return true;
}

} // namespace

ProtectionVerdict UserAppStore::evaluate_package_protection(const std::string& pkg_name,
                                                            const DebPackageMeta& meta) {
    const std::string base = to_lower_copy(strip_deb_arch(pkg_name));
    const std::string src = to_lower_copy(strip_deb_arch(meta.source));

    if (!valid_deb_package_name(pkg_name)) {
        return {true, "Invalid package name"};
    }
    if (!meta.installed) {
        return {true, "Package is not currently installed"};
    }
    if (base == "tinexus" || starts_with_any(base, {"tinexus-"}) ||
        src == "tinexus" || starts_with_any(src, {"tinexus-"})) {
        return {true, "Tinexus platform package"};
    }
    if (meta.essential) {
        return {true, "Essential system package"};
    }
    if (meta.is_protected_flag) {
        return {true, "Protected system package"};
    }
    if (meta.priority == "required" || meta.priority == "important") {
        return {true, "Core system package (priority: " + meta.priority + ")"};
    }

    // Check section (strip component prefix such as "main/" or "universe/").
    std::string sec = to_lower_copy(meta.section);
    if (const auto slash = sec.rfind('/'); slash != std::string::npos) {
        sec = sec.substr(slash + 1);
    }
    static constexpr const char* kProtectedSections[] = {
        "admin", "base", "kernel", "metapackages", "oldlibs", "libs", "introspection", "tasks"
    };
    for (const char* ps : kProtectedSections) {
        if (sec == ps) {
            return {true, "System package (section: " + sec + ")"};
        }
    }

    static constexpr const char* kProtectedExact[] = {
        "xdg-desktop-portal", "xdg-desktop-portal-gtk", "xdg-desktop-portal-wlr",
        "xdg-utils", "desktop-file-utils", "shared-mime-info", "fontconfig",
        "hicolor-icon-theme", "adwaita-icon-theme", "console-setup",
        "keyboard-configuration", "locales", "sudo", "bash", "dash", "coreutils",
        "login", "passwd", "pam", "shadow", "util-linux", "findutils", "procps",
        "tzdata", "ca-certificates", "gnupg", "gpgv", "openssl", "dbus",
        "network-manager", "bluez", "polkitd", "pkexec", "packagekit", "apt", "dpkg",
        "calamares", "sddm", "plymouth", "systemd", "udev", "foot"
    };
    for (const char* exact : kProtectedExact) {
        if (base == exact || src == exact) {
            return {true, "Protected desktop or system package"};
        }
    }

    if (starts_with_any(base, {
            "linux-", "grub", "systemd", "udev", "initramfs-", "dracut",
            "plymouth", "sddm", "wayland", "wlroots", "xwayland", "xserver-",
            "mesa", "libqt6", "qt6-", "pipewire", "wireplumber", "polkit",
            "dbus", "network-manager", "bluez", "openssh", "apt-", "dpkg-",
            "packagekit", "calamares", "ubuntu-", "base-", "libc", "libglib",
            "libgtk", "iproute", "netplan", "firmware-", "intel-microcode",
            "amd64-microcode", "libpam"
        })) {
        return {true, "Protected desktop or system package"};
    }

    return {false, {}};
}

DebPackageMeta UserAppStore::query_deb_package_meta(const std::string& pkg_name) {
    DebPackageMeta meta;
    if (!valid_deb_package_name(pkg_name)) return meta;
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/dpkg-query", ec)) return meta;
    const auto r = run_argv({
        "/usr/bin/dpkg-query", "-W",
        "-f=${Package}|${Status}|${Essential}|${Protected}|${Priority}|${Section}|${Source}|${Version}\\n",
        pkg_name
    }, nullptr, 64u * 1024u);
    if (!r.started || r.exit_code != 0) return meta;
    std::istringstream iss(r.stdout_data);
    std::string line;
    if (std::getline(iss, line)) {
        meta = parse_dpkg_meta_line(line);
    }
    return meta;
}

ProtectionVerdict UserAppStore::check_deb_protected(const std::string& pkg_name) {
    const DebPackageMeta meta = query_deb_package_meta(pkg_name);
    return evaluate_package_protection(pkg_name, meta);
}

ProtectionVerdict UserAppStore::evaluate_deb_install_protection(const std::string& pkg_name,
                                                                const DebPackageMeta& installed_meta) {
    // For installs, block protected names/prefixes EVEN IF the package is not currently installed.
    DebPackageMeta check_meta = installed_meta;
    check_meta.installed = true;
    const auto v = evaluate_package_protection(pkg_name, check_meta);
    if (v.is_protected) {
        return {true, "Cannot install protected package '" + pkg_name + "': " + v.reason + ". System updates must use the system updater."};
    }
    return {false, {}};
}

ProtectionVerdict UserAppStore::evaluate_deb_dependency_protection(const std::string& pkg_name,
                                                                   const DebPackageMeta& meta,
                                                                   bool is_upgrade) {
    const std::string base = to_lower_copy(strip_deb_arch(pkg_name));
    const std::string src = to_lower_copy(strip_deb_arch(meta.source));
    if (!valid_deb_package_name(pkg_name)) {
        return {true, "Invalid dependency package name"};
    }
    // Never allow a third-party .deb to install or upgrade Tinexus, essential, or protected packages.
    if (base == "tinexus" || starts_with_any(base, {"tinexus-"}) ||
        src == "tinexus" || starts_with_any(src, {"tinexus-"})) {
        return {true, "Would modify Tinexus platform package '" + pkg_name + "'"};
    }
    if (meta.essential) {
        return {true, "Would modify essential system package '" + pkg_name + "'"};
    }
    if (meta.is_protected_flag) {
        return {true, "Would modify protected system package '" + pkg_name + "'"};
    }
    if (!is_upgrade) {
        // Normal newly-installed dependencies (e.g. xdg-utils, lib* shared libraries) are allowed.
        return {false, {}};
    }
    // For upgrading already-installed dependencies, block critical OS core while allowing
    // regular shared libraries (Section: libs) and desktop helper tools (e.g. xdg-utils, libgtk*, libqt6*).
    if (meta.priority == "required") {
        return {true, "Would upgrade required core system package '" + pkg_name + "'"};
    }
    static constexpr const char* kCoreDepExact[] = {
        "sudo", "bash", "dash", "coreutils", "login", "passwd", "pam", "shadow",
        "util-linux", "dbus", "polkitd", "pkexec", "packagekit", "apt", "dpkg",
        "calamares", "sddm", "plymouth", "systemd", "udev"
    };
    for (const char* exact : kCoreDepExact) {
        if (base == exact || src == exact) {
            return {true, "Would upgrade core OS package '" + pkg_name + "'"};
        }
    }
    if (starts_with_any(base, {
            "linux-", "grub", "systemd", "udev", "initramfs-", "dracut",
            "plymouth", "sddm", "wayland", "wlroots", "xwayland",
            "apt-", "dpkg-", "packagekit", "calamares", "openssh",
            "polkit", "dbus", "libc6", "libpam"
        })) {
        return {true, "Would upgrade core OS package '" + pkg_name + "'"};
    }
    return {false, {}};
}

bool UserAppStore::check_deb_already_installed(const std::string& pkg_name,
                                               const std::string& deb_version,
                                               std::string& out_installed_version) {
    out_installed_version.clear();
    if (!valid_deb_package_name(pkg_name) || deb_version.empty()) return false;
    const DebPackageMeta meta = query_deb_package_meta(pkg_name);
    if (!meta.installed || meta.version.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/dpkg", ec)) return false;
    const auto r = run_argv({
        "/usr/bin/dpkg", "--compare-versions", deb_version, "eq", meta.version
    }, nullptr, 16u * 1024u);
    if (r.started && r.exit_code == 0) {
        out_installed_version = meta.version;
        return true;
    }
    return false;
}

ProtectionVerdict UserAppStore::check_deb_install_protected(const std::string& pkg_name) {
    const DebPackageMeta meta = query_deb_package_meta(pkg_name);
    return evaluate_deb_install_protection(pkg_name, meta);
}

namespace {

std::vector<std::string> normalize_pkg_set_sorted(const std::vector<std::string>& in) {
    std::set<std::string> s;
    for (const auto& p : in) {
        s.insert(to_lower_copy(strip_deb_arch(p)));
    }
    return std::vector<std::string>(s.begin(), s.end());
}

std::string join_pkgs(const std::vector<std::string>& pkgs) {
    std::ostringstream oss;
    for (size_t i = 0; i < pkgs.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << pkgs[i];
    }
    return oss.str();
}

void push_unique_pkg(std::vector<std::string>& vec, const std::string& pkg) {
    const std::string norm = to_lower_copy(strip_deb_arch(pkg));
    for (const auto& existing : vec) {
        if (to_lower_copy(strip_deb_arch(existing)) == norm) return;
    }
    vec.push_back(strip_deb_arch(pkg));
}

bool dpkg_ver_lt(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/dpkg", ec)) return false;
    const auto r = run_argv({"/usr/bin/dpkg", "--compare-versions", a, "lt", b}, nullptr, 16u * 1024u);
    return r.started && r.exit_code == 0;
}

} // namespace

InstallPlanResult UserAppStore::parse_apt_install_simulation_output(const std::string& target_pkg,
                                                                    int exit_code,
                                                                    const std::string& stdout_data,
                                                                    const std::string& stderr_data) {
    InstallPlanResult res;
    if (exit_code != 0) {
        const std::string msg = trim_copy(stderr_data.empty() ? stdout_data : stderr_data);
        const std::string low = to_lower_copy(msg);
        const bool looks_offline =
            low.find("temporary failure resolving") != std::string::npos ||
            low.find("could not resolve") != std::string::npos ||
            low.find("failed to fetch") != std::string::npos ||
            low.find("could not connect") != std::string::npos ||
            low.find("unable to connect") != std::string::npos ||
            low.find("network is unreachable") != std::string::npos ||
            low.find("no route to host") != std::string::npos ||
            low.find("connection timed out") != std::string::npos ||
            low.find("connection refused") != std::string::npos;
        res.parse_error = true;
        res.refused = true;
        if (looks_offline) {
            res.reason = "No connection to the server. Check your internet connection and try again.";
        } else {
            res.reason = msg.empty() ? "Package install simulation failed." : ("Install simulation failed: " + msg);
        }
        return res;
    }

    // Track packages listed under "The following packages will be DOWNGRADED:" (C locale).
    std::set<std::string> downgraded_section;
    bool in_downgrade_list = false;
    {
        std::istringstream iss(stdout_data);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find("will be DOWNGRADED:") != std::string::npos) {
                in_downgrade_list = true;
                continue;
            }
            if (in_downgrade_list) {
                if (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) {
                    std::istringstream ls(line);
                    std::string tok;
                    while (ls >> tok) downgraded_section.insert(to_lower_copy(strip_deb_arch(tok)));
                } else {
                    in_downgrade_list = false;
                }
            }
        }
    }

    std::istringstream iss(stdout_data);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("Remv ", 0) == 0) {
            std::istringstream ls(line.substr(5));
            std::string pkg;
            if (ls >> pkg) push_unique_pkg(res.to_remove, pkg);
        } else if (line.rfind("Inst ", 0) == 0) {
            std::istringstream ls(line.substr(5));
            std::string pkg;
            if (!(ls >> pkg)) continue;
            const std::string rest = line.substr(5 + pkg.size());
            std::string old_ver;
            std::string new_ver;
            const auto par_open = rest.find('(');
            const auto br_open = rest.find('[');
            const auto br_close = (br_open != std::string::npos) ? rest.find(']', br_open + 1) : std::string::npos;
            // Only treat [...] as [old_ver] when it appears BEFORE '(' (not [all]/[amd64] inside (...)).
            if (br_open != std::string::npos && br_close != std::string::npos &&
                (par_open == std::string::npos || br_open < par_open)) {
                old_ver = trim_copy(rest.substr(br_open + 1, br_close - br_open - 1));
            }
            if (par_open != std::string::npos) {
                std::istringstream vs(rest.substr(par_open + 1));
                vs >> new_ver;
            }
            const std::string norm = to_lower_copy(strip_deb_arch(pkg));
            const bool is_downgrade =
                (downgraded_section.count(norm) > 0) ||
                (!old_ver.empty() && !new_ver.empty() && dpkg_ver_lt(new_ver, old_ver));
            if (is_downgrade) {
                push_unique_pkg(res.to_downgrade, pkg);
            } else if (!old_ver.empty()) {
                push_unique_pkg(res.to_upgrade, pkg);
            } else {
                push_unique_pkg(res.to_install, pkg);
            }
        }
    }

    if (res.to_install.empty() && res.to_upgrade.empty() &&
        res.to_remove.empty() && res.to_downgrade.empty()) {
        res.parse_error = true;
        res.refused = true;
        res.reason = "Could not determine install plan for '" + target_pkg + "' (simulation output was empty or package is already at this version).";
        return res;
    }

    if (!res.to_remove.empty()) {
        res.refused = true;
        res.reason = "Refused: installing this package would remove: " + join_pkgs(res.to_remove) + ".";
        return res;
    }
    if (!res.to_downgrade.empty()) {
        res.refused = true;
        res.reason = "Refused: installing this package would downgrade: " + join_pkgs(res.to_downgrade) + ".";
        return res;
    }

    res.ok = true;
    return res;
}

InstallPlanResult UserAppStore::simulate_deb_install_apt(const std::filesystem::path& deb_path,
                                                         const std::string& target_pkg) {
    InstallPlanResult res;
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/apt-get", ec)) {
        res.parse_error = true;
        res.refused = true;
        res.reason = "apt-get is unavailable to simulate installation safely.";
        return res;
    }
    const auto r = run_argv({
        "/usr/bin/apt-get", "-s", "--no-auto-remove",
        "-o", "APT::Get::Show-User-Simulation-Note=false",
        "install", "--", deb_path.string()
    }, nullptr, 512u * 1024u);
    if (!r.started) {
        res.parse_error = true;
        res.refused = true;
        res.reason = "Failed to start apt-get install simulation.";
        return res;
    }
    return parse_apt_install_simulation_output(target_pkg, r.exit_code, r.stdout_data, r.stderr_data);
}

InstallPlanResult UserAppStore::verify_and_merge_install_plans(
    const std::string& target_pkg,
    const InstallPlanResult& apt_plan,
    const InstallPlanResult& pk_plan,
    const std::function<ProtectionVerdict(const std::string&)>& prot_checker,
    const std::function<ProtectionVerdict(const std::string&, bool)>& dep_prot_checker) {
    InstallPlanResult out;
    auto check_prot = [&](const std::string& pkg) -> ProtectionVerdict {
        return prot_checker ? prot_checker(pkg) : check_deb_install_protected(pkg);
    };
    auto check_dep_prot = [&](const std::string& pkg, bool is_upgrade) -> ProtectionVerdict {
        if (dep_prot_checker) return dep_prot_checker(pkg, is_upgrade);
        const DebPackageMeta m = query_deb_package_meta(pkg);
        return evaluate_deb_dependency_protection(pkg, m, is_upgrade);
    };
    const std::string target_base = to_lower_copy(strip_deb_arch(target_pkg));

    // Merge unique lists for display even when refusing.
    for (const auto& p : apt_plan.to_install) push_unique_pkg(out.to_install, p);
    for (const auto& p : pk_plan.to_install) push_unique_pkg(out.to_install, p);
    for (const auto& p : apt_plan.to_upgrade) push_unique_pkg(out.to_upgrade, p);
    for (const auto& p : pk_plan.to_upgrade) push_unique_pkg(out.to_upgrade, p);
    for (const auto& p : apt_plan.to_remove) push_unique_pkg(out.to_remove, p);
    for (const auto& p : pk_plan.to_remove) push_unique_pkg(out.to_remove, p);
    for (const auto& p : apt_plan.to_downgrade) push_unique_pkg(out.to_downgrade, p);
    for (const auto& p : pk_plan.to_downgrade) push_unique_pkg(out.to_downgrade, p);

    // 1. Refuse protected target package immediately.
    if (const auto pv = check_prot(target_pkg); pv.is_protected) {
        out.refused = true;
        out.reason = pv.reason.empty() ? ("Cannot install protected package '" + target_pkg + "'.") : pv.reason;
        return out;
    }

    // 2. Refuse if either engine failed / could not be parsed.
    if (apt_plan.parse_error) {
        out.parse_error = true;
        out.refused = true;
        out.reason = apt_plan.reason.empty() ? "apt-get simulation failed." : apt_plan.reason;
        return out;
    }
    if (pk_plan.parse_error) {
        out.parse_error = true;
        out.refused = true;
        out.reason = pk_plan.reason.empty() ? "PackageKit simulation failed." : pk_plan.reason;
        return out;
    }

    // 3. Refuse ANY removal or downgrade reported by either engine.
    if (!out.to_remove.empty()) {
        out.refused = true;
        out.reason = "Refused: installing this package would remove: " + join_pkgs(out.to_remove) + ".";
        return out;
    }
    if (!out.to_downgrade.empty()) {
        out.refused = true;
        out.reason = "Refused: installing this package would downgrade: " + join_pkgs(out.to_downgrade) + ".";
        return out;
    }

    // 4. Both engines must agree on install, upgrade, remove, and downgrade sets.
    if (normalize_pkg_set_sorted(apt_plan.to_install) != normalize_pkg_set_sorted(pk_plan.to_install) ||
        normalize_pkg_set_sorted(apt_plan.to_upgrade) != normalize_pkg_set_sorted(pk_plan.to_upgrade) ||
        normalize_pkg_set_sorted(apt_plan.to_remove) != normalize_pkg_set_sorted(pk_plan.to_remove) ||
        normalize_pkg_set_sorted(apt_plan.to_downgrade) != normalize_pkg_set_sorted(pk_plan.to_downgrade)) {
        out.refused = true;
        out.reason = "Refused: apt-get and PackageKit simulations disagree on the install plan.";
        return out;
    }

    // 5. Refuse if target or ANY dependency violates protection (dependencies allow normal libs/xdg-utils).
    for (const auto& p : out.to_upgrade) {
        const bool is_target = (to_lower_copy(strip_deb_arch(p)) == target_base);
        const auto pv = is_target ? check_prot(p) : check_dep_prot(p, true);
        if (pv.is_protected) {
            out.refused = true;
            out.reason = pv.reason.empty() ? ("Refused: would modify protected package '" + p + "'.") : pv.reason;
            return out;
        }
    }
    for (const auto& p : out.to_install) {
        const bool is_target = (to_lower_copy(strip_deb_arch(p)) == target_base);
        const auto pv = is_target ? check_prot(p) : check_dep_prot(p, false);
        if (pv.is_protected) {
            out.refused = true;
            out.reason = pv.reason.empty() ? ("Refused: would install protected package '" + p + "'.") : pv.reason;
            return out;
        }
    }

    out.ok = true;
    out.reason = "Verified by both apt-get and PackageKit: no packages will be removed or downgraded.";
    return out;
}

RemovalSimulationResult UserAppStore::parse_apt_simulation_output(const std::string& target_pkg,
                                                                    int exit_code,
                                                                    const std::string& stdout_data,
                                                                    const std::string& stderr_data) {
    RemovalSimulationResult res;
    if (exit_code != 0) {
        const std::string msg = trim_copy(stderr_data.empty() ? stdout_data : stderr_data);
        res.reason = msg.empty() ? "Package removal simulation failed." : ("Simulation failed: " + msg);
        return res;
    }

    const std::string target_base = to_lower_copy(strip_deb_arch(target_pkg));
    std::istringstream iss(stdout_data);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("Remv ", 0) == 0) {
            std::istringstream ls(line.substr(5));
            std::string pkg;
            if (ls >> pkg) {
                res.would_remove.push_back(pkg);
            }
        } else if (line.rfind("Inst ", 0) == 0) {
            std::istringstream ls(line.substr(5));
            std::string pkg;
            if (ls >> pkg) {
                res.would_install.push_back(pkg);
            }
        }
    }

    if (res.would_remove.empty()) {
        res.reason = "Simulation did not find '" + target_pkg + "' as an installed package to remove.";
        return res;
    }

    std::vector<std::string> extras;
    for (const auto& p : res.would_remove) {
        if (to_lower_copy(strip_deb_arch(p)) != target_base) {
            extras.push_back(p);
        }
    }
    if (!extras.empty() || !res.would_install.empty()) {
        res.refused_extra = true;
        std::ostringstream oss;
        oss << "Refused: removing " << target_pkg << " would also affect other packages";
        if (!extras.empty()) {
            oss << " (remove: ";
            for (size_t i = 0; i < extras.size(); ++i) {
                if (i > 0) oss << ", ";
                oss << extras[i];
            }
            oss << ")";
        }
        if (!res.would_install.empty()) {
            oss << " (install: ";
            for (size_t i = 0; i < res.would_install.size(); ++i) {
                if (i > 0) oss << ", ";
                oss << res.would_install[i];
            }
            oss << ")";
        }
        oss << ".";
        res.reason = oss.str();
        return res;
    }

    res.ok = true;
    return res;
}

RemovalSimulationResult UserAppStore::simulate_deb_removal(const std::string& pkg_name) {
    RemovalSimulationResult res;
    if (!valid_deb_package_name(pkg_name)) {
        res.reason = "Invalid package name.";
        return res;
    }
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/apt-get", ec)) {
        res.reason = "apt-get is unavailable to simulate removal safely.";
        return res;
    }
    const auto r = run_argv({
        "/usr/bin/apt-get", "-s", "--no-auto-remove",
        "-o", "APT::Get::Show-User-Simulation-Note=false",
        "remove", "--", pkg_name
    }, nullptr, 256u * 1024u);
    if (!r.started) {
        res.reason = "Failed to start removal simulation.";
        return res;
    }
    return parse_apt_simulation_output(pkg_name, r.exit_code, r.stdout_data, r.stderr_data);
}

std::vector<std::string> UserAppStore::parse_desktop_exec_argv(const std::string& exec_line) {
    std::vector<std::string> raw;
    std::string cur;
    bool in_double = false;
    bool in_single = false;
    bool started = false;
    for (size_t i = 0; i < exec_line.size(); ++i) {
        const char c = exec_line[i];
        if (in_double) {
            if (c == '\\' && i + 1 < exec_line.size()) {
                cur.push_back(exec_line[++i]);
            } else if (c == '"') {
                in_double = false;
            } else {
                cur.push_back(c);
            }
        } else if (in_single) {
            if (c == '\'') {
                in_single = false;
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '\\' && i + 1 < exec_line.size()) {
                started = true;
                cur.push_back(exec_line[++i]);
            } else if (c == '"') {
                started = true;
                in_double = true;
            } else if (c == '\'') {
                started = true;
                in_single = true;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                if (started) {
                    raw.push_back(std::move(cur));
                    cur.clear();
                    started = false;
                }
            } else {
                started = true;
                cur.push_back(c);
            }
        }
    }
    if (started) raw.push_back(std::move(cur));

    std::vector<std::string> out;
    for (size_t i = 0; i < raw.size(); ++i) {
        const std::string& tok = raw[i];
        // Strip Freedesktop field codes (%f, %F, %u, %U, %d, %D, %n, %N, %i, %c, %k, %v, %m).
        if (tok.size() == 2 && tok[0] == '%' && tok[1] != '%') {
            continue;
        }
        std::string unesc;
        for (size_t j = 0; j < tok.size(); ++j) {
            if (tok[j] == '%' && j + 1 < tok.size() && tok[j + 1] == '%') {
                unesc.push_back('%');
                ++j;
            } else {
                unesc.push_back(tok[j]);
            }
        }
        if (!unesc.empty()) out.push_back(std::move(unesc));
    }
    return out;
}

std::vector<OtherAppRecord> UserAppStore::list_other_installed_apps(
    const std::vector<InstalledAppRecord>& installer_apps,
    const std::vector<std::filesystem::path>& extra_data_roots,
    const std::function<std::string(const std::string& desktop_path)>& deb_owner_override,
    const std::function<DebPackageMeta(const std::string& pkg)>& meta_override) {
    std::vector<OtherAppRecord> out;
    std::set<std::string> managed_ids;
    std::set<std::string> managed_desktop_names;
    std::set<std::string> managed_desktop_paths;
    std::set<std::string> managed_deb_pkgs;

    for (const auto& rec : installer_apps) {
        managed_ids.insert(rec.app_id);
        if (!rec.deb_package.empty()) managed_deb_pkgs.insert(to_lower_copy(strip_deb_arch(rec.deb_package)));
        if (!rec.desktop_file.empty()) {
            const std::filesystem::path dp(rec.desktop_file);
            managed_desktop_paths.insert(dp.string());
            managed_desktop_names.insert(dp.filename().string());
        }
    }

    std::vector<std::filesystem::path> roots;
    if (!extra_data_roots.empty()) {
        roots = extra_data_roots;
    } else {
        if (const auto dh = data_home(); !dh.empty()) {
            roots.push_back(dh);
        }
        const char* xdg_dirs = std::getenv("XDG_DATA_DIRS");
        if (xdg_dirs && *xdg_dirs) {
            std::istringstream iss(xdg_dirs);
            std::string d;
            while (std::getline(iss, d, ':')) {
                if (!d.empty()) roots.emplace_back(d);
            }
        } else {
            roots.emplace_back("/usr/local/share");
            roots.emplace_back("/usr/share");
        }
    }

    // Precedence: earlier roots (user) override later roots (system) by desktop filename.
    std::set<std::string> seen_desktop_ids;
    std::vector<OtherAppRecord> candidates;
    std::vector<std::string> system_desktop_paths;
    std::error_code ec;

    for (const auto& root : roots) {
        const auto ad = root / "applications";
        if (!std::filesystem::is_directory(ad, ec)) continue;
        for (const auto& entry : std::filesystem::directory_iterator(ad, ec)) {
            if (ec || !entry.is_regular_file(ec)) continue;
            if (entry.path().extension() != ".desktop") continue;
            const std::string desk_id = entry.path().filename().string();
            if (!seen_desktop_ids.insert(desk_id).second) continue;
            if (managed_desktop_names.count(desk_id) > 0 ||
                managed_desktop_paths.count(entry.path().string()) > 0) {
                continue;
            }

            std::ifstream ifs(entry.path(), std::ios::binary);
            if (!ifs.is_open()) continue;
            std::stringstream ss;
            ss << ifs.rdbuf();
            const std::string content = ss.str();

            const std::string installer_tag = desktop_value(content, "X-Tinexus-Installer-Id");
            if (!installer_tag.empty() && managed_ids.count(installer_tag) > 0) continue;

            // Respect OnlyShowIn / NotShowIn for Tinexus.
            const std::string not_show = to_lower_copy(desktop_value(content, "NotShowIn"));
            if (not_show.find("tinexus") != std::string::npos) continue;
            const std::string only_show = to_lower_copy(desktop_value(content, "OnlyShowIn"));
            if (!only_show.empty() && only_show.find("tinexus") == std::string::npos) continue;

            std::string nm, cm, ic, ex;
            int sc = 0;
            if (!AppPackageInspector::is_main_app_desktop(content, desk_id, nm, cm, ic, ex, sc)) {
                continue;
            }
            const std::string try_exec = desktop_value(content, "TryExec");
            if (!try_exec.empty() && !executable_exists_in_path(try_exec)) {
                continue;
            }
            const auto argv = parse_desktop_exec_argv(ex);
            if (argv.empty() || !executable_exists_in_path(argv.front())) {
                continue;
            }

            OtherAppRecord rec;
            rec.desktop_id = desk_id;
            rec.desktop_file = entry.path().string();
            rec.name = nm.empty() ? desk_id : nm;
            rec.exec_cmd = ex;
            rec.can_open = true;
            rec.icon_file = resolve_icon_across_roots(ic, roots);
            rec.source_kind = "manual";
            if (deb_owner_override || rec.desktop_file.rfind("/usr/share/applications/", 0) == 0) {
                system_desktop_paths.push_back(rec.desktop_file);
            }
            candidates.push_back(std::move(rec));
        }
    }

    // Batch-resolve owning .deb packages (single dpkg-query -S call).
    std::map<std::string, std::string> owner_map;
    if (deb_owner_override) {
        for (const auto& p : system_desktop_paths) {
            const std::string own = trim_copy(deb_owner_override(p));
            if (!own.empty()) owner_map[p] = own;
        }
    } else if (!system_desktop_paths.empty() && std::filesystem::exists("/usr/bin/dpkg-query", ec)) {
        std::vector<std::string> args = {"/usr/bin/dpkg-query", "-S"};
        for (const auto& p : system_desktop_paths) args.push_back(p);
        const auto qr = run_argv(args, nullptr, 512u * 1024u);
        // dpkg-query -S exits non-zero if some paths are unowned, while still printing matches.
        if (qr.started && !qr.stdout_data.empty()) {
            std::istringstream iss(qr.stdout_data);
            std::string line;
            while (std::getline(iss, line)) {
                const auto sep = line.find(": ");
                if (sep == std::string::npos) continue;
                std::string pkg = trim_copy(line.substr(0, sep));
                const std::string path = trim_copy(line.substr(sep + 2));
                // If multiple owners listed (comma-separated), ignore ambiguous ownership.
                if (pkg.empty() || pkg.find(',') != std::string::npos) continue;
                owner_map[path] = pkg;
            }
        }
    }

    // Batch-query metadata for all discovered .deb packages.
    std::map<std::string, DebPackageMeta> meta_map;
    std::set<std::string> unique_pkgs;
    for (const auto& [path, pkg] : owner_map) {
        (void)path;
        if (valid_deb_package_name(pkg)) unique_pkgs.insert(pkg);
    }
    if (meta_override) {
        for (const auto& pkg : unique_pkgs) {
            meta_map[pkg] = meta_override(pkg);
        }
    } else if (!unique_pkgs.empty() && std::filesystem::exists("/usr/bin/dpkg-query", ec)) {
        std::vector<std::string> args = {
            "/usr/bin/dpkg-query", "-W",
            "-f=${Package}|${Status}|${Essential}|${Protected}|${Priority}|${Section}|${Source}|${Version}\\n"
        };
        for (const auto& pkg : unique_pkgs) args.push_back(pkg);
        const auto mr = run_argv(args, nullptr, 512u * 1024u);
        if (mr.started && !mr.stdout_data.empty()) {
            std::istringstream iss(mr.stdout_data);
            std::string line;
            while (std::getline(iss, line)) {
                const auto sep = line.find('|');
                if (sep == std::string::npos) continue;
                const std::string pkg_key = trim_copy(line.substr(0, sep));
                meta_map[pkg_key] = parse_dpkg_meta_line(line);
            }
        }
    }

    for (auto& rec : candidates) {
        const auto it = owner_map.find(rec.desktop_file);
        if (it != owner_map.end()) {
            const std::string& pkg = it->second;
            const std::string base = to_lower_copy(strip_deb_arch(pkg));
            if (managed_deb_pkgs.count(base) > 0) continue;
            rec.source_kind = "deb";
            rec.deb_package = pkg;
            DebPackageMeta meta;
            if (const auto mit = meta_map.find(pkg); mit != meta_map.end()) {
                meta = mit->second;
            } else if (const auto mit2 = meta_map.find(strip_deb_arch(pkg)); mit2 != meta_map.end()) {
                meta = mit2->second;
            }
            const auto verdict = evaluate_package_protection(pkg, meta);
            rec.is_protected = verdict.is_protected;
            rec.protected_reason = verdict.reason;
            rec.can_uninstall = !verdict.is_protected;
        }
        out.push_back(std::move(rec));
    }

    std::sort(out.begin(), out.end(), [](const OtherAppRecord& a, const OtherAppRecord& b) {
        return to_lower_copy(a.name) < to_lower_copy(b.name);
    });
    return out;
}

} // namespace tinexus::app_installer
