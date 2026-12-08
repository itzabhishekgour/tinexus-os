// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <sys/types.h>

namespace tinexus::comp {

enum class LockState {
    UNLOCKED,
    LOCKED,
    UNLOCKING
};

/**
 * @brief Fail-closed session lock state machine (pure C++20, no Wayland/Qt deps).
 *
 * Only an authenticated unlock_request(peer_pid == tracked_pid) moves LOCKED to
 * UNLOCKING; surface destruction or client crashes NEVER unlock and instead
 * schedule a bounded backoff respawn.
 */
class LockStateMachine {
public:
    static constexpr std::array<int, 4> kRespawnBackoffsMs{250, 500, 1000, 2000};
    static constexpr int64_t kUnlockTimeoutMs = 1500;

    struct ExitDecision {
        bool should_respawn{false};
        int backoff_ms{0};
        bool finished_unlock{false};
    };

    [[nodiscard]] LockState state() const noexcept { return m_state; }
    [[nodiscard]] bool is_locked() const noexcept { return m_state != LockState::UNLOCKED; }
    [[nodiscard]] bool cover_visible() const noexcept { return m_state != LockState::UNLOCKED; }
    [[nodiscard]] pid_t tracked_pid() const noexcept { return m_tracked_pid; }
    [[nodiscard]] size_t backoff_index() const noexcept { return m_backoff_idx; }
    [[nodiscard]] bool respawn_pending() const noexcept { return m_respawn_pending; }

    // Transitions UNLOCKED -> LOCKED (or cancels UNLOCKING -> LOCKED).
    // Returns true if a transition to LOCKED occurred (caller should ensure cover + spawn client);
    // returns false when already LOCKED (no-op).
    bool request_lock() noexcept {
        if (m_state == LockState::LOCKED) {
            return false;
        }
        m_state = LockState::LOCKED;
        m_unlocking_started_ms = 0;
        if (m_tracked_pid <= 0) {
            m_backoff_idx = 0;
        }
        m_respawn_pending = false;
        return true;
    }

    void lock_client_started(pid_t pid) noexcept {
        if (m_state == LockState::UNLOCKED || pid <= 0) {
            return;
        }
        m_tracked_pid = pid;
        m_respawn_pending = false;
    }

    void lock_surface_mapped() noexcept {
        m_backoff_idx = 0;
    }

    // Surface destruction NEVER transitions LOCKED -> UNLOCKED.
    void surface_destroyed() noexcept {
        // Intentionally leaves m_state unchanged; compositor only clears m_lock_surface / focus.
    }

    // Returns true only when peer_pid matches the active tracked lock client pid.
    bool unlock_request(pid_t peer_pid, int64_t now_ms = 0) noexcept {
        if (m_state != LockState::LOCKED || m_tracked_pid <= 0 || peer_pid <= 0 || peer_pid != m_tracked_pid) {
            return false;
        }
        m_state = LockState::UNLOCKING;
        m_unlocking_started_ms = now_ms;
        m_respawn_pending = false;
        return true;
    }

    // Completes unlock when the lock client exits during UNLOCKING or when the unlock timeout fires.
    bool unlock_acked() noexcept {
        if (m_state != LockState::UNLOCKING) {
            return false;
        }
        m_state = LockState::UNLOCKED;
        m_tracked_pid = -1;
        m_backoff_idx = 0;
        m_respawn_pending = false;
        m_unlocking_started_ms = 0;
        return true;
    }

    [[nodiscard]] bool should_force_unlock_timeout(int64_t now_ms) const noexcept {
        return m_state == LockState::UNLOCKING && (now_ms - m_unlocking_started_ms) >= kUnlockTimeoutMs;
    }

    ExitDecision lock_client_exited(pid_t pid, bool expected) noexcept {
        (void)expected;
        if (pid <= 0 || pid != m_tracked_pid) {
            return {};
        }
        m_tracked_pid = -1;

        if (m_state == LockState::UNLOCKING) {
            unlock_acked();
            return ExitDecision{false, 0, true};
        }

        if (m_state == LockState::LOCKED) {
            const int delay_ms = kRespawnBackoffsMs[std::min(m_backoff_idx, kRespawnBackoffsMs.size() - 1)];
            if (m_backoff_idx + 1 < kRespawnBackoffsMs.size()) {
                ++m_backoff_idx;
            }
            m_respawn_pending = true;
            return ExitDecision{true, delay_ms, false};
        }

        return {};
    }

    void reset() noexcept {
        m_state = LockState::UNLOCKED;
        m_tracked_pid = -1;
        m_backoff_idx = 0;
        m_respawn_pending = false;
        m_unlocking_started_ms = 0;
    }

private:
    LockState m_state{LockState::UNLOCKED};
    pid_t m_tracked_pid{-1};
    size_t m_backoff_idx{0};
    bool m_respawn_pending{false};
    int64_t m_unlocking_started_ms{0};
};

} // namespace tinexus::comp
