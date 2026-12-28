// SPDX-License-Identifier: GPL-2.0-or-later
#include "UserAppStore.hpp"
#include "SafeArchiveExtractor.hpp"
#include "SubprocessHelper.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <random>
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
                      bool& out_cancelled) {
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

    const int in_fd = ::open(src.c_str(), O_RDONLY | O_CLOEXEC);
    if (in_fd < 0) {
        err = std::string("Failed to open source file: ") + std::strerror(errno);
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
                                           std::string& out_error) {
    if (src_icon.empty()) return {};
    std::error_code ec;
    if (!std::filesystem::exists(src_icon, ec) || !std::filesystem::is_regular_file(src_icon, ec)) {
        return {};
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
    if (!copy_file_atomic(src_icon, dst, 0644, nullptr, {}, out_error, cancelled)) {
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
    if (info.kind == PackageKind::TarArchive) {
        if (!info.icon_rel_path.empty()) {
            icon_src = final_dir / info.icon_rel_path;
        } else if (!info.extracted_icon_preview_path.empty()) {
            icon_src = info.extracted_icon_preview_path;
        }
    }
    std::string icon_err;
    const std::filesystem::path installed_icon = install_icon_for_app(app_id, icon_src, icon_err);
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
    std::error_code ec;
    if (!info.extracted_icon_preview_path.empty() &&
        std::filesystem::exists(info.extracted_icon_preview_path, ec) &&
        std::filesystem::is_regular_file(info.extracted_icon_preview_path, ec)) {
        std::string ext = info.extracted_icon_preview_path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (ext != ".png" && ext != ".svg" && ext != ".ico") ext = ".png";
        const std::filesystem::path dst = deb_icons_dir() / (rec.app_id + ext);
        std::string icon_err;
        bool cancelled = false;
        if (copy_file_atomic(info.extracted_icon_preview_path, dst, 0644, nullptr, {}, icon_err, cancelled)) {
            rec.icon_file = dst.string();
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

} // namespace tinexus::app_installer
