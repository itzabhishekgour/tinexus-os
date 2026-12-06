// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <filesystem>
#include <thread>

struct sd_bus;
struct sd_bus_slot;

namespace tinexus::session {

/**
 * @brief Holds a systemd-logind delay sleep inhibitor and listens for
 *        PrepareForSleep / Session::Lock signals so tinexus-lock is active
 *        and mapped before suspend on lid close or power sleep.
 */
class SleepInhibitor {
public:
    SleepInhibitor() = default;
    ~SleepInhibitor();

    SleepInhibitor(const SleepInhibitor&) = delete;
    SleepInhibitor& operator=(const SleepInhibitor&) = delete;

    void start(const std::filesystem::path& runtime_dir);
    void stop();

    void handle_prepare_for_sleep(bool suspending);
    void handle_session_lock_signal();

private:
    void run_loop();
    void acquire_delay_inhibitor(sd_bus* bus);
    void release_delay_inhibitor();
    void ensure_lock_screen_active();
    bool is_lock_on_sleep_enabled() const;

    std::filesystem::path m_runtime_dir;
    std::atomic<bool> m_running{false};
    std::thread m_thread;
    int m_inhibit_fd{-1};
    sd_bus_slot* m_sleep_slot{nullptr};
    sd_bus_slot* m_lock_slot{nullptr};
};

} // namespace tinexus::session
