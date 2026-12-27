// SPDX-License-Identifier: Apache-2.0
#ifndef TINEXUS_COMMON_ATOMIC_FILE_HPP
#define TINEXUS_COMMON_ATOMIC_FILE_HPP

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace tinexus::common {

namespace detail {

class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) noexcept : m_fd(fd) {}
    ~ScopedFd() noexcept { reset(); }

    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;

    ScopedFd(ScopedFd&& other) noexcept : m_fd(other.release()) {}
    ScopedFd& operator=(ScopedFd&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    [[nodiscard]] int get() const noexcept { return m_fd; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_fd >= 0; }

    int release() noexcept {
        const int fd = m_fd;
        m_fd = -1;
        return fd;
    }

    void reset(int new_fd = -1) noexcept {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        m_fd = new_fd;
    }

private:
    int m_fd{-1};
};

inline bool write_all(int fd, std::string_view data) noexcept {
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

inline void set_errno_message(std::string* error_out, const char* step, int err) {
    if (!error_out) return;
    *error_out = std::string(step) + ": " + std::strerror(err);
}

} // namespace detail

/**
 * @brief Atomically writes content to target_path using a cross-process sidecar
 *        flock lock and a unique same-directory temp file (mkostemp -> write ->
 *        fchmod -> fsync -> close -> rename -> dir fsync).
 *
 * The sidecar "<target_path>.lock" file is intentionally never unlinked so
 * concurrent processes always synchronize on the same inode. Because flock(2)
 * locks are per open file description, this also serializes concurrent threads
 * within the same process.
 */
inline bool write_file_atomic_locked(const std::filesystem::path& target_path,
                                     std::string_view content,
                                     std::string* error_out = nullptr,
                                     mode_t file_mode = 0644) {
    if (target_path.empty() || target_path.filename().empty()) {
        if (error_out) *error_out = "invalid target path: empty";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path parent = target_path.parent_path();
    const std::filesystem::path dir_path = parent.empty() ? std::filesystem::path(".") : parent;
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            if (error_out) *error_out = "create_directories failed: " + ec.message();
            return false;
        }
    }

    const std::string lock_path = target_path.string() + ".lock";
    detail::ScopedFd lock_fd(::open(lock_path.c_str(),
                                    O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC,
                                    0600));
    if (!lock_fd) {
        detail::set_errno_message(error_out, "open lock file failed", errno);
        return false;
    }

    while (::flock(lock_fd.get(), LOCK_EX) != 0) {
        if (errno == EINTR) continue;
        detail::set_errno_message(error_out, "flock failed", errno);
        return false;
    }

    struct LockGuard {
        int fd;
        ~LockGuard() noexcept {
            if (fd >= 0) {
                while (::flock(fd, LOCK_UN) != 0 && errno == EINTR) {}
            }
        }
    } lock_guard{lock_fd.get()};

    const std::string tmpl_str = target_path.string() + ".tmp.XXXXXX";
    std::vector<char> tmpl(tmpl_str.begin(), tmpl_str.end());
    tmpl.push_back('\0');

    detail::ScopedFd tmp_fd(::mkostemp(tmpl.data(), O_CLOEXEC));
    if (!tmp_fd) {
        detail::set_errno_message(error_out, "mkostemp failed", errno);
        return false;
    }

    struct TempCleanup {
        const char* path{nullptr};
        bool armed{true};
        ~TempCleanup() noexcept {
            if (armed && path) {
                ::unlink(path);
            }
        }
    } cleanup{tmpl.data(), true};

    if (!detail::write_all(tmp_fd.get(), content)) {
        detail::set_errno_message(error_out, "write temp file failed", errno);
        tmp_fd.reset();
        return false;
    }

    // Never allow world-writable config files.
    const mode_t safe_mode = file_mode & static_cast<mode_t>(0644);
    if (::fchmod(tmp_fd.get(), safe_mode) != 0) {
        detail::set_errno_message(error_out, "fchmod temp file failed", errno);
        tmp_fd.reset();
        return false;
    }

    if (::fsync(tmp_fd.get()) != 0) {
        detail::set_errno_message(error_out, "fsync temp file failed", errno);
        tmp_fd.reset();
        return false;
    }

    const int raw_fd = tmp_fd.release();
    if (::close(raw_fd) != 0) {
        detail::set_errno_message(error_out, "close temp file failed", errno);
        return false;
    }

    if (::rename(tmpl.data(), target_path.c_str()) != 0) {
        detail::set_errno_message(error_out, "atomic rename failed", errno);
        return false;
    }
    cleanup.armed = false;

    // Best-effort directory fsync so the directory entry update is durable.
    detail::ScopedFd dir_fd(::open(dir_path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (dir_fd) {
        ::fsync(dir_fd.get());
    }

    return true;
}

} // namespace tinexus::common

#endif // TINEXUS_COMMON_ATOMIC_FILE_HPP
