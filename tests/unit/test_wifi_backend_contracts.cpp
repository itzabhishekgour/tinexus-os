// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/NetUtils.hpp"
#include <iostream>
#include <string>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

int main() {
    std::cout << "[Contract Test] Starting Wi-Fi backend contract assertions..." << std::endl;

    // ── Centralized Sysfs NetUtils & Hardware Probing ─────────────────────────
    {
        std::cout << "[Contract Test] 4. Testing centralized NetUtils sysfs probing with mock fixtures..." << std::endl;
        fs::path fixture_root = "/tmp/tx_test_sysfs";
        fs::remove_all(fixture_root);
        fs::path mock_net = fixture_root / "net";
        fs::path mock_rfkill = fixture_root / "rfkill";

        fs::create_directories(mock_net);
        fs::create_directories(mock_rfkill);

        // Subtest 4A: Intel AX201 laptop interface "wlo1" with physical device + phy80211
        fs::create_directories(mock_net / "wlo1" / "device");
        fs::create_directories(mock_net / "wlo1" / "phy80211");
        {
            std::ofstream op(mock_net / "wlo1" / "operstate");
            op << "up\n";
            std::ofstream mac(mock_net / "wlo1" / "address");
            mac << "00:11:22:33:44:55\n";
        }

        // Subtest 4B: Virtual adapter "docker0" without device symlink
        fs::create_directories(mock_net / "docker0");
        {
            std::ofstream op(mock_net / "docker0" / "operstate");
            op << "up\n";
        }

        // Subtest 4C: Wired ethernet "eth0" with device symlink (no wireless)
        fs::create_directories(mock_net / "eth0" / "device");
        {
            std::ofstream op(mock_net / "eth0" / "operstate");
            op << "down\n";
            std::ofstream mac(mock_net / "eth0" / "address");
            mac << "aa:bb:cc:dd:ee:ff\n";
        }

        // Assert probe_primary_wifi_interface finds wlo1
        auto res = tinexus::net::probe_primary_wifi_interface(mock_net.string(), mock_rfkill.string(), 0);
        if (res.state != tinexus::net::WifiHardwareState::Available || res.iface_name != "wlo1") {
            std::cerr << "FAILURE: probe_primary_wifi_interface failed to find wlo1!" << std::endl;
            return 1;
        }
        std::cout << "  -> Detected dynamic interface: " << res.iface_name << " (State: Available)" << std::endl;

        // Assert physical adapter filtering: should include wlo1 and eth0, but EXCLUDE docker0
        auto phys = tinexus::net::get_physical_interfaces(mock_net.string());
        bool found_wlo1 = false;
        bool found_eth0 = false;
        bool found_docker0 = false;

        for (const auto& p : phys) {
            std::cout << "  -> Physical adapter: " << p.name << " (Wireless=" << p.is_wireless << ", State=" << p.operstate << ")" << std::endl;
            if (p.name == "wlo1") found_wlo1 = true;
            if (p.name == "eth0") found_eth0 = true;
            if (p.name == "docker0") found_docker0 = true;
        }

        if (!found_wlo1 || !found_eth0) {
            std::cerr << "FAILURE: Physical interfaces must contain wlo1 and eth0!" << std::endl;
            return 1;
        }
        if (found_docker0) {
            std::cerr << "FAILURE: Virtual interface docker0 must be excluded from physical adapters!" << std::endl;
            return 1;
        }

        // Subtest 4D: rfkill soft-block detection
        fs::create_directories(mock_rfkill / "rfkill0");
        {
            std::ofstream t(mock_rfkill / "rfkill0" / "type");
            t << "wlan\n";
            std::ofstream s(mock_rfkill / "rfkill0" / "soft");
            s << "1\n";
            std::ofstream h(mock_rfkill / "rfkill0" / "hard");
            h << "0\n";
        }

        auto rf_res = tinexus::net::probe_primary_wifi_interface(mock_net.string(), mock_rfkill.string(), 0);
        if (rf_res.state != tinexus::net::WifiHardwareState::BlockedRfkill || rf_res.iface_name != "wlo1") {
            std::cerr << "FAILURE: rfkill soft-block was not detected!" << std::endl;
            return 1;
        }
        std::cout << "  -> Detected rfkill soft-block on wlo1 successfully." << std::endl;

        // Subtest 4E: rfkill hard-block detection
        {
            std::ofstream s(mock_rfkill / "rfkill0" / "soft");
            s << "0\n";
            std::ofstream h(mock_rfkill / "rfkill0" / "hard");
            h << "1\n";
        }

        auto rf_hard_res = tinexus::net::probe_primary_wifi_interface(mock_net.string(), mock_rfkill.string(), 0);
        if (rf_hard_res.state != tinexus::net::WifiHardwareState::BlockedRfkill || rf_hard_res.iface_name != "wlo1") {
            std::cerr << "FAILURE: rfkill hard-block was not detected!" << std::endl;
            return 1;
        }
        std::cout << "  -> Detected rfkill hard-block on wlo1 successfully." << std::endl;

        // Subtest 4F: Empty sysfs / no wireless hardware detection
        fs::remove_all(mock_net / "wlo1");
        auto empty_res = tinexus::net::probe_primary_wifi_interface(mock_net.string(), mock_rfkill.string(), 0);
        if (empty_res.state != tinexus::net::WifiHardwareState::NotDetected || !empty_res.iface_name.empty()) {
            std::cerr << "FAILURE: Non-wireless sysfs must report NotDetected!" << std::endl;
            return 1;
        }
        std::cout << "  -> Detected absence of Wi-Fi hardware successfully (NotDetected)." << std::endl;

        fs::remove_all(fixture_root);
        std::cout << "[Contract Test] PASS: Centralized sysfs NetUtils contracts verified." << std::endl;
    }

    // ── nmcli IPv4 parsing contracts (regression for invalid field & stderr leak) ──
    {
        std::cout << "[Contract Test] 5. Testing parse_nmcli_ipv4_output..." << std::endl;
        const std::string nm_err =
            "Error: 'device show': invalid field 'IP4.ADDRESS[1]'; allowed fields: "
            "IP4.ADDRESS,IP4.GATEWAY,IP4.ROUTE,IP4.DNS,IP4.DOMAIN,IP4.SEARCHES,IP4.WINS\n";

        if (!tinexus::net::parse_nmcli_ipv4_output(2, nm_err).empty()) {
            std::cerr << "FAILURE: non-zero rc must return empty string!" << std::endl;
            return 1;
        }
        if (!tinexus::net::parse_nmcli_ipv4_output(0, nm_err).empty()) {
            std::cerr << "FAILURE: Error line even with rc=0 must return empty string!" << std::endl;
            return 1;
        }
        if (!tinexus::net::parse_nmcli_ipv4_output(2, "10.0.0.5/24\n").empty()) {
            std::cerr << "FAILURE: valid IP with non-zero rc must return empty string!" << std::endl;
            return 1;
        }
        if (!tinexus::net::parse_nmcli_ipv4_output(0, "not-an-ip\n").empty() ||
            !tinexus::net::parse_nmcli_ipv4_output(0, "--\n").empty() ||
            !tinexus::net::parse_nmcli_ipv4_output(0, "").empty()) {
            std::cerr << "FAILURE: invalid/empty nmcli output must return empty string!" << std::endl;
            return 1;
        }
        if (tinexus::net::parse_nmcli_ipv4_output(0, "192.0.2.42/24\n") != "192.0.2.42") {
            std::cerr << "FAILURE: valid -g IP4.ADDRESS output failed!" << std::endl;
            return 1;
        }
        if (tinexus::net::parse_nmcli_ipv4_output(0, "IP4.ADDRESS[1]:192.0.2.42/24\n") != "192.0.2.42") {
            std::cerr << "FAILURE: valid -t -f IP4.ADDRESS output failed!" << std::endl;
            return 1;
        }
        if (tinexus::net::parse_nmcli_ipv4_output(0, "192.0.2.10/24 | 198.51.100.20/24\n") != "192.0.2.10") {
            std::cerr << "FAILURE: multi-address -g IP4.ADDRESS output failed!" << std::endl;
            return 1;
        }
        std::cout << "[Contract Test] PASS: parse_nmcli_ipv4_output contracts verified." << std::endl;
    }

    std::cout << "\n==================================================" << std::endl;
    std::cout << "  ALL WI-FI BACKEND CONTRACTS PASSED (100%)      " << std::endl;
    std::cout << "==================================================" << std::endl;
    return 0;
}
