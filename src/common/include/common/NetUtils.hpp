// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace tinexus::net {

enum class WifiHardwareState {
    Available,
    BlockedRfkill,
    NotDetected
};

struct WifiInterfaceResult {
    WifiHardwareState state{WifiHardwareState::NotDetected};
    std::string iface_name{};
};

struct PhysicalInterfaceInfo {
    std::string name;
    bool is_wireless{false};
    std::string operstate{"down"};
    std::string ip4_addr{};
    std::string mac_addr{};
    uint64_t rx_mb{0};
    uint64_t tx_mb{0};
};

/**
 * @brief Atomically probes for the primary physical Wi-Fi network interface in a single pass.
 * 
 * Inspects base_sysfs_net for interfaces having a physical hardware link (device symlink)
 * AND wireless capabilities (wireless/ or phy80211/ sysfs nodes).
 * 
 * Also checks base_sysfs_rfkill for any wlan rfkill blocks (both soft and hard blocks).
 * 
 * @param base_sysfs_net Path to sysfs net directory (default: "/sys/class/net")
 * @param base_sysfs_rfkill Path to sysfs rfkill directory (default: "/sys/class/rfkill")
 * @param timeout_ms Optional polling timeout in milliseconds (polls every 250ms if > 0)
 * @return WifiInterfaceResult containing state (Available, BlockedRfkill, NotDetected) and iface_name
 */
WifiInterfaceResult probe_primary_wifi_interface(
    const std::string& base_sysfs_net = "/sys/class/net",
    const std::string& base_sysfs_rfkill = "/sys/class/rfkill",
    int timeout_ms = 0
);

/**
 * @brief Enumerates physical network adapters, excluding loopback and virtual interfaces (docker, veth, etc.).
 * 
 * Requires the existence of "<base_sysfs_net>/<iface>/device" symlink to verify real hardware NICs.
 * 
 * @param base_sysfs_net Path to sysfs net directory (default: "/sys/class/net")
 * @return List of physical interfaces with operstate, IP, MAC, and RX/TX statistics
 */
std::vector<PhysicalInterfaceInfo> get_physical_interfaces(
    const std::string& base_sysfs_net = "/sys/class/net"
);

struct EthernetDeviceInfo {
    std::string device;
    std::string state;       // connected, disconnected, connecting, unavailable, unmanaged
    std::string connection;  // active NM connection profile name or ""
    std::string ip4_addr;
    std::string gateway;
    std::string dns;
    std::string ipv6_addr;
    std::string ipv6_link_local;
    std::string ipv6_gateway;
    std::string ipv6_dns;
    std::string mac_addr;
    std::string manufacturer;
    std::string description;
    std::string driver_version;
    int speed_mbps{0};
    uint64_t rx_mb{0};
    uint64_t tx_mb{0};
    bool carrier{false};
    bool is_usb{false};
    bool managed{true};
};

struct SavedWifiProfile {
    std::string name;
    std::string uuid;
    bool autoconnect{true};
};

struct IfaceIpDetails {
    std::string ip4_addr;
    std::string gateway;
    std::string dns;
    std::string ipv6_addr;
    std::string ipv6_link_local;
    std::string ipv6_gateway;
    std::string ipv6_dns;
    std::string mac_addr;
    std::string manufacturer;
    std::string description;
    std::string driver_version;
    std::string protocol;
    std::string band_channel;
    std::string link_speed;
};

struct IwLinkInfo {
    bool connected{false};
    std::string protocol;    // e.g. "Wi-Fi 5 (802.11ac)"
    int freq_mhz{0};         // e.g. 5765
    int signal_dbm{0};       // e.g. -47
    bool has_signal{false};
    std::string rx_bitrate;  // e.g. "433.3"
    std::string tx_bitrate;  // e.g. "433.3"
    std::string link_speed;  // e.g. "433.3/433.3 (Mbps)"
};

// Parse `iw dev <iface> link` output into protocol generation, frequency,
// signal strength (dBm), and negotiated RX/TX bitrates.
IwLinkInfo parse_iw_link_info(std::string_view output);

enum class WifiKeyMgmt {
    None,
    WpaPsk,
    Sae
};

struct WifiConnectionSpec {
    std::string id;
    std::string uuid;
    std::string type{"802-11-wireless"};
    std::vector<std::string> permissions;
    std::vector<uint8_t> ssid_bytes;
    std::string mode{"infrastructure"};
    bool has_security{false};
    WifiKeyMgmt key_mgmt{WifiKeyMgmt::None};
    std::string key_mgmt_str;
    std::string ipv4_method{"auto"};
    std::string ipv6_method{"auto"};
};

std::string wifi_key_mgmt_to_string(WifiKeyMgmt mgmt);
std::vector<WifiKeyMgmt> wifi_key_mgmt_attempts(bool has_password);
std::string generate_uuid_v4();
bool wifi_permissions_contain_user(const std::vector<std::string>& permissions,
                                   const std::string& username);
bool build_wifi_connection_spec(const std::string& ssid,
                                bool has_password,
                                WifiKeyMgmt key_mgmt,
                                const std::string& username,
                                WifiConnectionSpec& out_spec,
                                std::string& out_error,
                                const std::string& uuid = {});

std::string run_nmcli(const std::vector<std::string>& args, int timeout_ms = 5000, int* exit_code_out = nullptr);
std::vector<std::string> split_nmcli_escaped(const std::string& line);
// Extract and validate the first IPv4 address from nmcli "-g IP4.ADDRESS" or
// "-t -f IP4.ADDRESS" output. Returns empty string whenever rc != 0 or invalid.
std::string parse_nmcli_ipv4_output(int rc, std::string_view output);
bool nmcli_connect_wifi(const std::string& ssid,
                        const std::string& password,
                        const std::string& preferred_iface,
                        std::string& out_error,
                        int timeout_ms = 25000);
std::vector<SavedWifiProfile> get_saved_wifi_profiles();
bool nmcli_forget_wifi(const std::string& ssid, std::string& out_error);
IfaceIpDetails get_iface_ip_details(const std::string& device, bool query_wireless = false);
std::vector<EthernetDeviceInfo> get_ethernet_devices();
bool nmcli_set_device_connected(const std::string& device, bool connect, std::string& out_error);
bool has_internet_connectivity(std::string* active_iface_out = nullptr, bool* is_wired_out = nullptr);

} // namespace tinexus::net
