// SPDX-License-Identifier: GPL-2.0-or-later
#include "AttemptLimiter.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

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

    // 6. Persistent state across restarts (strictly inside a temp runtime dir)
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / ("tx-ki004-" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    const fs::path state = tmp / "tinexus" / "lock-attempts.state";
    const std::string boot_id = "11111111-2222-3333-4444-555555555555";

    auto write_raw = [](const fs::path& p, const std::string& body, mode_t mode = 0600) {
        fs::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out << body;
        out.close();
        ::chmod(p.c_str(), mode);
    };

    // 6a. Restart keeps count and remaining cooldown
    {
        AttemptLimiter first;
        first.configure_persistence(state, boot_id);
        CHECK_TRUE(first.record_failure(50000) == 0);
        CHECK_TRUE(first.record_failure(50100) == 0);
        CHECK_TRUE(first.record_failure(50200) == 2000);
        struct stat st{};
        CHECK_TRUE(::stat(state.c_str(), &st) == 0);
        CHECK_TRUE((st.st_mode & 0777) == 0600);
    }
    {
        AttemptLimiter restarted;
        restarted.configure_persistence(state, boot_id);
        CHECK_TRUE(restarted.load_state(50700));
        CHECK_TRUE(restarted.consecutive_failures() == 3);
        CHECK_TRUE(!restarted.can_attempt(50700));
        CHECK_TRUE(restarted.remaining_ms(50700) == 1500);
        // Success clears count and removes state file
        restarted.record_success();
        CHECK_TRUE(restarted.consecutive_failures() == 0);
        CHECK_TRUE(restarted.can_attempt(50700));
        CHECK_TRUE(!fs::exists(state));
    }

    // 6b. Corrupt / wrong-version / wrong-boot_id / wrong-perms / negative/huge failures -> reset cleanly
    const std::string bad_payloads[] = {
        "garbage\n",
        "v=2\nboot_id=" + boot_id + "\nfailures=5\nlocked_until_mono_ms=99999\n",
        "v=1\nboot_id=deadbeef\nfailures=5\nlocked_until_mono_ms=99999\n",
        "v=1\nboot_id=" + boot_id + "\nfailures=99999999\nlocked_until_mono_ms=99999\n",
        "v=1\nboot_id=" + boot_id + "\nfailures=-5\nlocked_until_mono_ms=99999\n",
        "v=1\nboot_id=" + boot_id + "\nfailures=3\nlocked_until_mono_ms=99999\nextra=1\n",
        "v=1\nboot_id=" + boot_id + "\nfailures=3\n",
    };
    for (const auto& body : bad_payloads) {
        write_raw(state, body, 0600);
        AttemptLimiter p;
        p.configure_persistence(state, boot_id);
        CHECK_TRUE(!p.load_state(60000));
        CHECK_TRUE(p.consecutive_failures() == 0);
        CHECK_TRUE(p.can_attempt(60000));
        CHECK_TRUE(!fs::exists(state));
    }

    // Wrong permissions (0644) -> ignored and removed
    write_raw(state, "v=1\nboot_id=" + boot_id + "\nfailures=4\nlocked_until_mono_ms=65000\n", 0644);
    {
        AttemptLimiter p;
        p.configure_persistence(state, boot_id);
        CHECK_TRUE(!p.load_state(60000));
        CHECK_TRUE(p.consecutive_failures() == 0);
        CHECK_TRUE(!fs::exists(state));
    }

    // 6c. Symlink -> ignored, target never read or removed
    const fs::path target = tmp / "keep-me";
    write_raw(target, "v=1\nboot_id=" + boot_id + "\nfailures=9\nlocked_until_mono_ms=999999\n", 0600);
    fs::create_symlink(target, state);
    {
        AttemptLimiter p;
        p.configure_persistence(state, boot_id);
        CHECK_TRUE(!p.load_state(60000));
        CHECK_TRUE(p.consecutive_failures() == 0);
        CHECK_TRUE(fs::is_symlink(state));
        CHECK_TRUE(fs::exists(target));
        p.record_failure(60000);
        CHECK_TRUE(fs::is_symlink(state));
        CHECK_TRUE(fs::exists(target));
    }
    fs::remove(state);

    // 6d. Future / huge locked_until_mono_ms -> clamped strictly to now + 30 s
    write_raw(state,
              "v=1\nboot_id=" + boot_id + "\nfailures=7\nlocked_until_mono_ms=" +
                  std::to_string(std::numeric_limits<int64_t>::max()) + "\n",
              0600);
    {
        AttemptLimiter p;
        p.configure_persistence(state, boot_id);
        CHECK_TRUE(p.load_state(70000));
        CHECK_TRUE(p.locked_until_ms() == 70000 + AttemptLimiter::kMaxDelayMs);
        CHECK_TRUE(p.remaining_ms(70000) == AttemptLimiter::kMaxDelayMs);
        CHECK_TRUE(!p.can_attempt(99999));
        CHECK_TRUE(p.can_attempt(100000));
        p.record_success();
    }

    // 6e. Unwritable parent directory (or missing XDG_RUNTIME_DIR) -> falls back to in-memory limiting
    const fs::path ro_dir = tmp / "readonly";
    fs::create_directories(ro_dir);
    ::chmod(ro_dir.c_str(), 0555);
    {
        AttemptLimiter p;
        p.configure_persistence(ro_dir / "sub" / "lock-attempts.state", boot_id);
        CHECK_TRUE(!p.load_state(80000));
        CHECK_TRUE(p.record_failure(80000) == 0);
        CHECK_TRUE(p.record_failure(80000) == 0);
        CHECK_TRUE(p.record_failure(80000) == 2000);
        CHECK_TRUE(!p.can_attempt(80500));
        CHECK_TRUE(p.can_attempt(82000));
        p.record_success();
        CHECK_TRUE(p.consecutive_failures() == 0);
        CHECK_TRUE(p.can_attempt(82000));
    }
    ::chmod(ro_dir.c_str(), 0755);

    {
        ::unsetenv("XDG_RUNTIME_DIR");
        CHECK_TRUE(AttemptLimiter::default_state_path().empty());
        AttemptLimiter p;
        p.configure_persistence(AttemptLimiter::default_state_path(), boot_id);
        CHECK_TRUE(!p.load_state(90000));
        CHECK_TRUE(p.record_failure(90000) == 0);
        CHECK_TRUE(p.record_failure(90000) == 0);
        CHECK_TRUE(p.record_failure(90000) == 2000);
        p.record_success();
        CHECK_TRUE(p.consecutive_failures() == 0);
    }

    fs::remove_all(tmp);
    std::cout << "unit_test_attempt_limiter: ALL PASSED\n";
    return 0;
}
