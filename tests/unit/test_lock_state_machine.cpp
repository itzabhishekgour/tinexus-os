// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/LockStateMachine.hpp"

#include <cstdlib>
#include <iostream>

#define CHECK_TRUE(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Check failed (" << __FILE__ << ":" << __LINE__    \
                      << "): " << #expr << "\n";                             \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

int main() {
    using tinexus::comp::LockState;
    using tinexus::comp::LockStateMachine;

    LockStateMachine sm;
    CHECK_TRUE(sm.state() == LockState::UNLOCKED);
    CHECK_TRUE(!sm.is_locked());
    CHECK_TRUE(!sm.cover_visible());

    // 1. request_lock enters LOCKED; duplicate request_lock is a no-op
    CHECK_TRUE(sm.request_lock());
    CHECK_TRUE(sm.state() == LockState::LOCKED);
    CHECK_TRUE(sm.cover_visible());
    CHECK_TRUE(!sm.request_lock());
    CHECK_TRUE(sm.state() == LockState::LOCKED);

    sm.lock_client_started(1001);
    CHECK_TRUE(sm.tracked_pid() == 1001);

    // 2. surface_destroyed while LOCKED must NEVER change LOCKED -> UNLOCKED
    sm.surface_destroyed();
    CHECK_TRUE(sm.state() == LockState::LOCKED);
    CHECK_TRUE(sm.cover_visible());

    // 3. Unlock from wrong PID or invalid PID must be rejected
    CHECK_TRUE(!sm.unlock_request(9999, 100));
    CHECK_TRUE(!sm.unlock_request(-1, 100));
    CHECK_TRUE(!sm.unlock_request(0, 100));
    CHECK_TRUE(sm.state() == LockState::LOCKED);

    // 4. Client crash (or unexpected exit 0) while LOCKED triggers bounded backoff respawn: 250, 500, 1000, 2000, 2000
    auto d1 = sm.lock_client_exited(1001, false);
    CHECK_TRUE(d1.should_respawn && d1.backoff_ms == 250 && !d1.finished_unlock);
    CHECK_TRUE(sm.state() == LockState::LOCKED);
    CHECK_TRUE(sm.tracked_pid() == -1);

    // Stale PID exit must be ignored cleanly
    auto d_stale = sm.lock_client_exited(1001, false);
    CHECK_TRUE(!d_stale.should_respawn && !d_stale.finished_unlock);

    sm.lock_client_started(1002);
    auto d2 = sm.lock_client_exited(1002, true); // even exit code 0 without unlock IPC must respawn while LOCKED
    CHECK_TRUE(d2.should_respawn && d2.backoff_ms == 500 && !d2.finished_unlock);

    sm.lock_client_started(1003);
    auto d3 = sm.lock_client_exited(1003, false);
    CHECK_TRUE(d3.should_respawn && d3.backoff_ms == 1000 && !d3.finished_unlock);

    sm.lock_client_started(1004);
    auto d4 = sm.lock_client_exited(1004, false);
    CHECK_TRUE(d4.should_respawn && d4.backoff_ms == 2000 && !d4.finished_unlock);

    sm.lock_client_started(1005);
    auto d5 = sm.lock_client_exited(1005, false);
    CHECK_TRUE(d5.should_respawn && d5.backoff_ms == 2000 && !d5.finished_unlock);

    // 5. Successful surface map resets backoff back to 250 ms
    sm.lock_client_started(1006);
    sm.lock_surface_mapped();
    auto d6 = sm.lock_client_exited(1006, false);
    CHECK_TRUE(d6.should_respawn && d6.backoff_ms == 250);

    // 6. Authorized unlock goes LOCKED -> UNLOCKING -> UNLOCKED on client exit without respawn
    sm.lock_client_started(1007);
    CHECK_TRUE(sm.unlock_request(1007, 5000));
    CHECK_TRUE(sm.state() == LockState::UNLOCKING);
    CHECK_TRUE(sm.cover_visible());
    // Surface destroy during UNLOCKING still leaves state UNLOCKING until child exits or timeout
    sm.surface_destroyed();
    CHECK_TRUE(sm.state() == LockState::UNLOCKING);

    auto d_ok = sm.lock_client_exited(1007, true);
    CHECK_TRUE(!d_ok.should_respawn && d_ok.finished_unlock);
    CHECK_TRUE(sm.state() == LockState::UNLOCKED);
    CHECK_TRUE(!sm.is_locked());
    CHECK_TRUE(!sm.cover_visible());

    // 7. Authorized unlock timeout (1500 ms) transitions UNLOCKING -> UNLOCKED via unlock_acked()
    CHECK_TRUE(sm.request_lock());
    sm.lock_client_started(2001);
    CHECK_TRUE(sm.unlock_request(2001, 10000));
    CHECK_TRUE(!sm.should_force_unlock_timeout(11499));
    CHECK_TRUE(sm.should_force_unlock_timeout(11500));
    CHECK_TRUE(sm.unlock_acked());
    CHECK_TRUE(sm.state() == LockState::UNLOCKED);
    CHECK_TRUE(!sm.unlock_acked());

    std::cout << "[PASS] unit_test_lock_state_machine\n";
    return 0;
}
