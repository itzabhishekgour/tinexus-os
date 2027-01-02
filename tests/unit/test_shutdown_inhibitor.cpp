// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/shutdown_inhibitor.hpp"
#include "common/ShutdownState.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include "ipcd/protocol/header.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

class FakeIpcServer {
public:
    explicit FakeIpcServer(const fs::path& runtime_dir) {
        const fs::path sock_dir = runtime_dir / "tinexus";
        fs::create_directories(sock_dir);
        m_path = sock_dir / "ipc.sock";
        ::unlink(m_path.c_str());

        m_listen_fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (m_listen_fd < 0) return;

        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, m_path.c_str(), sizeof(addr.sun_path) - 1);
        if (::bind(m_listen_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(m_listen_fd, 4) != 0) {
            ::close(m_listen_fd);
            m_listen_fd = -1;
            return;
        }
        m_running.store(true);
        m_thread = std::thread([this]() {
            while (m_running.load()) {
                struct pollfd pfd{m_listen_fd, POLLIN, 0};
                if (::poll(&pfd, 1, 50) <= 0) continue;
                int cfd = ::accept(m_listen_fd, nullptr, nullptr);
                if (cfd < 0) continue;
                tinexus::ipcd::protocol::Header hdr{};
                if (::recv(cfd, &hdr, sizeof(hdr), MSG_WAITALL) == static_cast<ssize_t>(sizeof(hdr)) &&
                    hdr.msg_type == static_cast<uint16_t>(
                        tinexus::ipcd::protocol::DisplayMessageType::POWER_ACTION_REQUEST)) {
                    m_power_reqs.fetch_add(1);
                }
                ::close(cfd);
            }
        });
    }

    ~FakeIpcServer() {
        m_running.store(false);
        if (m_thread.joinable()) m_thread.join();
        if (m_listen_fd >= 0) ::close(m_listen_fd);
        ::unlink(m_path.c_str());
    }

    int count() const { return m_power_reqs.load(); }

private:
    fs::path m_path;
    int m_listen_fd{-1};
    std::atomic<bool> m_running{false};
    std::atomic<int> m_power_reqs{0};
    std::thread m_thread;
};

int64_t run_prepare(const fs::path& runtime_dir) {
    tinexus::session::ShutdownInhibitor inh;
    inh.set_runtime_dir(runtime_dir);
    const auto t0 = std::chrono::steady_clock::now();
    inh.handle_prepare_for_shutdown(true);
    const auto t1 = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
}

void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p);
    f << content << "\n";
}

bool check(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

fs::path make_temp_root(const std::string& tag) {
    fs::path root = fs::temp_directory_path() / ("tinexus_test_shutdown_inh_" + tag);
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    return root;
}

} // namespace

