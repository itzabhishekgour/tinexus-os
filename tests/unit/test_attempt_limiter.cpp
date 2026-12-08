// SPDX-License-Identifier: GPL-2.0-or-later
#include "AttemptLimiter.hpp"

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
    using tinexus::lock::AttemptLimiter;

    AttemptLimiter lim;
    int64_t t = 10000;

    // 1. Initial state allows attempts; failures 1-2 impose no delay
    CHECK_TRUE(lim.can_attempt(t));
    CHECK_TRUE(lim.remaining_seconds(t) == 0);
    CHECK_TRUE(lim.record_failure(t) == 0);
    CHECK_TRUE(lim.consecutive_failures() == 1);
    CHECK_TRUE(lim.can_attempt(t));

    t += 100;
    CHECK_TRUE(lim.record_failure(t) == 0);
    CHECK_TRUE(lim.consecutive_failures() == 2);
    CHECK_TRUE(lim.can_attempt(t));

    // 2. 3rd consecutive failure starts a 2 s block
    t += 100;
    CHECK_TRUE(lim.record_failure(t) == 2000);
    CHECK_TRUE(lim.consecutive_failures() == 3);
    CHECK_TRUE(!lim.can_attempt(t));
    CHECK_TRUE(lim.remaining_ms(t) == 2000);
    CHECK_TRUE(lim.remaining_seconds(t) == 2);

    // 3. Attempts during block are rejected without incrementing counter or extending deadline
    const int64_t locked_until_before = lim.locked_until_ms();
    CHECK_TRUE(!lim.can_attempt(t + 500));
    CHECK_TRUE(lim.remaining_ms(t + 500) == 1500);
    CHECK_TRUE(lim.remaining_seconds(t + 500) == 2);
    CHECK_TRUE(lim.remaining_seconds(t + 1001) == 1);
    lim.record_failure(t + 500);
    CHECK_TRUE(lim.consecutive_failures() == 3);
    CHECK_TRUE(lim.locked_until_ms() == locked_until_before);

    // 4. Block clears cleanly at deadline; subsequent failures double up to 30 s cap
    t += 2000;
    CHECK_TRUE(lim.can_attempt(t));
    CHECK_TRUE(lim.remaining_seconds(t) == 0);

    // 4th failure -> 4 s
    CHECK_TRUE(lim.record_failure(t) == 4000);
    CHECK_TRUE(!lim.can_attempt(t + 3999));
    t += 4000;
    CHECK_TRUE(lim.can_attempt(t));

    // 5th failure -> 8 s
    CHECK_TRUE(lim.record_failure(t) == 8000);
    t += 8000;
    CHECK_TRUE(lim.can_attempt(t));

    // 6th failure -> 16 s
    CHECK_TRUE(lim.record_failure(t) == 16000);
    t += 16000;
    CHECK_TRUE(lim.can_attempt(t));

    // 7th and 8th failures -> capped at 30 s
    CHECK_TRUE(lim.record_failure(t) == 30000);
    CHECK_TRUE(lim.remaining_seconds(t) == 30);
    t += 30000;
    CHECK_TRUE(lim.can_attempt(t));
    CHECK_TRUE(lim.record_failure(t) == 30000);
    CHECK_TRUE(lim.consecutive_failures() == 8);
    t += 30000;
    CHECK_TRUE(lim.can_attempt(t));

    // 5. Success resets failure count and any backoff back to immediate allowance
    lim.record_success();
    CHECK_TRUE(lim.consecutive_failures() == 0);
    CHECK_TRUE(lim.can_attempt(t));
    CHECK_TRUE(lim.remaining_seconds(t) == 0);
    CHECK_TRUE(lim.record_failure(t) == 0);
    CHECK_TRUE(lim.consecutive_failures() == 1);

    std::cout << "unit_test_attempt_limiter: ALL PASSED\n";
    return 0;
}
