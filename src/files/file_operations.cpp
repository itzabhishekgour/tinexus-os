// SPDX-License-Identifier: GPL-2.0-or-later
#include "files/file_operations.hpp"
#include "files/trash_manager.hpp"
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>
#include <vector>

namespace tinexus::files {

namespace {

namespace fs = std::filesystem;

class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) noexcept : m_fd(fd) {}
    ~ScopedFd() noexcept { reset(); }
    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;
    int get() const noexcept { return m_fd; }
    explicit operator bool() const noexcept { return m_fd >= 0; }
    int release() noexcept {
        const int fd = m_fd;
        m_fd = -1;
        return fd;
    }
    void reset(int next = -1) noexcept {
        if (m_fd >= 0) ::close(m_fd);
        m_fd = next;
    }
private:
    int m_fd{-1};
};

std::string describe_errno(int err, const std::string& fallback_prefix) {
    if (err == EACCES || err == EPERM) {
        return "Permission denied: " + std::string(std::strerror(err));
    }
    if (err == ENOSPC || err == EDQUOT) {
        return "Disk full: not enough free space on destination (" + std::string(std::strerror(err)) + ")";
    }
    if (err == ENODEV || err == ENXIO || err == EIO) {
        return "Device removed or I/O error: " + std::string(std::strerror(err));
    }
    if (err == EROFS) {
        return "Destination is read-only: " + std::string(std::strerror(err));
    }
    if (err == EEXIST) {
        return "An item with that name already exists.";
    }
    if (err == ENOENT) {
        return "File or directory no longer exists.";
    }
    return fallback_prefix + ": " + std::strerror(err);
}

bool exists_nofollow(const fs::path& p) noexcept {
    std::error_code ec;
    const auto st = fs::symlink_status(p, ec);
    return !ec && st.type() != fs::file_type::not_found;
}

bool is_dir_nofollow(const fs::path& p) noexcept {
    std::error_code ec;
    const auto st = fs::symlink_status(p, ec);
    return !ec && st.type() == fs::file_type::directory;
}