int main() {
    bool ok = true;

    // 1. Missing directory -> false
    {
        fs::path missing = fs::temp_directory_path() / "tinexus_nonexistent_power_supply_xyz";
        ok &= check("Missing power_supply dir returns false",
                    !tinexus::session::is_critical_battery(missing));
    }

    // 2. AC-only -> false
    {
        fs::path root = make_temp_root("ac_only");
        write_file(root / "AC0" / "type", "Mains");
        write_file(root / "AC0" / "online", "1");
        ok &= check("AC-only returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 3. Discharging at 3% -> true (never block!)
    {
        fs::path root = make_temp_root("crit_3");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "3");
        ok &= check("Discharging 3% returns true",
                    tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 4. Discharging at boundary 5% -> true
    {
        fs::path root = make_temp_root("crit_5");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "5");
        ok &= check("Discharging 5% returns true",
                    tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 5. Discharging at 10% -> false
    {
        fs::path root = make_temp_root("norm_10");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "10");
        ok &= check("Discharging 10% returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 6. Charging at 2% -> false (plugged in, safe to ask apps)
    {
        fs::path root = make_temp_root("charging_2");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Charging");
        write_file(root / "BAT0" / "capacity", "2");
        ok &= check("Charging 2% returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 7. Corrupt capacity string -> false (fail-safe)
    {
        fs::path root = make_temp_root("corrupt");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "abc");
        ok &= check("Corrupt capacity returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 8. KI-106: UI-initiated shutdown marker skips duplicate POWER_ACTION_REQUEST and 3.6 s sleep.
    {
        fs::path rt = make_temp_root("ki106_ui");
        FakeIpcServer ipc(rt);
        tinexus::common::shutdown_state::write_ui_power_action_marker(rt, "shutdown");
        const int64_t ms = run_prepare(rt);
        std::printf("  (ui_shutdown: reqs=%d elapsed=%lldms)\n", ipc.count(), static_cast<long long>(ms));
        ok &= check("KI-106 UI shutdown sends 0 duplicate requests and exits < 500ms",
                    ipc.count() == 0 && ms < 500);
        ok &= check("KI-106 UI shutdown consumes marker",
                    !tinexus::common::shutdown_state::is_ui_power_action_active(rt));
        fs::remove_all(rt);
    }

    // 9. KI-106: External shutdown when apps close early (1 -> 0 after 250ms) sends 1 request and ends early.
    {
        fs::path rt = make_temp_root("ki106_early_close");
        FakeIpcServer ipc(rt);
        tinexus::common::shutdown_state::write_open_window_count(rt, 1);
        std::thread closer([rt]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            tinexus::common::shutdown_state::write_open_window_count(rt, 0);
        });
        const int64_t ms = run_prepare(rt);
        closer.join();
        std::printf("  (early_close: reqs=%d elapsed=%lldms)\n", ipc.count(), static_cast<long long>(ms));
        ok &= check("KI-106 external early-close sends 1 request and ends < 1000ms",
                    ipc.count() == 1 && ms >= 200 && ms < 1000);
        fs::remove_all(rt);
    }

    // 10. KI-106: External shutdown with slow app (open_windows=1 kept fresh) keeps FULL 3600 ms grace.
    {
        fs::path rt = make_temp_root("ki106_slow_app");
        FakeIpcServer ipc(rt);
        std::atomic<bool> keep_open{true};
        tinexus::common::shutdown_state::write_open_window_count(rt, 1);
        std::thread keeper([rt, &keep_open]() {
            while (keep_open.load()) {
                tinexus::common::shutdown_state::write_open_window_count(rt, 1);
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        });
        const int64_t ms = run_prepare(rt);
        keep_open.store(false);
        keeper.join();
        std::printf("  (slow_app: reqs=%d elapsed=%lldms)\n", ipc.count(), static_cast<long long>(ms));
        ok &= check("KI-106 slow app holds full >= 3500ms grace and sends 1 request",
                    ipc.count() == 1 && ms >= 3500);
        fs::remove_all(rt);
    }

    // 11. KI-106: Missing open-window-count fails safe (full >= 3500ms grace).
    {
        fs::path rt = make_temp_root("ki106_missing_count");
        FakeIpcServer ipc(rt);
        const int64_t ms = run_prepare(rt);
        std::printf("  (missing_count: reqs=%d elapsed=%lldms)\n", ipc.count(), static_cast<long long>(ms));
        ok &= check("KI-106 missing count fails safe (>= 3500ms) and sends 1 request",
                    ipc.count() == 1 && ms >= 3500);
        fs::remove_all(rt);
    }

    // 12. KI-106: Stale ui-power-action marker (> 10s old) is ignored -> external flow (1 req, full grace).
    {
        fs::path rt = make_temp_root("ki106_stale_ui");
        FakeIpcServer ipc(rt);
        const int64_t stale_ts = std::max<int64_t>(
            0, tinexus::common::shutdown_state::steady_now_ms() - 15000);
        tinexus::common::shutdown_state::write_ui_power_action_marker(rt, "shutdown", stale_ts);
        const int64_t ms = run_prepare(rt);
        std::printf("  (stale_ui: reqs=%d elapsed=%lldms)\n", ipc.count(), static_cast<long long>(ms));
        ok &= check("KI-106 stale UI marker sends 1 request and keeps >= 3500ms grace",
                    ipc.count() == 1 && ms >= 3500);
        fs::remove_all(rt);
    }

    return ok ? 0 : 1;
}
