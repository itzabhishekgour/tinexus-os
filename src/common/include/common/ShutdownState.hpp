// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::common::shutdown_state {

inline constexpr int64_t kUiPowerMarkerMaxAgeMs = 10000;
inline constexpr int64_t kOpenWindowCountMaxAgeMs = 2000;

[[nodiscard]] inline int64_t steady_now_ms() noexcept {
    struct timespec ts{};
    if (::clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return static_cast<int64_t>(ts.tv_sec) * 1000 + static_cast<int64_t>(ts.tv_nsec) / 1000000;
}

[[nodiscard]] inline std::string read_boot_id() {
    std::ifstream in("/proc/sys/kernel/random/boot_id");
    if (!in.is_open()) return {};
    std::string id;
    std::getline(in, id);
    while (!id.empty() && std::isspace(static_cast<unsigned char>(id.back()))) {
        id.pop_back();
    }
    return id;
}

[[nodiscard]] inline std::filesystem::path ui_power_action_path(const std::filesystem::path& runtime_dir) {
    return runtime_dir / "tinexus" / "ui-power-action";
}

[[nodiscard]] inline std::filesystem::path open_window_count_path(const std::filesystem::path& runtime_dir) {
    return runtime_dir / "tinexus" / "open-window-count";
}

inline bool write_state_atomic(const std::filesystem::path& target, const std::string& body) noexcept {
    try {
        std::error_code ec;
        const auto parent = target.parent_path();
        if (!parent.empty()) {
            std::filesystem::create_directories(parent, ec);
            if (ec) return false;
            ::chmod(parent.c_str(), 0700);
        }
        const std::filesystem::path tmp =
            target.string() + ".tmp." + std::to_string(::getpid());
        ::unlink(tmp.c_str());
        const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0) return false;

        const char* p = body.data();
        size_t rem = body.size();
        while (rem > 0) {
            const ssize_t n = ::write(fd, p, rem);
            if (n < 0) {
                if (errno == EINTR) continue;
                ::close(fd);
                ::unlink(tmp.c_str());
                return false;
            }
            p += n;
            rem -= static_cast<size_t>(n);
        }
        const bool synced = (::fsync(fd) == 0);
        ::close(fd);
        if (!synced || ::rename(tmp.c_str(), target.c_str()) != 0) {
            ::unlink(tmp.c_str());
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

[[nodiscard]] inline bool read_state_lines(const std::filesystem::path& target,
                                           std::string& out_boot_id,
                                           int64_t& out_ts_ms,
                                           std::string& out_value) noexcept {
    try {
        struct stat st{};
        if (::lstat(target.c_str(), &st) != 0) return false;
        if (!S_ISREG(st.st_mode)) return false;
        if (st.st_uid != ::geteuid()) return false;
        if (st.st_size <= 0 || st.st_size > 256) return false;

        const int fd = ::open(target.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) return false;
        std::string buf(static_cast<size_t>(st.st_size), '\0');
        const ssize_t n = ::read(fd, buf.data(), buf.size());
        ::close(fd);
        if (n <= 0) return false;
        buf.resize(static_cast<size_t>(n));

        std::istringstream in(buf);
        std::string ts_str;
        if (!std::getline(in, out_boot_id) ||
            !std::getline(in, ts_str) ||
            !std::getline(in, out_value)) {
            return false;
        }
        try {
            size_t pos = 0;
            out_ts_ms = std::stoll(ts_str, &pos);
            if (pos != ts_str.size()) return false;
        } catch (...) {
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

inline bool write_ui_power_action_marker(const std::filesystem::path& runtime_dir,
                                         const std::string& action,
                                         int64_t now_ms = -1) noexcept {
    if (runtime_dir.empty()) return false;
    const int64_t ts = (now_ms >= 0) ? now_ms : steady_now_ms();
    const std::string boot = read_boot_id();
    if (boot.empty()) return false;
    return write_state_atomic(ui_power_action_path(runtime_dir),
                              boot + "\n" + std::to_string(ts) + "\n" + action + "\n");
}

inline void clear_ui_power_action_marker(const std::filesystem::path& runtime_dir) noexcept {
    if (runtime_dir.empty()) return;
    std::error_code ec;
    std::filesystem::remove(ui_power_action_path(runtime_dir), ec);
}

[[nodiscard]] inline bool is_ui_power_action_active(const std::filesystem::path& runtime_dir,
                                                    int64_t now_ms = -1) noexcept {
    if (runtime_dir.empty()) return false;
    std::string boot;
    std::string action;
    int64_t ts = 0;
    if (!read_state_lines(ui_power_action_path(runtime_dir), boot, ts, action)) return false;
    if (boot != read_boot_id()) return false;
    if (action != "shutdown" && action != "reboot") return false;
    const int64_t cur = (now_ms >= 0) ? now_ms : steady_now_ms();
    return cur >= ts && (cur - ts) <= kUiPowerMarkerMaxAgeMs;
}

inline bool write_open_window_count(const std::filesystem::path& runtime_dir,
                                    int count,
                                    int64_t now_ms = -1) noexcept {
    if (runtime_dir.empty() || count < 0) return false;
    const int64_t ts = (now_ms >= 0) ? now_ms : steady_now_ms();
    const std::string boot = read_boot_id();
    if (boot.empty()) return false;
    return write_state_atomic(open_window_count_path(runtime_dir),
                              boot + "\n" + std::to_string(ts) + "\n" + std::to_string(count) + "\n");
}

inline void clear_open_window_count(const std::filesystem::path& runtime_dir) noexcept {
    if (runtime_dir.empty()) return;
    std::error_code ec;
    std::filesystem::remove(open_window_count_path(runtime_dir), ec);
}

/**
 * @brief Returns fresh open-window count (>= 0), or -1 if missing, corrupt,
 *        symlinked, wrong boot_id, or stale (> kOpenWindowCountMaxAgeMs).
 */
[[nodiscard]] inline int read_open_window_count(const std::filesystem::path& runtime_dir,
                                                int64_t now_ms = -1) noexcept {
    if (runtime_dir.empty()) return -1;
    std::string boot;
    std::string val;
    int64_t ts = 0;
    if (!read_state_lines(open_window_count_path(runtime_dir), boot, ts, val)) return -1;
    if (boot != read_boot_id()) return -1;
    const int64_t cur = (now_ms >= 0) ? now_ms : steady_now_ms();
    if (cur < ts || (cur - ts) > kOpenWindowCountMaxAgeMs) return -1;
    try {
        size_t pos = 0;
        const int c = std::stoi(val, &pos);
        if (pos != val.size() || c < 0) return -1;
        return c;
    } catch (...) {
        return -1;
    }
}

} // namespace tinexus::common::shutdown_state
