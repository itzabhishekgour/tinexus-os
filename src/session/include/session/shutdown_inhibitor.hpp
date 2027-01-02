// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <filesystem>
#include <thread>

struct sd_bus;
struct sd_bus_slot;

namespace tinexus::session {

/**
 * @brief Returns true if any system battery under @p power_supply_root is
 *        currently discharging at or below 5% capacity. Critical battery
 *        shutdowns must never be delayed or blocked.
 */
[[nodiscard]] bool is_critical_battery(
    const std::filesystem::path& power_supply_root = "/sys/class/power_supply") noexcept;

/**
 * @brief Holds a systemd-logind delay shutdown inhibitor and listens for
 *        PrepareForShutdown so requests that bypass desktop menus (hardware
 *        power button, systemctl from a terminal) still trigger the shared
 *        graceful close flow in tinexus-shell.
 */
class ShutdownInhibitor {
public:
    ShutdownInhibitor() = default;
    ~ShutdownInhibitor();

    ShutdownInhibitor(const ShutdownInhibitor&) = delete;
    ShutdownInhibitor& operator=(const ShutdownInhibitor&) = delete;

    void start(const std::filesystem::path& runtime_dir);
    void stop();
    void set_runtime_dir(const std::filesystem::path& runtime_dir);

    void handle_prepare_for_shutdown(bool shutting_down);

private:
    void run_loop();
    void acquire_delay_inhibitor(sd_bus* bus);
    void release_delay_inhibitor();
    void notify_shell_graceful_shutdown() const;

    std::filesystem::path m_runtime_dir;
    std::atomic<bool> m_running{false};
    std::thread m_thread;
    int m_inhibit_fd{-1};
    sd_bus_slot* m_shutdown_slot{nullptr};
};

} // namespace tinexus::session
