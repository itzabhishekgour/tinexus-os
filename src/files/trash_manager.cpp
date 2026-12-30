// SPDX-License-Identifier: GPL-2.0-or-later
#include "files/trash_manager.hpp"
#include "files/file_operations.hpp"
#include "common/logger.hpp"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <linux/fs.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

namespace tinexus::files {
namespace {

constexpr size_t kNameMax = 255;
constexpr std::string_view kTrashInfoSuffix = ".trashinfo";
constexpr size_t kMaxTrashItemNameBytes = kNameMax - kTrashInfoSuffix.size();
constexpr int kMaxCollisionAttempts = 10000;

class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) noexcept : m_fd(fd) {}
    ~ScopedFd() noexcept { reset(); }
    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;
    [[nodiscard]] int get() const noexcept { return m_fd; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_fd >= 0; }
    int release() noexcept {
        int fd = m_fd;
        m_fd = -1;
        return fd;
    }
    void reset(int fd = -1) noexcept {
        if (m_fd >= 0) ::close(m_fd);
        m_fd = fd;
    }
private:
    int m_fd{-1};
};

bool exists_nofollow(const std::filesystem::path& p) noexcept {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(p, ec);
    return !ec && st.type() != std::filesystem::file_type::not_found;
}

bool is_valid_trash_item_name(std::string_view name) noexcept {
    if (name.empty() || name == "." || name == "..") return false;
    for (char ch : name) {
        if (ch == '/' || ch == '\0') return false;
    }
    return true;
}

bool is_unreserved_or_slash(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
}

std::string percent_encode_path(std::string_view raw) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        const auto c = static_cast<unsigned char>(ch);
        if (is_unreserved_or_slash(c)) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool percent_decode_path(std::string_view encoded, std::string& out) {
    out.clear();
    out.reserve(encoded.size());
    for (size_t i = 0; i < encoded.size(); ++i) {
        const char c = encoded[i];
        if (c == '\0') return false;
        if (c == '%') {
            if (i + 2 >= encoded.size()) return false;
            const int hi = hex_value(encoded[i + 1]);
            const int lo = hex_value(encoded[i + 2]);
            if (hi < 0 || lo < 0) return false;
            const unsigned char byte = static_cast<unsigned char>((hi << 4) | lo);
            if (byte == 0) return false;
            out.push_back(static_cast<char>(byte));
            i += 2;
        } else {
            out.push_back(c);
        }
    }
    return true;
}

std::string truncate_utf8(std::string_view s, size_t max_bytes) {
    if (s.size() <= max_bytes) return std::string(s);
    size_t len = max_bytes;
    // Do not split a multi-byte UTF-8 sequence (continuation bytes are 10xxxxxx).
    while (len > 0 && (static_cast<unsigned char>(s[len]) & 0xC0) == 0x80) {
        --len;
    }
    return std::string(s.substr(0, len));
}

std::string build_bounded_name(const std::string& stem,
                               const std::string& ext,
                               const std::string& suffix,
                               size_t max_bytes) {
    const std::string safe_ext = (ext.size() <= 32 && ext.size() + suffix.size() < max_bytes) ? ext : std::string();
    const size_t stem_budget = (max_bytes > safe_ext.size() + suffix.size())
        ? (max_bytes - safe_ext.size() - suffix.size())
        : 0;
    std::string out = truncate_utf8(stem, stem_budget) + suffix + safe_ext;
    if (out.empty() || out == "." || out == "..") {
        out = "item" + suffix + safe_ext;
    }
    return out;
}

bool write_all(int fd, std::string_view data) noexcept {
    size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        offset += static_cast<size_t>(n);
    }
    return true;
}

void fsync_dir_best_effort(const std::filesystem::path& dir) noexcept {
    ScopedFd dir_fd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (dir_fd) {
        ::fsync(dir_fd.get());
    }
}

bool write_trashinfo_atomic(const std::filesystem::path& info_dir,
                            const std::filesystem::path& target_info_path,
                            const std::filesystem::path& orig_abs_path) {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local_tm{};
    localtime_r(&now, &local_tm);
    char time_buf[64];
    if (std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%dT%H:%M:%S", &local_tm) == 0) {
        return false;
    }

    const std::string payload =
        "[Trash Info]\nPath=" + percent_encode_path(orig_abs_path.string()) +
        "\nDeletionDate=" + time_buf + "\n";

    // Use a short fixed template so even a 245-byte trash filename never hits ENAMETOOLONG
    // and no persistent .lock sidecar files accumulate in Trash/info/.
    const std::string tmpl_str = (info_dir / ".tinexus-ti.XXXXXX").string();
    std::vector<char> tmpl(tmpl_str.begin(), tmpl_str.end());
    tmpl.push_back('\0');

    ScopedFd tmp_fd(::mkostemp(tmpl.data(), O_CLOEXEC));
    if (!tmp_fd) {
        return false;
    }

    struct TempCleanup {
        const char* path{nullptr};
        bool armed{true};
        ~TempCleanup() noexcept {
            if (armed && path) ::unlink(path);
        }
    } cleanup{tmpl.data(), true};

    if (!write_all(tmp_fd.get(), payload)) {
        return false;
    }
    if (::fchmod(tmp_fd.get(), 0600) != 0) {
        return false;
    }
    if (::fsync(tmp_fd.get()) != 0) {
        return false;
    }
    const int raw_fd = tmp_fd.release();
    if (::close(raw_fd) != 0) {
        return false;
    }
    if (::rename(tmpl.data(), target_info_path.c_str()) != 0) {
        return false;
    }
    cleanup.armed = false;
    fsync_dir_best_effort(info_dir);
    return true;
}

