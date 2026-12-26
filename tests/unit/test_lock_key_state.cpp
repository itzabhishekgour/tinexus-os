// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/LockKeyState.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

int main() {
    using namespace tinexus::common::lockkeys;

    // 1. Policy parsing defaults to "last"
    CHECK(parse_num_lock_startup_policy("") == NumLockStartupPolicy::Last);
    CHECK(parse_num_lock_startup_policy("last") == NumLockStartupPolicy::Last);
    CHECK(parse_num_lock_startup_policy("\"ON\"") == NumLockStartupPolicy::On);
    CHECK(parse_num_lock_startup_policy("off") == NumLockStartupPolicy::Off);
    CHECK(parse_num_lock_startup_policy("garbage") == NumLockStartupPolicy::Last);

    // 2. Startup resolution: default "last" with first boot = ON
    CHECK(resolve_startup_num_lock(NumLockStartupPolicy::Last, false, false) == true);
    CHECK(resolve_startup_num_lock(NumLockStartupPolicy::Last, true, false) == false);
    CHECK(resolve_startup_num_lock(NumLockStartupPolicy::Last, true, true) == true);
    CHECK(resolve_startup_num_lock(NumLockStartupPolicy::On, true, false) == true);
    CHECK(resolve_startup_num_lock(NumLockStartupPolicy::Off, true, true) == false);

    // 3. Atomic save/load round-trip in isolated temp dir
    const auto tmp_dir = std::filesystem::temp_directory_path() /
                         ("tinexus-lockkeys-test-" + std::to_string(::getpid()));
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    const auto state_path = tmp_dir / "input-state.toml";
    const auto cfg_path = tmp_dir / "settings.toml";
    const auto json_path = tmp_dir / "lock-keys.json";

    CHECK(!load_last_num_lock_state(state_path).has_value());
    CHECK(save_last_num_lock_state_atomic(false, state_path));
    auto loaded = load_last_num_lock_state(state_path);
    CHECK(loaded.has_value() && *loaded == false);
    CHECK(save_last_num_lock_state_atomic(true, state_path));
    loaded = load_last_num_lock_state(state_path);
    CHECK(loaded.has_value() && *loaded == true);

    // 4. Settings policy parsing from TOML
    CHECK(write_file_atomic_private(cfg_path, "num_lock_startup = \"off\"\n", 0600));
    CHECK(load_num_lock_policy_from_settings(cfg_path) == NumLockStartupPolicy::Off);

    // 5. Runtime JSON and lock-ctl line formatting
    CHECK(format_lock_keys_json(true, false, true) ==
          "{\"caps\":true,\"num\":false,\"hasNumpad\":true}\n");
    CHECK(write_runtime_lock_keys_json_atomic(json_path, true, false, true));
    CHECK(format_lock_ctl_keys_line(true, false, true) == "keys 1 0 1\n");

    // 6. Sysfs LED probe with fake tree
    const auto fake_leds = tmp_dir / "leds";
    std::filesystem::create_directories(fake_leds / "input0::numlock", ec);
    std::filesystem::create_directories(fake_leds / "input0::capslock", ec);
    CHECK(write_file_atomic_private(fake_leds / "input0::numlock" / "brightness", "0\n", 0644));
    auto led_val = read_sysfs_num_lock_led(fake_leds);
    CHECK(led_val.has_value() && *led_val == false);
    CHECK(write_file_atomic_private(fake_leds / "input0::numlock" / "brightness", "1\n", 0644));
    led_val = read_sysfs_num_lock_led(fake_leds);
    CHECK(led_val.has_value() && *led_val == true);
    CHECK(!read_sysfs_num_lock_led(tmp_dir / "nonexistent").has_value());

    std::filesystem::remove_all(tmp_dir, ec);
    std::printf("PASS: test_lock_key_state\n");
    return 0;
}