bool is_same_inode_nofollow(const fs::path& a, const fs::path& b) noexcept {
    struct stat sa{};
    struct stat sb{};
    if (::lstat(a.c_str(), &sa) != 0) return false;
    if (::lstat(b.c_str(), &sb) != 0) return false;
    return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

bool is_same_or_descendant_dir(const fs::path& src_dir, const fs::path& dst_dir) {
    std::error_code ec1, ec2;
    fs::path csrc = fs::canonical(src_dir, ec1);
    if (ec1) csrc = fs::weakly_canonical(src_dir, ec1);
    fs::path cdst = fs::canonical(dst_dir, ec2);
    if (ec2) cdst = fs::weakly_canonical(dst_dir, ec2);
    if (csrc.empty() || cdst.empty()) return false;
    auto sit = csrc.begin();
    auto dit = cdst.begin();
    for (; sit != csrc.end(); ++sit, ++dit) {
        if (dit == cdst.end() || *sit != *dit) return false;
    }
    return true;
}

bool write_all_fd(int fd, const char* data, size_t len) noexcept {
    size_t off = 0;
    while (off < len) {
        const ssize_t n = ::write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

void fsync_dir_best_effort(const fs::path& dir) noexcept {
    ScopedFd dfd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (dfd) {
        ::fsync(dfd.get());
    }
}

std::string make_unique_sibling_name(const fs::path& dir, const std::string& prefix) {
    static std::atomic<uint64_t> s_counter{0};
    for (int i = 0; i < 10000; ++i) {
        const uint64_t seq = ++s_counter;
        const std::string name = prefix + std::to_string(::getpid()) + "." +
                                 std::to_string(seq) + "." + std::to_string(i);
        if (!exists_nofollow(dir / name)) return name;
    }
    return prefix + std::to_string(::getpid()) + ".tmp";
}

int rename_noreplace(const fs::path& src, const fs::path& dst) noexcept {
#ifdef SYS_renameat2
    if (::syscall(SYS_renameat2, AT_FDCWD, src.c_str(), AT_FDCWD, dst.c_str(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    if (errno != ENOSYS && errno != EINVAL) {
        return errno;
    }
#endif
    if (exists_nofollow(dst)) return EEXIST;
    if (::rename(src.c_str(), dst.c_str()) == 0) return 0;
    return errno;
}

// Roll back only entries created by this operation; NEVER delete a pre-existing directory.
void cleanup_created_entries(const fs::path& target,
                             bool target_dir_existed,
                             const std::vector<fs::path>& created_files,
                             const std::vector<fs::path>& created_dirs) noexcept {
    std::error_code ec;
    if (!target_dir_existed) {
        fs::remove_all(target, ec);
        return;
    }
    for (auto it = created_files.rbegin(); it != created_files.rend(); ++it) {
        ec.clear();
        fs::remove(*it, ec);
    }
    for (auto it = created_dirs.rbegin(); it != created_dirs.rend(); ++it) {
        ec.clear();
        // fs::remove only removes empty directories, so pre-existing content stays safe.
        fs::remove(*it, ec);
    }
}

bool populate_conflict_info(const fs::path& src,
                            const fs::path& dest,
                            std::stop_token stop_token,
                            ConflictInfo& info) {
    std::error_code ec;
    const auto s_st = fs::symlink_status(src, ec);
    if (ec) return false;
    const auto d_st = fs::symlink_status(dest, ec);
    if (ec) return false;
    const bool src_is_dir = (s_st.type() == fs::file_type::directory);
    const bool dst_is_dir = (d_st.type() == fs::file_type::directory);
    info.source_path = src;
    info.dest_path = dest;
    info.is_directory = src_is_dir;
    info.is_type_mismatch = (src_is_dir != dst_is_dir);
    if (src_is_dir) {
        info.source_size = FileOperations::compute_tree_size(src, stop_token);
    } else if (s_st.type() == fs::file_type::regular) {
        ec.clear();
        const auto sz = fs::file_size(src, ec);
        info.source_size = ec ? 0 : sz;
    } else {
        info.source_size = 0;
    }
    if (dst_is_dir) {
        info.dest_size = 0;
    } else if (d_st.type() == fs::file_type::regular) {
        ec.clear();
        const auto sz = fs::file_size(dest, ec);
        info.dest_size = ec ? 0 : sz;
    } else {
        info.dest_size = 0;
    }
    ec.clear();
    if (s_st.type() != fs::file_type::symlink) {
        auto s_time = fs::last_write_time(src, ec);
        info.source_mtime = ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(s_time.time_since_epoch()).count();
    }
    ec.clear();
    if (d_st.type() != fs::file_type::symlink) {
        auto d_time = fs::last_write_time(dest, ec);
        info.dest_mtime = ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(d_time.time_since_epoch()).count();
    }
    if (info.is_type_mismatch && dst_is_dir) {
        FileOperations::compute_dir_stats(dest, info.dest_dir_item_count, info.dest_dir_total_size, stop_token);
    }
    return true;
}

OperationResult copy_symlink_atomic(const fs::path& src, const fs::path& target) {
    std::error_code ec;
    const fs::path link_target = fs::read_symlink(src, ec);
    if (ec) {
        return {false, describe_errno(ec.value(), "Cannot read symlink"), {}};
    }
    if (exists_nofollow(target) && is_same_inode_nofollow(src, target)) {
        return {true, "", target};
    }
    const fs::path parent = target.parent_path();
    const fs::path tmp = parent / make_unique_sibling_name(parent, ".tinexus-sym.");
    if (::symlink(link_target.c_str(), tmp.c_str()) != 0) {
        return {false, describe_errno(errno, "Failed to create symlink"), {}};
    }
    fs::path backup;
    if (is_dir_nofollow(target)) {
        backup = parent / make_unique_sibling_name(parent, ".tinexus-bak.");
        if (::rename(target.c_str(), backup.c_str()) != 0) {
            const int err = errno;
            ::unlink(tmp.c_str());
            return {false, describe_errno(err, "Failed to replace directory with symlink"), {}};
        }
    }
    if (::rename(tmp.c_str(), target.c_str()) != 0) {
        const int err = errno;
        ::unlink(tmp.c_str());
        if (!backup.empty()) {
            ::rename(backup.c_str(), target.c_str());
        }
        return {false, describe_errno(err, "Failed to place symlink"), {}};
    }
    if (!backup.empty()) {
        std::error_code rm_ec;
        fs::remove_all(backup, rm_ec);
    }
    fsync_dir_best_effort(parent);
    return {true, "", target};
}

// Writes src -> unique temp file in target's parent -> fchmod -> fsync -> close ->
// verify byte count -> atomic rename over target. Old target is untouched on any
// failure or cancellation.
OperationResult copy_regular_file_atomic(
    const fs::path& src,
    const fs::path& target,
    std::stop_token stop_token,
    ProgressCallback on_progress,
    uint64_t& bytes_transferred,
    uint64_t total_bytes,
    std::chrono::steady_clock::time_point start_time,
    uint64_t items_done = 0,
    uint64_t items_total = 1
) {
    if (exists_nofollow(target) && is_same_inode_nofollow(src, target)) {
        return {true, "", target};
    }

    struct stat src_st{};
    if (::lstat(src.c_str(), &src_st) != 0) {
        return {false, describe_errno(errno, "Cannot stat source file"), {}};
    }
    if (!S_ISREG(src_st.st_mode)) {
        return {false, "Unsupported source file type.", {}};
    }

    // Open and validate source BEFORE touching destination.
    ScopedFd in_fd(::open(src.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (!in_fd) {
        return {false, describe_errno(errno, "Cannot open source file for reading"), {}};
    }

    const fs::path parent = target.parent_path();
    const std::string tmpl_str = (parent / (".tinexus-copy-" + target.filename().string().substr(0, 64) + ".XXXXXX")).string();
    std::vector<char> tmpl(tmpl_str.begin(), tmpl_str.end());
    tmpl.push_back('\0');
    ScopedFd out_fd(::mkostemp(tmpl.data(), O_CLOEXEC));
    if (!out_fd) {
        return {false, describe_errno(errno, "Cannot create temporary file on destination"), {}};
    }

    struct TempGuard {
        const char* path{nullptr};
        bool armed{true};
        ~TempGuard() noexcept {
            if (armed && path) ::unlink(path);
        }
    } tmp_guard{tmpl.data(), true};

    constexpr size_t CHUNK_SIZE = 256 * 1024;
    std::vector<char> buffer(CHUNK_SIZE);
    uint64_t file_written = 0;
    const std::string cur_file_name = src.filename().string();
    auto last_emit = std::chrono::steady_clock::time_point{};

    int delay_ms = 0;
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
    const char* delay_env = std::getenv("TINEXUS_COPY_CHUNK_DELAY_MS");
    if (delay_env && *delay_env) {
        delay_ms = std::clamp(std::atoi(delay_env), 0, 500);
    }
#endif

    auto emit_prog = [&](bool force) {
        if (!on_progress) return;
        const auto now = std::chrono::steady_clock::now();
        if (!force && last_emit.time_since_epoch().count() != 0 &&
            (now - last_emit) < std::chrono::milliseconds(60)) {
            return;
        }
        last_emit = now;
        const double elapsed = std::chrono::duration<double>(now - start_time).count();
        const double speed = (elapsed > 0.001) ? (double(bytes_transferred) / elapsed) : 0.0;
        const double frac = (total_bytes > 0) ? std::min(1.0, double(bytes_transferred) / double(total_bytes)) : 1.0;
        on_progress({bytes_transferred, total_bytes, frac, speed, cur_file_name, items_done, items_total});
    };

    emit_prog(true);

    while (true) {
        if (stop_token.stop_requested()) {
            out_fd.reset();
            return {false, "Operation cancelled by user.", {}};
        }
        if (delay_ms > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
        }

        const ssize_t n = ::read(in_fd.get(), buffer.data(), buffer.size());
        if (n < 0) {
            if (errno == EINTR) continue;
            const int err = errno;
            out_fd.reset();
            return {false, describe_errno(err, "Read failure during copy"), {}};
        }
        if (n == 0) break;

        if (!write_all_fd(out_fd.get(), buffer.data(), static_cast<size_t>(n))) {
            const int err = errno != 0 ? errno : EIO;
            out_fd.reset();
            return {false, describe_errno(err, "Write failure during copy"), {}};
        }

        file_written += static_cast<uint64_t>(n);
        bytes_transferred += static_cast<uint64_t>(n);
        emit_prog(false);
    }
    emit_prog(true);

    if (static_cast<uint64_t>(src_st.st_size) != file_written) {
        out_fd.reset();
        return {false, "Copy verification failed: incomplete write (byte count mismatch).", {}};
    }

    // Preserve source permissions (best-effort; never fail on FAT/exFAT/ntfs mounts that reject fchmod).
    const mode_t mode = src_st.st_mode & 07777;
    if (::fchmod(out_fd.get(), mode) != 0 && errno != EPERM && errno != EOPNOTSUPP && errno != EINVAL) {
        // Non-fatal on exotic filesystems; logless library continues cleanly.
    }

    if (::fsync(out_fd.get()) != 0) {
        const int err = errno;
        out_fd.reset();
        return {false, describe_errno(err, "Failed to sync copied file to disk"), {}};
    }

    const int raw_out = out_fd.release();
    if (::close(raw_out) != 0) {
        return {false, describe_errno(errno, "Failed to close copied file"), {}};
    }

    // Verify staged temp file size matches before replacing target.
    struct stat tmp_st{};
    if (::lstat(tmpl.data(), &tmp_st) != 0 || static_cast<uint64_t>(tmp_st.st_size) != file_written) {
        return {false, "Copy verification failed: staged file size mismatch.", {}};
    }

    // Handle type-mismatch replace (existing directory replaced by regular file) safely via backup rename.
    fs::path backup;
    if (is_dir_nofollow(target)) {
        backup = parent / make_unique_sibling_name(parent, ".tinexus-bak.");
        if (::rename(target.c_str(), backup.c_str()) != 0) {
            return {false, describe_errno(errno, "Failed to replace directory"), {}};
        }
    }

    if (::rename(tmpl.data(), target.c_str()) != 0) {
        const int err = errno;
        if (!backup.empty()) {
            ::rename(backup.c_str(), target.c_str());
        }
        return {false, describe_errno(err, "Failed to commit copied file"), {}};
    }
    tmp_guard.armed = false;

    if (!backup.empty()) {
        std::error_code rm_ec;
        fs::remove_all(backup, rm_ec);
    }
    fsync_dir_best_effort(parent);
    return {true, "", target};
}

OperationResult copy_path_internal(
    const fs::path& src,
    const fs::path& dest_dir,
    std::stop_token stop_token,
    ProgressCallback on_progress,
    ConflictCallback on_conflict,
    const fs::path* explicit_target,
    bool* out_had_skip,
    bool* out_incomplete,
    std::vector<fs::path>* out_copied_src_files = nullptr,
    std::vector<fs::path>* out_copied_src_dirs = nullptr
) {
    if (out_had_skip) *out_had_skip = false;
    if (out_incomplete) *out_incomplete = false;

    std::error_code ec;
    const auto src_st = fs::symlink_status(src, ec);
    if (ec || src_st.type() == fs::file_type::not_found) {
        return {false, "Source item does not exist.", {}};
    }
    if (!fs::is_directory(dest_dir, ec)) {
        return {false, "Destination is not a directory.", {}};
    }

    const bool is_dir = (src_st.type() == fs::file_type::directory);
    const bool is_symlink = (src_st.type() == fs::file_type::symlink);

    if (is_dir && is_same_or_descendant_dir(src, dest_dir)) {
        return {false, "Cannot move or copy a folder into itself or one of its subfolders.", {}};
    }

    fs::path target = explicit_target ? *explicit_target : (dest_dir / src.filename());

    if (!explicit_target && exists_nofollow(target)) {
        const bool dest_is_dir = is_dir_nofollow(target);
        if (is_same_inode_nofollow(src, target)) {
            if (on_conflict) {
                ConflictInfo info;
                populate_conflict_info(src, target, stop_token, info);
                auto resolution = on_conflict(info, stop_token);
                if (stop_token.stop_requested() || resolution == ConflictResolution::Abort) {
                    return {false, "Operation cancelled by user.", {}};
                }
                if (resolution == ConflictResolution::Skip) {
                    if (out_had_skip) *out_had_skip = true;
                    return {true, "Skipped by user.", target};
                }
                if (resolution == ConflictResolution::KeepBoth) {
                    target = FileOperations::get_unique_destination_path(dest_dir, src.filename().string());
                } else {
                    // Self-replace is a safe no-op; NEVER truncate src.
                    return {true, "", target};
                }
            } else {
                target = FileOperations::get_unique_destination_path(dest_dir, src.filename().string());
            }
        } else if (!(is_dir && dest_is_dir)) {
            if (on_conflict) {
                ConflictInfo info;
                populate_conflict_info(src, target, stop_token, info);
                auto resolution = on_conflict(info, stop_token);
                if (stop_token.stop_requested() || resolution == ConflictResolution::Abort) {
                    return {false, "Operation cancelled by user.", {}};
                }
                if (resolution == ConflictResolution::Skip) {
                    if (out_had_skip) *out_had_skip = true;
                    return {true, "Skipped by user.", target};
                }
                if (resolution == ConflictResolution::KeepBoth) {
                    target = FileOperations::get_unique_destination_path(dest_dir, src.filename().string());
                }
                // Replace does NOT delete target here! copy_regular_file_atomic / copy_symlink_atomic /
                // directory-replace below keeps old target intact until new data is verified.
            } else {
                target = FileOperations::get_unique_destination_path(dest_dir, src.filename().string());
            }
        }
    }

    if (is_symlink) {
        auto res = copy_symlink_atomic(src, target);
        if (res.success && out_copied_src_files) out_copied_src_files->push_back(src);
        return res;
    }

    if (!is_dir) {
        if (src_st.type() != fs::file_type::regular) {
            return {false, "Unsupported source file type.", {}};
        }
        uint64_t total_bytes = 0;
        ec.clear();
        const auto sz = fs::file_size(src, ec);
        if (!ec) total_bytes = sz;
        uint64_t transferred = 0;
        auto res = copy_regular_file_atomic(src, target, stop_token, on_progress, transferred, total_bytes,
                                            std::chrono::steady_clock::now(), 0, 1);
        if (res.success && out_copied_src_files) {
            out_copied_src_files->push_back(src);
        }
        if (res.success && on_progress) {
            on_progress({transferred, total_bytes, 1.0, 0.0, src.filename().string(), 1, 1});
        }
        return res;
    }

    // Directory copy / merge.
    const bool target_existed_as_file_or_link = exists_nofollow(target) && !is_dir_nofollow(target);
    fs::path final_target = target;
    fs::path replaced_backup;
    if (target_existed_as_file_or_link) {
        // Stage directory into a unique sibling first; only swap over target file once copy completes.
        target = dest_dir / make_unique_sibling_name(dest_dir, ".tinexus-dir-stage.");
    }

    const bool target_dir_existed = is_dir_nofollow(target);
    std::vector<fs::path> created_files;
    std::vector<fs::path> created_dirs;

    if (!target_dir_existed) {
        ec.clear();
        if (!fs::create_directories(target, ec) || ec) {
            return {false, "Failed to create target directory: " + ec.message(), {}};
        }
        created_dirs.push_back(target);
    }

    uint64_t total_items = 0;
    uint64_t total_bytes = 0;
    FileOperations::compute_dir_stats(src, total_items, total_bytes, stop_token);
    if (stop_token.stop_requested()) {
        cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
        return {false, "Operation cancelled by user.", {}};
    }

    uint64_t bytes_transferred = 0;
    uint64_t items_done = 0;
    const auto start_time = std::chrono::steady_clock::now();
    bool had_skip = false;
    bool had_error = false;
    std::string first_error;
    // Inner file/symlink -> directory replacements staged as backups until copy succeeds.
    std::vector<std::pair<fs::path, fs::path>> staged_inner_backups;

    auto rollback_inner_backups = [&]() noexcept {
        for (auto bit = staged_inner_backups.rbegin(); bit != staged_inner_backups.rend(); ++bit) {
            std::error_code rm_ec;
            if (is_dir_nofollow(bit->second)) {
                fs::remove_all(bit->second, rm_ec);
            }
            ::rename(bit->first.c_str(), bit->second.c_str());
        }
        staged_inner_backups.clear();
    };
    auto commit_inner_backups = [&]() noexcept {
        for (const auto& b : staged_inner_backups) {
            std::error_code rm_ec;
            fs::remove_all(b.first, rm_ec);
        }
        staged_inner_backups.clear();
    };

    // Do NOT pass skip_permission_denied silently: detect unreadable directories explicitly.
    ec.clear();
    fs::recursive_directory_iterator it(src, fs::directory_options::none, ec);
    fs::recursive_directory_iterator end;
    if (ec) {
        cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
        return {false, describe_errno(ec.value(), "Cannot read source directory"), {}};
    }

    while (it != end) {
        if (stop_token.stop_requested()) {
            cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
            rollback_inner_backups();
            return {false, "Operation cancelled by user.", {}};
        }

        std::error_code entry_ec;
        const fs::path cur_src = it->path();
        const auto st = fs::symlink_status(cur_src, entry_ec);
        if (entry_ec) {
            had_error = true;
            if (first_error.empty()) first_error = describe_errno(entry_ec.value(), "Cannot stat entry");
            it.increment(ec);
            if (ec) {
                had_error = true;
                if (first_error.empty()) first_error = describe_errno(ec.value(), "Directory traversal error");
                break;
            }
            continue;
        }

        // Use lexically_relative so symlinks (e.g. "." or "../outside") are NEVER resolved
        // into paths outside the destination tree or onto the root target directory.
        const fs::path rel = cur_src.lexically_relative(src);
        if (rel.empty() || rel == "." || *rel.begin() == "..") {
            had_error = true;
            if (first_error.empty()) first_error = "Invalid relative entry path during copy.";
            it.increment(ec);
            if (ec) {
                had_error = true;
                if (first_error.empty()) first_error = describe_errno(ec.value(), "Directory traversal error");
                break;
            }
            continue;
        }
        fs::path dest_item = target / rel;

        if (st.type() == fs::file_type::directory) {
            if (out_copied_src_dirs) out_copied_src_dirs->push_back(cur_src);
            if (!is_dir_nofollow(dest_item)) {
                bool staged_replace_here = false;
                fs::path backup_path;
                if (exists_nofollow(dest_item)) {
                    // Existing file/symlink colliding with directory inside merge.
                    if (on_conflict) {
                        ConflictInfo info;
                        populate_conflict_info(cur_src, dest_item, stop_token, info);
                        auto resolution = on_conflict(info, stop_token);
                        if (stop_token.stop_requested() || resolution == ConflictResolution::Abort) {
                            cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
                            rollback_inner_backups();
                            return {false, "Operation cancelled by user.", {}};
                        }
                        if (resolution == ConflictResolution::Skip) {
                            had_skip = true;
                            it.disable_recursion_pending();
                            ec.clear();
                            it.increment(ec);
                            if (ec) {
                                had_error = true;
                                if (first_error.empty()) first_error = describe_errno(ec.value(), "Cannot read subfolder");
                                break;
                            }
                            continue;
                        }
                        if (resolution == ConflictResolution::KeepBoth) {
                            dest_item = FileOperations::get_unique_destination_path(dest_item.parent_path(), dest_item.filename().string());
                        } else if (resolution == ConflictResolution::Replace) {
                            // Stage existing file/symlink aside instead of deleting before copy succeeds.
                            backup_path = dest_item.parent_path() / make_unique_sibling_name(dest_item.parent_path(), ".tinexus-bak.");
                            if (::rename(dest_item.c_str(), backup_path.c_str()) != 0) {
                                had_error = true;
                                if (first_error.empty()) first_error = describe_errno(errno, "Failed to replace existing item");
                                it.disable_recursion_pending();
                                ec.clear();
                                it.increment(ec);
                                if (ec) {
                                    if (first_error.empty()) first_error = describe_errno(ec.value(), "Cannot read subfolder");
                                    break;
                                }
                                continue;
                            }
                            staged_replace_here = true;
                        }
                    } else {
                        had_error = true;
                        if (first_error.empty()) first_error = "Destination contains a file where a directory is expected.";
                        it.disable_recursion_pending();
                        ec.clear();
                        it.increment(ec);
                        if (ec) {
                            if (first_error.empty()) first_error = describe_errno(ec.value(), "Cannot read subfolder");
                            break;
                        }
                        continue;
                    }
                }
                entry_ec.clear();
                if (!fs::create_directories(dest_item, entry_ec) && entry_ec) {
                    if (staged_replace_here) {
                        ::rename(backup_path.c_str(), dest_item.c_str());
                    }
                    had_error = true;
                    if (first_error.empty()) first_error = describe_errno(entry_ec.value(), "Failed to create subfolder");
                    it.disable_recursion_pending();
                } else if (!entry_ec) {
                    created_dirs.push_back(dest_item);
                    if (staged_replace_here) {
                        staged_inner_backups.emplace_back(std::move(backup_path), dest_item);
                    }
                } else if (staged_replace_here) {
                    // Directory already existed unexpectedly — restore backup and report error.
                    ::rename(backup_path.c_str(), dest_item.c_str());
                    had_error = true;
                    if (first_error.empty()) first_error = "Destination directory unexpectedly appeared during replace.";
                    it.disable_recursion_pending();
                }
            }
        } else if (st.type() == fs::file_type::symlink || st.type() == fs::file_type::regular) {
            bool skip_item = false;
            bool dest_existed = exists_nofollow(dest_item);
            if (dest_existed) {
                if (on_conflict) {
                    ConflictInfo info;
                    populate_conflict_info(cur_src, dest_item, stop_token, info);
                    auto resolution = on_conflict(info, stop_token);
                    if (stop_token.stop_requested() || resolution == ConflictResolution::Abort) {
                        cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
                        rollback_inner_backups();
                        return {false, "Operation cancelled by user.", {}};
                    }
                    if (resolution == ConflictResolution::Skip) {
                        had_skip = true;
                        skip_item = true;
                    } else if (resolution == ConflictResolution::KeepBoth) {
                        dest_item = FileOperations::get_unique_destination_path(dest_item.parent_path(), dest_item.filename().string());
                        dest_existed = false;
                    }
                }
            }

            if (!skip_item) {
                OperationResult item_res;
                if (st.type() == fs::file_type::symlink) {
                    item_res = copy_symlink_atomic(cur_src, dest_item);
                } else {
                    item_res = copy_regular_file_atomic(cur_src, dest_item, stop_token, on_progress,
                                                        bytes_transferred, total_bytes, start_time,
                                                        items_done, std::max<uint64_t>(1, total_items));
                }
                if (!item_res.success) {
                    if (stop_token.stop_requested()) {
                        cleanup_created_entries(target, target_dir_existed, created_files, created_dirs);
                        rollback_inner_backups();
                        return {false, "Operation cancelled by user.", {}};
                    }
                    had_error = true;
                    if (first_error.empty()) first_error = item_res.error_message;
                } else {
                    ++items_done;
                    if (out_copied_src_files) out_copied_src_files->push_back(cur_src);
                    if (!dest_existed) {
                        created_files.push_back(dest_item);
                    }
                }
            }
        } else {
            // Unsupported special file (FIFO, socket, device node): never silently drop on move.
            had_error = true;
            if (first_error.empty()) first_error = "Unsupported special file in source directory: " + cur_src.filename().string();
        }

        ec.clear();
        it.increment(ec);
        if (ec) {
            had_error = true;
            if (first_error.empty()) first_error = describe_errno(ec.value(), "Cannot read subfolder");
            break;
        }
    }

    if (had_error) {
        rollback_inner_backups();
        if (target_existed_as_file_or_link) {
            std::error_code rm_ec;
            fs::remove_all(target, rm_ec);
        }
        if (out_had_skip) *out_had_skip = had_skip;
        if (out_incomplete) *out_incomplete = true;
        return {false, first_error.empty() ? "Some items could not be copied." : first_error, final_target};
    }

    commit_inner_backups();

    if (target_existed_as_file_or_link) {
        replaced_backup = dest_dir / make_unique_sibling_name(dest_dir, ".tinexus-bak.");
        if (::rename(final_target.c_str(), replaced_backup.c_str()) != 0) {
            const int err = errno;
            std::error_code rm_ec;
            fs::remove_all(target, rm_ec);
            return {false, describe_errno(err, "Failed to replace file with directory"), {}};
        }
        if (::rename(target.c_str(), final_target.c_str()) != 0) {
            const int err = errno;
            ::rename(replaced_backup.c_str(), final_target.c_str());
            std::error_code rm_ec;
            fs::remove_all(target, rm_ec);
            return {false, describe_errno(err, "Failed to commit directory replacement"), {}};
        }
        std::error_code rm_ec;
        fs::remove_all(replaced_backup, rm_ec);
        fsync_dir_best_effort(dest_dir);
    }

    if (out_had_skip) *out_had_skip = had_skip;
    if (out_incomplete) *out_incomplete = had_error || had_skip;
    return {true, "", final_target};
}

} // namespace

fs::path FileOperations::get_unique_destination_path(const fs::path& dest_dir, const std::string& filename) {
    auto path_free = [](const fs::path& p) {
        return !exists_nofollow(p);
    };

    fs::path candidate = dest_dir / filename;
    if (path_free(candidate)) {
        return candidate;
    }

    fs::path file_p(filename);
    std::string stem = file_p.stem().string();
    std::string ext = file_p.extension().string();

    for (int count = 1; count < 100000; ++count) {
        std::string new_name = stem + " (" + std::to_string(count) + ")" + ext;
        candidate = dest_dir / new_name;
        if (path_free(candidate)) {
            return candidate;
        }
    }
    return candidate;
}

OperationResult FileOperations::create_folder(const fs::path& parent_dir, const std::string& base_name) {
    std::error_code ec;
    if (!fs::exists(parent_dir, ec) || !fs::is_directory(parent_dir, ec)) {
        return {false, "Parent directory does not exist or is not a directory.", {}};
    }
    if (base_name.empty() || base_name == "." || base_name == ".." || base_name.find('/') != std::string::npos) {
        return {false, "Invalid folder name.", {}};
    }

    const fs::path base_p(base_name);
    const std::string stem = base_p.stem().string();
    const std::string ext = base_p.extension().string();

    for (int attempt = 0; attempt < 10000; ++attempt) {
        fs::path target = (attempt == 0)
            ? get_unique_destination_path(parent_dir, base_name)
            : (parent_dir / (stem + " (" + std::to_string(attempt) + ")" + ext));
        if (::mkdir(target.c_str(), 0755) == 0) {
            return {true, "", target};
        }
        if (errno == EEXIST) continue;
        return {false, describe_errno(errno, "Cannot create folder"), {}};
    }
    return {false, "Failed to find an unused destination folder name.", {}};
}

OperationResult FileOperations::create_file(const fs::path& parent_dir, const std::string& base_name) {
    std::error_code ec;
    if (!fs::exists(parent_dir, ec) || !fs::is_directory(parent_dir, ec)) {
        return {false, "Parent directory does not exist or is not a directory.", {}};
    }
    if (base_name.empty() || base_name == "." || base_name == ".." || base_name.find('/') != std::string::npos) {
        return {false, "Invalid file name.", {}};
    }

    const fs::path base_p(base_name);
    const std::string stem = base_p.stem().string();
    const std::string ext = base_p.extension().string();

    for (int attempt = 0; attempt < 10000; ++attempt) {
        fs::path target = (attempt == 0)
            ? get_unique_destination_path(parent_dir, base_name)
            : (parent_dir / (stem + " (" + std::to_string(attempt) + ")" + ext));

        const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd >= 0) {
            ::close(fd);
            return {true, "", target};
        }
        if (errno == EEXIST) continue;
        return {false, describe_errno(errno, "Failed to create file"), {}};
    }

    return {false, "Failed to find an unused destination file name.", {}};
}

OperationResult FileOperations::rename_path(const fs::path& old_path, const std::string& new_name) {
    if (!exists_nofollow(old_path)) {
        return {false, "Source item does not exist.", {}};
    }

    if (new_name.empty() || new_name == "." || new_name == ".." ||
        new_name.find('/') != std::string::npos || new_name.find('\0') != std::string::npos) {
        return {false, "Invalid file name.", {}};
    }

    fs::path target = old_path.parent_path() / new_name;
    const int rerr = rename_noreplace(old_path, target);
    if (rerr != 0) {
        return {false, describe_errno(rerr, "Failed to rename"), {}};
    }

    return {true, "", target};
}

uint64_t FileOperations::compute_tree_size(const fs::path& path, std::stop_token stop_token) {
    std::error_code ec;
    const auto st = fs::symlink_status(path, ec);
    if (ec || st.type() == fs::file_type::not_found) return 0;
    if (st.type() == fs::file_type::symlink) return 0;
    if (st.type() != fs::file_type::directory) {
        const auto sz = fs::file_size(path, ec);
        return ec ? 0 : sz;
    }

    uint64_t total = 0;
    for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        if (stop_token.stop_requested()) break;
        std::error_code entry_ec;
        const auto est = fs::symlink_status(it->path(), entry_ec);
        if (!entry_ec && est.type() == fs::file_type::regular) {
            const auto sz = fs::file_size(it->path(), entry_ec);
            if (!entry_ec) total += sz;
        }
    }
    return total;
}

void FileOperations::compute_dir_stats(const fs::path& path, uint64_t& out_count, uint64_t& out_size, std::stop_token stop_token) {
    out_count = 0;
    out_size = 0;
    std::error_code ec;
    if (!is_dir_nofollow(path)) return;

    for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        if (stop_token.stop_requested()) break;
        ++out_count;
        std::error_code entry_ec;
        const auto est = fs::symlink_status(it->path(), entry_ec);
        if (!entry_ec && est.type() == fs::file_type::regular) {
            const auto sz = fs::file_size(it->path(), entry_ec);
            if (!entry_ec) out_size += sz;
        }
    }
}

OperationResult FileOperations::copy_path_streaming(
    const fs::path& src,
    const fs::path& dest_dir,
    std::stop_token stop_token,
    ProgressCallback on_progress,
    ConflictCallback on_conflict
) {
    return copy_path_internal(src, dest_dir, stop_token, on_progress, on_conflict, nullptr, nullptr, nullptr);
}

OperationResult FileOperations::copy_path(const fs::path& src, const fs::path& dest_dir) {
    return copy_path_streaming(src, dest_dir);
}

OperationResult FileOperations::move_path(
    const fs::path& src,
    const fs::path& dest_dir,
    std::stop_token stop_token,
    ProgressCallback on_progress,
    ConflictCallback on_conflict
) {
    std::error_code ec;
    const auto src_st = fs::symlink_status(src, ec);
    if (ec || src_st.type() == fs::file_type::not_found) {
        return {false, "Source item does not exist.", {}};
    }
    if (!fs::is_directory(dest_dir, ec)) {
        return {false, "Destination is not a directory.", {}};
    }

    const bool is_dir = (src_st.type() == fs::file_type::directory);
    if (is_dir && is_same_or_descendant_dir(src, dest_dir)) {
        return {false, "Cannot move or copy a folder into itself or one of its subfolders.", {}};
    }

    fs::path target = dest_dir / src.filename();
    bool had_conflict_replace = false;

    if (exists_nofollow(target)) {
        if (is_same_inode_nofollow(src, target)) {
            return {true, "", target};
        }
        const bool dest_is_dir = is_dir_nofollow(target);
        if (!(is_dir && dest_is_dir)) {
            if (on_conflict) {
                ConflictInfo info;
                populate_conflict_info(src, target, stop_token, info);
                auto resolution = on_conflict(info, stop_token);
                if (stop_token.stop_requested() || resolution == ConflictResolution::Abort) {
                    return {false, "Operation cancelled by user.", {}};
                }
                if (resolution == ConflictResolution::Skip) {
                    return {true, "Skipped by user.", target};
                }
                if (resolution == ConflictResolution::KeepBoth) {
                    target = get_unique_destination_path(dest_dir, src.filename().string());
                } else if (resolution == ConflictResolution::Replace) {
                    had_conflict_replace = true;
                }
            } else {
                target = get_unique_destination_path(dest_dir, src.filename().string());
            }
        }
    }

    // Same-filesystem rename keeps target intact on failure; for type-mismatch Replace
    // (dir <-> non-dir), swap via a reversible backup instead of deleting target first.
    const bool type_mismatch_replace = had_conflict_replace && exists_nofollow(target) &&
                                       (is_dir != is_dir_nofollow(target));
    fs::path backup;
    if (type_mismatch_replace) {
        backup = dest_dir / make_unique_sibling_name(dest_dir, ".tinexus-bak.");
        if (::rename(target.c_str(), backup.c_str()) != 0) {
            return {false, describe_errno(errno, "Failed to replace existing item"), {}};
        }
    }

    ec.clear();
    if (!(is_dir && is_dir_nofollow(target))) {
        fs::rename(src, target, ec);
        if (!ec) {
            if (!backup.empty()) {
                std::error_code rm_ec;
                fs::remove_all(backup, rm_ec);
            }
            return {true, "", target};
        }
        // Restore backup immediately before falling back or returning error.
        if (!backup.empty()) {
            ::rename(backup.c_str(), target.c_str());
            backup.clear();
        }
    } else {
        // Directory-over-directory merge must copy/merge across entries.
        ec = std::make_error_code(std::errc::cross_device_link);
    }

    // Only cross-filesystem fallback (EXDEV) or directory merge copies then deletes src.
    if (ec != std::errc::cross_device_link) {
        return {false, describe_errno(ec.value(), "Failed to move"), {}};
    }

    bool had_skip = false;
    bool incomplete = false;
    std::vector<fs::path> copied_src_files;
    std::vector<fs::path> copied_src_dirs;
    auto copy_res = copy_path_internal(src, dest_dir, stop_token, on_progress, on_conflict,
                                       &target, &had_skip, &incomplete,
                                       &copied_src_files, &copied_src_dirs);
    if (!copy_res.success) {
        return copy_res;
    }
    if (had_skip || incomplete) {
        // NEVER delete source when any item was skipped, unreadable, or unverified!
        return {false, "Some items were skipped or could not be copied; source was kept intact.", copy_res.resulting_path};
    }

    // Remove only the entries that were actually copied; files added mid-copy stay intact.
    std::error_code rm_ec;
    bool had_leftover = false;
    for (auto rit = copied_src_files.rbegin(); rit != copied_src_files.rend(); ++rit) {
        rm_ec.clear();
        fs::remove(*rit, rm_ec);
        if (rm_ec && rm_ec != std::errc::no_such_file_or_directory) {
            return {false, describe_errno(rm_ec.value(), "Copied successfully, but failed to remove source file"), copy_res.resulting_path};
        }
    }
    for (auto rit = copied_src_dirs.rbegin(); rit != copied_src_dirs.rend(); ++rit) {
        rm_ec.clear();
        if (!fs::remove(*rit, rm_ec)) {
            if (rm_ec == std::errc::directory_not_empty) {
                had_leftover = true;
            }
        }
    }
    if (is_dir_nofollow(src)) {
        rm_ec.clear();
        if (!fs::remove(src, rm_ec) && rm_ec == std::errc::directory_not_empty) {
            had_leftover = true;
        }
    }
    if (had_leftover) {
        return {false, "Copied successfully, but new files appeared in source folder; source was kept.", copy_res.resulting_path};
    }
    return copy_res;
}

OperationResult FileOperations::trash_path(const fs::path& path) {
    if (!exists_nofollow(path)) {
        return {false, "Target item does not exist.", {}};
    }

    fs::path trashed_target;
    bool ok = TrashManager::instance().move_to_trash(path, &trashed_target);
    if (!ok) {
        return {false, "Failed to move item to trash (permission denied or I/O error).", {}};
    }

    if (trashed_target.empty()) {
        trashed_target = TrashManager::instance().get_trash_dir() / "files" / path.filename();
    }
    return {true, "", trashed_target};
}

namespace detail {

OperationResult move_path_exact_verified(const fs::path& src, const fs::path& exact_target) {
    std::error_code ec;
    const auto src_st = fs::symlink_status(src, ec);
    if (ec || src_st.type() == fs::file_type::not_found) {
        return {false, "Source item does not exist.", {}};
    }
    if (exists_nofollow(exact_target)) {
        return {false, "Destination already exists.", {}};
    }
    const fs::path dest_dir = exact_target.parent_path();
    if (dest_dir.empty() || !fs::is_directory(dest_dir, ec)) {
        return {false, "Destination directory does not exist.", {}};
    }
    if (src_st.type() == fs::file_type::directory && is_same_or_descendant_dir(src, dest_dir)) {
        return {false, "Cannot move a folder into itself or one of its subfolders.", {}};
    }

    bool had_skip = false;
    bool incomplete = false;
    std::vector<fs::path> copied_src_files;
    std::vector<fs::path> copied_src_dirs;
    auto copy_res = copy_path_internal(src, dest_dir, {}, nullptr, nullptr,
                                       &exact_target, &had_skip, &incomplete,
                                       &copied_src_files, &copied_src_dirs);
    if (!copy_res.success) {
        return copy_res;
    }
    if (had_skip || incomplete) {
        return {false, "Some items were skipped or could not be copied; source was kept intact.", copy_res.resulting_path};
    }

    std::error_code rm_ec;
    bool had_leftover = false;
    for (auto rit = copied_src_files.rbegin(); rit != copied_src_files.rend(); ++rit) {
        rm_ec.clear();
        fs::remove(*rit, rm_ec);
        if (rm_ec && rm_ec != std::errc::no_such_file_or_directory) {
            return {false, describe_errno(rm_ec.value(), "Copied successfully, but failed to remove source file"), copy_res.resulting_path};
        }
    }
    for (auto rit = copied_src_dirs.rbegin(); rit != copied_src_dirs.rend(); ++rit) {
        rm_ec.clear();
        if (!fs::remove(*rit, rm_ec) && rm_ec == std::errc::directory_not_empty) had_leftover = true;
    }
    if (is_dir_nofollow(src)) {
        rm_ec.clear();
        if (!fs::remove(src, rm_ec) && rm_ec == std::errc::directory_not_empty) had_leftover = true;
    }
    if (had_leftover) {
        return {false, "Copied successfully, but new files appeared in source folder; source was kept.", copy_res.resulting_path};
    }
    return copy_res;
}

} // namespace detail

} // namespace tinexus::files
