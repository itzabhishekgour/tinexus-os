// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::lock {

/**
 * @brief Lock screen authentication backoff limiter (pure C++20, no Qt).
 *
 * Allows the first two consecutive failures immediately, then applies an exponential
 * cooldown starting on the 3rd failure: 2 s, 4 s, 8 s, 16 s, capped at 30 s.
 * Optionally persists state under `${XDG_RUNTIME_DIR}/tinexus/lock-attempts.state`
 * (0600, boot_id-scoped, CLOCK_MONOTONIC) so restarting `tinexus-lock` preserves
 * the active count/cooldown. Any read/write/validation error falls back safely to
 * in-memory limiting, and deadlines are strictly clamped to `now + 30 s` so a user
 * can never be permanently locked out.
 */
class AttemptLimiter {
public:
    static constexpr std::array<int64_t, 5> kBackoffScheduleMs{
        2000, 4000, 8000, 16000, 30000
    };
    static constexpr int64_t kMaxDelayMs = 30000;
    static constexpr int kMaxPersistedFailures = 1000;
    static constexpr std::uintmax_t kMaxStateFileBytes = 1024;

    static std::filesystem::path default_state_path() {
        const char* xdg = std::getenv("XDG_RUNTIME_DIR");
        if (!xdg || xdg[0] == '\0') {
            return {};
        }
        return std::filesystem::path(xdg) / "tinexus" / "lock-attempts.state";
    }

    static std::string read_boot_id() {
        std::ifstream in("/proc/sys/kernel/random/boot_id");
        if (!in.is_open()) {
            return {};
        }
        std::string id;
        std::getline(in, id);
        while (!id.empty() && std::isspace(static_cast<unsigned char>(id.back()))) {
            id.pop_back();
        }
        return id;
    }

    void configure_persistence(std::filesystem::path state_path, std::string boot_id) {
        m_state_path = std::move(state_path);
        m_boot_id = std::move(boot_id);
    }

    bool load_state(int64_t now_mono_ms) {
        if (m_state_path.empty() || m_boot_id.empty()) {
            return false;
        }

        struct stat st{};
        if (::lstat(m_state_path.c_str(), &st) != 0) {
            return false;
        }
        if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
            // Never follow symlinks or remove non-regular paths.
            return false;
        }
        if ((st.st_mode & 0077) != 0 ||
            st.st_uid != ::geteuid() ||
            static_cast<std::uintmax_t>(st.st_size) > kMaxStateFileBytes) {
            ::unlink(m_state_path.c_str());
            reset_memory();
            return false;
        }

        const int fd = ::open(m_state_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            return false;
        }
        std::string content;
        content.resize(static_cast<size_t>(std::max<off_t>(0, st.st_size)));
        size_t total = 0;
        while (total < content.size()) {
            const ssize_t n = ::read(fd, content.data() + total, content.size() - total);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            total += static_cast<size_t>(n);
        }
        ::close(fd);
        content.resize(total);

        bool saw_v = false;
        bool saw_boot = false;
        bool saw_failures = false;
        bool saw_locked_until = false;
        std::string file_boot_id;
        int64_t parsed_failures = -1;
        int64_t parsed_locked_until = -1;

