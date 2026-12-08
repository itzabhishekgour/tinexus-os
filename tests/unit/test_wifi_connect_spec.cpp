// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/NetUtils.hpp"

#include <cassert>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK_TRUE(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Check failed (" << __FILE__ << ":" << __LINE__    \
                      << "): " << #expr << "\n";                             \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

int main() {
    using namespace tinexus::net;

    // 1. Key-mgmt retry selection order
    const auto open_attempts = wifi_key_mgmt_attempts(false);
    CHECK_TRUE(open_attempts.size() == 1);
    CHECK_TRUE(open_attempts[0] == WifiKeyMgmt::None);
    CHECK_TRUE(wifi_key_mgmt_to_string(WifiKeyMgmt::None).empty());

    const auto secured_attempts = wifi_key_mgmt_attempts(true);
    CHECK_TRUE(secured_attempts.size() == 2);
    CHECK_TRUE(secured_attempts[0] == WifiKeyMgmt::WpaPsk);
    CHECK_TRUE(secured_attempts[1] == WifiKeyMgmt::Sae);
    CHECK_TRUE(wifi_key_mgmt_to_string(WifiKeyMgmt::WpaPsk) == "wpa-psk");
    CHECK_TRUE(wifi_key_mgmt_to_string(WifiKeyMgmt::Sae) == "sae");

    // 2. Open network spec must omit security section and enforce per-user permissions
    WifiConnectionSpec open_spec;
    std::string spec_err;
    CHECK_TRUE(build_wifi_connection_spec("CafeGuest", false, WifiKeyMgmt::None, "alice",
                                          open_spec, spec_err, "11111111-2222-4333-8444-555555555555"));
    CHECK_TRUE(spec_err.empty());
    CHECK_TRUE(open_spec.id == "CafeGuest");
    CHECK_TRUE(open_spec.uuid == "11111111-2222-4333-8444-555555555555");
    CHECK_TRUE(open_spec.type == "802-11-wireless");
    CHECK_TRUE(open_spec.permissions == std::vector<std::string>({"user:alice:"}));
    CHECK_TRUE(open_spec.mode == "infrastructure");
    CHECK_TRUE(!open_spec.has_security);
    CHECK_TRUE(open_spec.key_mgmt == WifiKeyMgmt::None);
    CHECK_TRUE(open_spec.key_mgmt_str.empty());
    CHECK_TRUE(open_spec.ipv4_method == "auto");
    CHECK_TRUE(open_spec.ipv6_method == "auto");
    CHECK_TRUE(open_spec.ssid_bytes == std::vector<uint8_t>({'C','a','f','e','G','u','e','s','t'}));

    // 3. Secured WPA2-PSK and WPA3-SAE specs with per-user permissions
    WifiConnectionSpec wpa_spec;
    CHECK_TRUE(build_wifi_connection_spec("Home Net 5G", true, WifiKeyMgmt::WpaPsk, "alice",
                                          wpa_spec, spec_err));
    CHECK_TRUE(wpa_spec.id == "Home Net 5G");
    CHECK_TRUE(wpa_spec.type == "802-11-wireless");
    CHECK_TRUE(wpa_spec.permissions == std::vector<std::string>({"user:alice:"}));
    CHECK_TRUE(wpa_spec.mode == "infrastructure");
    CHECK_TRUE(wpa_spec.has_security);
    CHECK_TRUE(wpa_spec.key_mgmt == WifiKeyMgmt::WpaPsk);
    CHECK_TRUE(wpa_spec.key_mgmt_str == "wpa-psk");
    CHECK_TRUE(wpa_spec.ssid_bytes.size() == 11);

    WifiConnectionSpec sae_spec;
    CHECK_TRUE(build_wifi_connection_spec("Home Net 6E", true, WifiKeyMgmt::Sae, "bob",
                                          sae_spec, spec_err));
    CHECK_TRUE(sae_spec.permissions == std::vector<std::string>({"user:bob:"}));
    CHECK_TRUE(sae_spec.has_security);
    CHECK_TRUE(sae_spec.key_mgmt == WifiKeyMgmt::Sae);
    CHECK_TRUE(sae_spec.key_mgmt_str == "sae");

    // 4. Empty/invalid username must fail (never fall back to system-wide profile)
    WifiConnectionSpec bad_spec;
    CHECK_TRUE(!build_wifi_connection_spec("Home Net 5G", true, WifiKeyMgmt::WpaPsk, "",
                                           bad_spec, spec_err));
    CHECK_TRUE(!spec_err.empty());
    CHECK_TRUE(!build_wifi_connection_spec("Home Net 5G", true, WifiKeyMgmt::WpaPsk, "alice:bad",
                                           bad_spec, spec_err));

    // 5. Permission matching rules (skip system-wide & other users, match caller)
    CHECK_TRUE(!wifi_permissions_contain_user({}, "alice"));
    CHECK_TRUE(!wifi_permissions_contain_user({"user:bob:"}, "alice"));
    CHECK_TRUE(!wifi_permissions_contain_user({"user:alice2:"}, "alice"));
    CHECK_TRUE(wifi_permissions_contain_user({"user:alice:"}, "alice"));
    CHECK_TRUE(wifi_permissions_contain_user({"user:alice"}, "alice"));
    CHECK_TRUE(wifi_permissions_contain_user({"user:bob:", "user:alice:"}, "alice"));

    // 6. UUIDv4 format check: 8-4-4-4-12 with version '4' and RFC4122 variant [89ab]
    const std::string& u = wpa_spec.uuid;
    CHECK_TRUE(u.size() == 36);
    CHECK_TRUE(u[8] == '-' && u[13] == '-' && u[18] == '-' && u[23] == '-');
    CHECK_TRUE(u[14] == '4');
    const char var = static_cast<char>(std::tolower(static_cast<unsigned char>(u[19])));
    CHECK_TRUE(var == '8' || var == '9' || var == 'a' || var == 'b');
    CHECK_TRUE(u != sae_spec.uuid);

    // 7. Empty SSID fast rejection (must not crash or shell out)
    std::string err;
    CHECK_TRUE(!nmcli_connect_wifi("", "secret", "wlan0", err, 1000));
    CHECK_TRUE(!err.empty());

    std::cout << "[PASS] unit_test_wifi_connect_spec\n";
    return 0;
}
