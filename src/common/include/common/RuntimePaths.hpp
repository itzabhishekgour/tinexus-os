// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <pwd.h>
#include <string>
#include <string_view>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

namespace tinexus::common {

class RuntimePaths {
public:
    /**
     * @brief Resolve the current effective user's home directory via HOME or getpwuid_r().
     */
    static inline std::string get_home_dir() noexcept {
        const char* home = ::getenv("HOME");
        if (home && *home != '\0') {
            return std::string(home);
        }
        struct passwd pwd{};
        struct passwd* res = nullptr;
        char buf[4096]{};
        if (::getpwuid_r(::geteuid(), &pwd, buf, sizeof(buf), &res) == 0 && res &&
            res->pw_dir && res->pw_dir[0] != '\0') {
            return std::string(res->pw_dir);
        }
        return {};
    }

    /**
     * @brief Get the user runtime directory ($XDG_RUNTIME_DIR or /run/user/<uid>).
     */
    static inline std::string get_user_runtime_dir() noexcept {
        const char* xdg = ::getenv("XDG_RUNTIME_DIR");
        if (xdg && *xdg != '\0') {
            return std::string(xdg);
        }
        return "/run/user/" + std::to_string(::getuid());
    }

    /**
     * @brief Get the base Tinexus runtime directory ($XDG_RUNTIME_DIR/tinexus or /run/user/<uid>/tinexus).
     */
    static inline std::string get_runtime_dir() noexcept {
        return get_user_runtime_dir() + "/tinexus";
    }

    /**
     * @brief Path to the compositor command FIFO.
     */
    static inline std::string get_comp_fifo_path() noexcept {
        return get_runtime_dir() + "/comp-cmd.fifo";
    }

    /**
     * @brief Path to the compositor request/reply control socket (0600).
     */
    static inline std::string get_comp_ctl_socket_path() noexcept {
        return get_runtime_dir() + "/comp-ctl.sock";
    }

    /**
     * @brief Path to the tinexus-ipcd UNIX domain socket.
     */
    static inline std::string get_ipc_socket_path() noexcept {
        return get_runtime_dir() + "/ipc.sock";
    }

    /**
     * @brief Path to the single-instance flock lock file for a given app_id.
     */
    static inline std::string get_app_lock_path(std::string_view app_id) noexcept {
        return get_runtime_dir() + "/" + std::string(app_id) + ".lock";
    }

    /**
     * @brief Ensures a directory exists as a real UID-owned directory with mode 0700.
     */
    static inline bool ensure_private_dir(const std::string& dir) noexcept {
        if (dir.empty()) return false;
        std::error_code ec;
        struct stat st {};
        if (::lstat(dir.c_str(), &st) == 0) {
            if (!S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
                return false;
            }
            if (::chmod(dir.c_str(), 0700) != 0) {
                return false;
            }
            return true;
        }
        if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) {
            std::filesystem::create_directories(dir, ec);
            if (ec) {
                return false;
            }
        }
        if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
            return false;
        }
        return ::chmod(dir.c_str(), 0700) == 0;
    }

    /**
     * @brief Ensures that the Tinexus runtime directory exists with safe 0700 permissions.
     */
    static inline bool ensure_runtime_dir() noexcept {
        const std::string base = get_user_runtime_dir();
        if (!ensure_private_dir(base)) {
            return false;
        }
        return ensure_private_dir(get_runtime_dir());
    }

    /**
     * @brief Ensures a 0700 subdirectory inside the Tinexus runtime directory exists.
     */
    static inline std::string ensure_secure_subdir(std::string_view subdir) noexcept {
        if (subdir.empty() || subdir.find('/') != std::string_view::npos || subdir == "." || subdir == "..") {
            return {};
        }
        if (!ensure_runtime_dir()) {
            return {};
        }
        std::string sub = get_runtime_dir() + "/" + std::string(subdir);
        if (!ensure_private_dir(sub)) {
            return {};
        }
        return sub;
    }

    static inline std::string get_render_out_dir() noexcept {
        const char* override_dir = ::getenv("TINEXUS_RENDER_OUT_DIR");
        std::string out_dir;
        if (override_dir && *override_dir != '\0') {
            out_dir = override_dir;
        } else {
            out_dir = get_user_runtime_dir() + "/tinexus-render-tests";
        }
        if (!ensure_private_dir(out_dir)) {
            const char* xdg = ::getenv("XDG_RUNTIME_DIR");
            if ((!override_dir || *override_dir == '\0') && (!xdg || *xdg == '\0')) {
                out_dir = "/tmp/tinexus-render-tests-" + std::to_string(::getuid());
                if (!ensure_private_dir(out_dir)) {
                    return {};
                }
                return out_dir;
            }
            return {};
        }
        return out_dir;
    }

    /**
     * @brief Requests the active compositor to enter fail-closed lock state via comp-cmd.fifo.
     */
    static inline bool request_compositor_lock() noexcept {
        const std::string fifo = get_comp_fifo_path();
        if (fifo.empty()) {
            return false;
        }
        struct stat st{};
        if (::lstat(fifo.c_str(), &st) != 0 || !S_ISFIFO(st.st_mode) || st.st_uid != ::getuid()) {
            return false;
        }
        int fd = ::open(fifo.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            return false;
        }
        static constexpr const char kCmd[] = "lock\n";
        const ssize_t n = ::write(fd, kCmd, sizeof(kCmd) - 1);
        ::close(fd);
        return n == static_cast<ssize_t>(sizeof(kCmd) - 1);
    }

    /**
     * @brief Path to the compositor runtime blur state file ("1" only when GLES2 Dual-Kawase init succeeded).
     */
    static inline std::string get_compositor_blur_state_path() noexcept {
        return get_runtime_dir() + "/compositor_blur_active";
    }

    /**
     * @brief Opens a regular file atomically with O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC.
     */
    static inline int open_exclusive_file(const std::string& path,
                                          mode_t mode = 0600,
                                          int access_flags = O_WRONLY) noexcept {
        if (path.empty()) {
            errno = EINVAL;
            return -1;
        }
        return ::open(path.c_str(), access_flags | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    }
};

} // namespace tinexus::common
