// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace tinexus::lock {

/**
 * @brief In-process lock screen authentication backoff limiter (pure C++20, no Qt).
 *
 * Allows the first two consecutive failures immediately, then applies an exponential
 * cooldown starting on the 3rd failure: 2 s, 4 s, 8 s, 16 s, capped at 30 s.
 * Blocked attempts never call PAM, never increment the failure count, and never
 * extend the active cooldown window.
 */
class AttemptLimiter {
public:
    static constexpr std::array<int64_t, 5> kBackoffScheduleMs{
        2000, 4000, 8000, 16000, 30000
    };
    static constexpr int64_t kMaxDelayMs = 30000;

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
        ++m_consecutive_failures;
        if (m_consecutive_failures < 3) {
            m_locked_until_ms = 0;
            return 0;
        }
        const std::size_t idx = std::min<std::size_t>(
            static_cast<std::size_t>(m_consecutive_failures - 3),
            kBackoffScheduleMs.size() - 1);
        const int64_t delay_ms = std::min(kBackoffScheduleMs[idx], kMaxDelayMs);
        m_locked_until_ms = now_ms + delay_ms;
        return delay_ms;
    }

    void record_success() noexcept {
        m_consecutive_failures = 0;
        m_locked_until_ms = 0;
    }

private:
    int m_consecutive_failures{0};
    int64_t m_locked_until_ms{0};
};

} // namespace tinexus::lock