// Atomically rename src -> dst without overwriting dst.
// Returns 0 on success, or errno on failure (EEXIST if dst exists, EXDEV across filesystems).
int rename_noreplace(const std::filesystem::path& src, const std::filesystem::path& dst) noexcept {
#ifdef SYS_renameat2
    if (::syscall(SYS_renameat2, AT_FDCWD, src.c_str(), AT_FDCWD, dst.c_str(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    const int err = errno;
    if (err != ENOSYS && err != EINVAL) {
        return err;
    }
#endif
    if (exists_nofollow(dst)) {
        return EEXIST;
    }
    if (::rename(src.c_str(), dst.c_str()) == 0) {
        return 0;
    }
    return errno;
}

} // namespace

TrashManager& TrashManager::instance() noexcept {
    static TrashManager s_instance;
    return s_instance;
}

std::filesystem::path TrashManager::get_trash_dir() const {
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    if (xdg_data && *xdg_data) {
        return std::filesystem::path(xdg_data) / "Trash";
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return std::filesystem::path(home) / ".local/share/Trash";
    }
    return {};
}

bool TrashManager::move_to_trash(const std::filesystem::path& file_path, std::filesystem::path* out_trashed_path) {
    std::filesystem::path normalized = file_path;
    if (normalized.string().size() > 1 && normalized.string().back() == '/') {
        std::string s = normalized.string();
        while (s.size() > 1 && s.back() == '/') s.pop_back();
        normalized = std::filesystem::path(s);
    }
    if (normalized.empty() || !exists_nofollow(normalized)) {
        log::error("TrashManager: File '{}' does not exist", file_path.string());
        return false;
    }

    const auto trash_dir = get_trash_dir();
    if (trash_dir.empty()) {
        log::error("TrashManager: Neither XDG_DATA_HOME nor HOME is set");
        return false;
    }

    const auto files_dir = trash_dir / "files";
    const auto info_dir = trash_dir / "info";

    std::error_code ec;
    std::filesystem::create_directories(files_dir, ec);
    if (ec) {
        log::error("TrashManager: Failed to create trash files dir: {}", ec.message());
        return false;
    }
    ::chmod(files_dir.c_str(), 0700);
    ec.clear();
    std::filesystem::create_directories(info_dir, ec);
    if (ec) {
        log::error("TrashManager: Failed to create trash info dir: {}", ec.message());
        return false;
    }
    ::chmod(info_dir.c_str(), 0700);

    const std::filesystem::path abs_orig = std::filesystem::absolute(normalized, ec);
    if (ec || abs_orig.empty()) {
        log::error("TrashManager: Failed to resolve absolute path for '{}': {}", normalized.string(), ec.message());
        return false;
    }

    const std::string stem = normalized.stem().string();
    const std::string ext = normalized.has_extension() ? normalized.extension().string() : "";

    std::filesystem::path target_files_path;
    std::filesystem::path target_info_path;
    bool moved = false;

    for (int attempt = 0; attempt <= kMaxCollisionAttempts; ++attempt) {
        const std::string suffix = (attempt == 0) ? std::string() : (" " + std::to_string(attempt));
        const std::string candidate = build_bounded_name(stem, ext, suffix, kMaxTrashItemNameBytes);
        if (!is_valid_trash_item_name(candidate)) continue;

        target_files_path = files_dir / candidate;
        target_info_path = info_dir / (candidate + std::string(kTrashInfoSuffix));

        if (exists_nofollow(target_files_path) || exists_nofollow(target_info_path)) {
            continue;
        }

        const int rerr = rename_noreplace(normalized, target_files_path);
        if (rerr == 0) {
            moved = true;
            break;
        }
        if (rerr == EEXIST) {
            continue;
        }
        if (rerr == EXDEV) {
            auto mv_res = detail::move_path_exact_verified(normalized, target_files_path);
            if (!mv_res.success) {
                log::error("TrashManager: Cross-device move failed for '{}': {}", normalized.string(), mv_res.error_message);
                return false;
            }
            moved = true;
            break;
        }
        log::error("TrashManager: Failed to move '{}' to trash: {}", normalized.string(), std::strerror(rerr));
        return false;
    }

    if (!moved) {
        log::error("TrashManager: Could not allocate unique trash name for '{}'", normalized.string());
        return false;
    }

    // Write Freedesktop Trash Specification .trashinfo atomically. If this fails, roll back.
    if (!write_trashinfo_atomic(info_dir, target_info_path, abs_orig)) {
        log::error("TrashManager: Failed to write .trashinfo for '{}'; rolling back", normalized.string());
        const int rollback_err = rename_noreplace(target_files_path, normalized);
        if (rollback_err == EXDEV) {
            auto rb = detail::move_path_exact_verified(target_files_path, normalized);
            if (!rb.success) {
                log::error("TrashManager: EXDEV rollback failed for '{}': {}", normalized.string(), rb.error_message);
            }
        } else if (rollback_err != 0) {
            log::error("TrashManager: Rollback failed for '{}': {}", normalized.string(), std::strerror(rollback_err));
        }
        return false;
    }

    if (out_trashed_path) *out_trashed_path = target_files_path;
    log::info("TrashManager: Moved '{}' to trash -> {}", normalized.string(), target_files_path.string());
    return true;
}

bool TrashManager::restore_from_trash(const std::string& trash_item_name) {
    if (!is_valid_trash_item_name(trash_item_name)) {
        log::error("TrashManager: Invalid trash item name '{}'", trash_item_name);
        return false;
    }

    const auto trash_dir = get_trash_dir();
    if (trash_dir.empty()) {
        log::error("TrashManager: Neither XDG_DATA_HOME nor HOME is set");
        return false;
    }

    const auto files_path = trash_dir / "files" / trash_item_name;
    const auto info_path = trash_dir / "info" / (trash_item_name + std::string(kTrashInfoSuffix));

    if (!exists_nofollow(files_path)) return false;

    // Read and percent-decode Path= from .trashinfo
    std::ifstream info_file(info_path);
    std::string raw_encoded_path;
    if (info_file.is_open()) {
        std::string line;
        while (std::getline(info_file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("Path=", 0) == 0) {
                raw_encoded_path = line.substr(5);
                break;
            }
        }
        info_file.close();
    }

    std::string orig_path_str;
    if (raw_encoded_path.empty() || !percent_decode_path(raw_encoded_path, orig_path_str) || orig_path_str.empty()) {
        log::error("TrashManager: Missing or malformed Path= in '{}'", info_path.string());
        return false;
    }

    const std::filesystem::path orig_target(orig_path_str);
    if (!orig_target.is_absolute() || orig_target.filename().empty()) {
        log::error("TrashManager: Invalid restore target '{}'", orig_path_str);
        return false;
    }
    for (const auto& part : orig_target) {
        if (part == "." || part == "..") {
            log::error("TrashManager: Refusing restore target with relative segment '{}'", orig_path_str);
            return false;
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(orig_target.parent_path(), ec);
    if (ec) {
        log::error("TrashManager: Failed to create restore parent '{}': {}", orig_target.parent_path().string(), ec.message());
        return false;
    }

    const std::string stem = orig_target.stem().string();
    const std::string ext = orig_target.has_extension() ? orig_target.extension().string() : "";
    const std::filesystem::path parent = orig_target.parent_path();

    std::filesystem::path restore_target;
    bool restored = false;

    for (int attempt = 0; attempt <= kMaxCollisionAttempts; ++attempt) {
        if (attempt == 0) {
            restore_target = orig_target;
        } else {
            const std::string suffix = (attempt == 1)
                ? " (Restored)"
                : (" (Restored " + std::to_string(attempt) + ")");
            restore_target = parent / build_bounded_name(stem, ext, suffix, kNameMax);
        }

        if (exists_nofollow(restore_target)) {
            continue;
        }

        const int rerr = rename_noreplace(files_path, restore_target);
        if (rerr == 0) {
            restored = true;
            break;
        }
        if (rerr == EEXIST) {
            continue;
        }
        if (rerr == EXDEV) {
            auto mv_res = detail::move_path_exact_verified(files_path, restore_target);
            if (!mv_res.success) {
                log::error("TrashManager: Cross-device restore failed for '{}': {}", trash_item_name, mv_res.error_message);
                return false;
            }
            restored = true;
            break;
        }
        log::error("TrashManager: Failed to restore '{}': {}", trash_item_name, std::strerror(rerr));
        return false;
    }

    if (!restored) {
        log::error("TrashManager: Exhausted collision attempts restoring '{}'", trash_item_name);
        return false;
    }

    ec.clear();
    if (!std::filesystem::remove(info_path, ec) && ec) {
        log::warn("TrashManager: Restored '{}' but failed to remove '{}': {}",
                  trash_item_name, info_path.string(), ec.message());
    }
    fsync_dir_best_effort(trash_dir / "info");
    log::info("TrashManager: Restored '{}' from trash to '{}'", trash_item_name, restore_target.string());
    return true;
}

} // namespace tinexus::files
