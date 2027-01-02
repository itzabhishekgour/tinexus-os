// SPDX-License-Identifier: Apache-2.0
#include "common/NetUtils.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const std::string& label) {
    if (!cond) {
        std::cerr << "[FAIL] " << label << "\n";
        ++g_failures;
    } else {
        std::cout << "[OK] " << label << "\n";
    }
}

} // namespace

int main() {
    using tinexus::net::IwLinkInfo;
    using tinexus::net::parse_iw_link_info;

    // 1. Live Wi-Fi 5 (802.11ac) sample
    {
        constexpr const char* kVhtSample =
            "Connected to 8e:5d:8a:45:96:ba (on wlp3s0)\n"
            "\tSSID: TestNet-5G\n"
            "\tfreq: 5765.0\n"
            "\tRX: 17003400 bytes (25095 packets)\n"
            "\tTX: 36262414 bytes (32843 packets)\n"
            "\tsignal: -47 dBm\n"
            "\trx bitrate: 433.3 MBit/s VHT-MCS 9 80MHz short GI VHT-NSS 1\n"
            "\ttx bitrate: 433.3 MBit/s VHT-MCS 9 80MHz short GI VHT-NSS 1\n";
        const IwLinkInfo info = parse_iw_link_info(kVhtSample);
        check(info.connected, "VHT connected");
        check(info.protocol == "Wi-Fi 5 (802.11ac)", "VHT protocol label: " + info.protocol);
        check(info.freq_mhz == 5765, "VHT freq_mhz == 5765");
        check(info.has_signal && info.signal_dbm == -47, "VHT signal_dbm == -47");
        check(info.link_speed == "433.3/433.3 (Mbps)", "VHT link_speed: " + info.link_speed);
    }

    // 2. Wi-Fi 6 (802.11ax) on 5 GHz, asymmetric rates
    {
        constexpr const char* kHe5Sample =
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n"
            "\tfreq: 5180.0\n"
            "\tsignal: -55 dBm\n"
            "\trx bitrate: 1200.9 MBit/s HE-MCS 11 HE-NSS 2 HE-GI 0\n"
            "\ttx bitrate: 864.7 MBit/s HE-MCS 9 HE-NSS 2 HE-GI 0\n";
        const IwLinkInfo info = parse_iw_link_info(kHe5Sample);
        check(info.protocol == "Wi-Fi 6 (802.11ax)", "HE 5GHz protocol: " + info.protocol);
        check(info.link_speed == "1200.9/864.7 (Mbps)", "HE asymmetric link_speed: " + info.link_speed);
    }

    // 3. Wi-Fi 6E (802.11ax) on 6 GHz
    {
        constexpr const char* kHe6Sample =
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n"
            "\tfreq: 6175.0\n"
            "\trx bitrate: 2401.9 MBit/s HE-MCS 11 HE-NSS 2\n"
            "\ttx bitrate: 2401.9 MBit/s HE-MCS 11 HE-NSS 2\n";
        const IwLinkInfo info = parse_iw_link_info(kHe6Sample);
        check(info.protocol == "Wi-Fi 6E (802.11ax)", "HE 6GHz protocol: " + info.protocol);
    }

    // 4. Wi-Fi 7 (802.11be)
    {
        constexpr const char* kEhtSample =
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n"
            "\tfreq: 6295.0\n"
            "\trx bitrate: 5764.8 MBit/s EHT-MCS 13 EHT-NSS 2\n"
            "\ttx bitrate: 2882.4 MBit/s EHT-MCS 11 EHT-NSS 2\n";
        const IwLinkInfo info = parse_iw_link_info(kEhtSample);
        check(info.protocol == "Wi-Fi 7 (802.11be)", "EHT protocol: " + info.protocol);
    }

    // 5. Wi-Fi 4 (802.11n) with bare MCS token and .0 stripping
    {
        constexpr const char* kHtSample =
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n"
            "\tfreq: 2437.0\n"
            "\trx bitrate: 300.0 MBit/s MCS 15 40MHz short GI\n"
            "\ttx bitrate: 150.0 MBit/s MCS 7 40MHz short GI\n";
        const IwLinkInfo info = parse_iw_link_info(kHtSample);
        check(info.protocol == "Wi-Fi 4 (802.11n)", "HT protocol: " + info.protocol);
        check(info.link_speed == "300/150 (Mbps)", "HT stripped link_speed: " + info.link_speed);
    }

    // 6. Legacy 802.11a / 802.11g / 802.11b
    {
        const IwLinkInfo a = parse_iw_link_info(
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n\tfreq: 5180\n\trx bitrate: 54.0 MBit/s\n");
        check(a.protocol == "802.11a", "legacy 802.11a: " + a.protocol);
        check(a.link_speed == "54 (Mbps)", "single rx link_speed: " + a.link_speed);

        const IwLinkInfo g = parse_iw_link_info(
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n\tfreq: 2412\n\ttx bitrate: 54.0 MBit/s\n");
        check(g.protocol == "802.11g", "legacy 802.11g: " + g.protocol);
        check(g.link_speed == "54 (Mbps)", "single tx link_speed: " + g.link_speed);

        const IwLinkInfo b = parse_iw_link_info(
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n\tfreq: 2412\n\trx bitrate: 11.0 MBit/s\n");
        check(b.protocol == "802.11b", "legacy 802.11b: " + b.protocol);
    }

    // 7. Mixed RX/TX generations pick highest (e.g. VHT RX + legacy TX)
    {
        const IwLinkInfo mixed = parse_iw_link_info(
            "Connected to aa:bb:cc:dd:ee:ff (on wlan0)\n"
            "\tfreq: 5240\n"
            "\trx bitrate: 433.3 MBit/s VHT-MCS 9 80MHz\n"
            "\ttx bitrate: 6.0 MBit/s\n");
        check(mixed.protocol == "Wi-Fi 5 (802.11ac)", "mixed chooses highest gen: " + mixed.protocol);
    }

    // 8. Disconnected, empty, garbage
    check(!parse_iw_link_info("Not connected.\n").connected, "Not connected -> disconnected");
    check(!parse_iw_link_info("").connected, "empty -> disconnected");
    check(!parse_iw_link_info("random garbage output\n").connected, "garbage -> disconnected");

    // 9. Unsafe interface names are safely ignored without spawning shell commands
    {
        const auto d1 = tinexus::net::get_iface_ip_details("-bad", true);
        const auto d2 = tinexus::net::get_iface_ip_details("wlp3s0;id", true);
        check(d1.protocol.empty() && d2.protocol.empty(), "unsafe ifnames rejected safely");
    }

    if (g_failures != 0) {
        std::cerr << "[FAIL] " << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] unit_test_ki026_wifi_protocol\n";
    return 0;
}