        auto parse_i64 = [](std::string_view sv, int64_t& out) -> bool {
            if (sv.empty()) return false;
            int64_t val = 0;
            const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), val);
            if (res.ec != std::errc{} || res.ptr != sv.data() + sv.size()) {
                return false;
            }
            out = val;
            return true;
        };

        size_t pos = 0;
        while (pos < content.size()) {
            const size_t nl = content.find('\n', pos);
            std::string_view line = (nl == std::string::npos)
                ? std::string_view(content).substr(pos)
                : std::string_view(content).substr(pos, nl - pos);
            pos = (nl == std::string::npos) ? content.size() : (nl + 1);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            if (line.empty()) continue;

            const size_t eq = line.find('=');
            if (eq == std::string_view::npos) {
                ::unlink(m_state_path.c_str());
                reset_memory();
                return false;
            }
            const std::string_view key = line.substr(0, eq);
            const std::string_view val = line.substr(eq + 1);
            if (key == "v") {
                if (saw_v || val != "1") {
                    ::unlink(m_state_path.c_str());
                    reset_memory();
                    return false;
                }
                saw_v = true;
            } else if (key == "boot_id") {
                if (saw_boot || val.empty()) {
                    ::unlink(m_state_path.c_str());
                    reset_memory();
                    return false;
                }
                file_boot_id.assign(val);
                saw_boot = true;
            } else if (key == "failures") {
                if (saw_failures || !parse_i64(val, parsed_failures) ||
                    parsed_failures < 0 || parsed_failures > kMaxPersistedFailures) {
                    ::unlink(m_state_path.c_str());
                    reset_memory();
                    return false;
                }
                saw_failures = true;
            } else if (key == "locked_until_mono_ms") {
                if (saw_locked_until || !parse_i64(val, parsed_locked_until) ||
                    parsed_locked_until < 0) {
                    ::unlink(m_state_path.c_str());
                    reset_memory();
                    return false;
                }
                saw_locked_until = true;
            } else {
                ::unlink(m_state_path.c_str());
                reset_memory();
                return false;
            }
        }

        if (!saw_v || !saw_boot || !saw_failures || !saw_locked_until ||
            file_boot_id != m_boot_id) {
            ::unlink(m_state_path.c_str());
            reset_memory();
            return false;
        }

        m_consecutive_failures = static_cast<int>(parsed_failures);
        const int64_t max_deadline = (now_mono_ms <= std::numeric_limits<int64_t>::max() - kMaxDelayMs)
            ? (now_mono_ms + kMaxDelayMs)
            : std::numeric_limits<int64_t>::max();
        if (parsed_locked_until > max_deadline) {
            // Clamp out-of-range future deadlines strictly to now + 30 s.
            m_locked_until_ms = max_deadline;
        } else if (parsed_locked_until <= now_mono_ms) {
            m_locked_until_ms = 0;
        } else {
            m_locked_until_ms = parsed_locked_until;
        }
        return true;
    }

    [[nodiscard]] bool is_blocked(int64_t now_ms) const noexcept {
        return now_ms < m_locked_until_ms;
    }

    [[nodiscard]] int64_t remaining_ms(int64_t now_ms) const noexcept {
        return (now_ms < m_locked_until_ms) ? (m_locked_until_ms - now_ms) : 0;
    }

    [[nodiscard]] int remaining_seconds(int64_t now_ms) const noexcept {
        const int64_t rem = remaining_ms(now_ms);
        return (rem > 0) ? static_cast<int>((rem + 999) / 1000) : 0;
    }

    [[nodiscard]] int consecutive_failures() const noexcept {
        return m_consecutive_failures;
    }

    [[nodiscard]] int64_t locked_until_ms() const noexcept {
        return m_locked_until_ms;
    }

    [[nodiscard]] bool can_attempt(int64_t now_ms) const noexcept {
        return !is_blocked(now_ms);
    }

    /**
     * @brief Records a failed authentication attempt at `now_ms`.
     * @return Cooldown duration applied in ms (0 for failures 1-2, then 2s..30s).
     *         If called while an active block is still in effect, returns the
     *         remaining block without modifying failure count or deadline.
     */
    int64_t record_failure(int64_t now_ms) noexcept {
        if (is_blocked(now_ms)) {
            return remaining_ms(now_ms);
        }
        if (m_consecutive_failures < kMaxPersistedFailures) {
            ++m_consecutive_failures;
        }
        int64_t delay_ms = 0;
        if (m_consecutive_failures < 3) {
            m_locked_until_ms = 0;
        } else {
            const std::size_t idx = std::min<std::size_t>(
                static_cast<std::size_t>(m_consecutive_failures - 3),
                kBackoffScheduleMs.size() - 1);
            delay_ms = std::min(kBackoffScheduleMs[idx], kMaxDelayMs);
            m_locked_until_ms = (now_ms <= std::numeric_limits<int64_t>::max() - delay_ms)
                ? (now_ms + delay_ms)
                : std::numeric_limits<int64_t>::max();
        }
        try_save_state(now_ms);
        return delay_ms;
    }

    void record_success() noexcept {
        reset_memory();
        if (!m_state_path.empty()) {
            struct stat st{};
            if (::lstat(m_state_path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                ::unlink(m_state_path.c_str());
            }
        }
    }

private:
    void reset_memory() noexcept {
        m_consecutive_failures = 0;
        m_locked_until_ms = 0;
    }

    void try_save_state(int64_t now_mono_ms) const noexcept {
        if (m_state_path.empty() || m_boot_id.empty()) {
            return;
        }
        try {
            struct stat existing{};
            if (::lstat(m_state_path.c_str(), &existing) == 0 && !S_ISREG(existing.st_mode)) {
                // Never overwrite/replace a symlink or special file.
                return;
            }
            const auto parent = m_state_path.parent_path();
            if (!parent.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(parent, ec);
                if (ec) return;
                ::chmod(parent.c_str(), 0700);
            }

            const int64_t max_deadline = (now_mono_ms <= std::numeric_limits<int64_t>::max() - kMaxDelayMs)
                ? (now_mono_ms + kMaxDelayMs)
                : std::numeric_limits<int64_t>::max();
            const int64_t safe_deadline = std::clamp<int64_t>(m_locked_until_ms, 0, max_deadline);

            const std::string payload =
                "v=1\n"
                "boot_id=" + m_boot_id + "\n"
                "failures=" + std::to_string(std::clamp(m_consecutive_failures, 0, kMaxPersistedFailures)) + "\n"
                "locked_until_mono_ms=" + std::to_string(safe_deadline) + "\n";

            static uint64_t s_seq = 0;
            const std::filesystem::path tmp =
                m_state_path.string() + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(++s_seq);
            ::unlink(tmp.c_str());
            const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0) return;

            size_t written = 0;
            bool ok = true;
            while (written < payload.size()) {
                const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    ok = false;
                    break;
                }
                written += static_cast<size_t>(n);
            }
            if (ok && ::fsync(fd) != 0) ok = false;
            if (::close(fd) != 0) ok = false;
            if (!ok) {
                ::unlink(tmp.c_str());
                return;
            }
            std::error_code rec;
            std::filesystem::rename(tmp, m_state_path, rec);
            if (rec) {
                ::unlink(tmp.c_str());
            }
        } catch (...) {
            // Best-effort persistence: never disrupt in-memory limiting or unlock flow.
        }
    }

    int m_consecutive_failures{0};
    int64_t m_locked_until_ms{0};
    std::filesystem::path m_state_path;
    std::string m_boot_id;
};

} // namespace tinexus::lock
