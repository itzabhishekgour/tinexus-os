#include "common/NetUtils.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <chrono>
#include <thread>
#include <algorithm>
#include <cstring>
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_set>

namespace fs = std::filesystem;

namespace tinexus::net {

namespace {

bool is_rfkill_blocked(const std::string& base_rfkill) {
    std::error_code ec;
    if (!fs::exists(base_rfkill, ec)) {
        return false;
    }

    try {
        for (const auto& entry : fs::directory_iterator(base_rfkill, ec)) {
            if (!entry.is_directory()) continue;
            
            // Read type
            std::string type;
            std::ifstream type_file(entry.path() / "type");
            if (type_file >> type && type == "wlan") {
                // Check soft block
                std::ifstream soft_file(entry.path() / "soft");
                int soft_val = 0;
                if (soft_file >> soft_val && soft_val == 1) {
                    return true;
                }

                // Check hard block
                std::ifstream hard_file(entry.path() / "hard");
                int hard_val = 0;
                if (hard_file >> hard_val && hard_val == 1) {
                    return true;
                }
            }
        }
    } catch (...) {
        return false;
    }
    return false;
}

std::string find_wifi_iface_once(const std::string& base_net) {
    std::error_code ec;
    if (!fs::exists(base_net, ec)) {
        return "";
    }

    std::vector<std::string> candidates;
    try {
        for (const auto& entry : fs::directory_iterator(base_net, ec)) {
            std::string ifname = entry.path().filename().string();
            if (ifname == "lo") continue;

            // Must be physical device (has device symlink)
            if (!fs::exists(entry.path() / "device", ec)) {
                continue;
            }

            // Must have wireless extensions or mac80211/cfg80211 phy
            bool has_wireless = fs::exists(entry.path() / "wireless", ec) ||
                                fs::exists(entry.path() / "phy80211", ec);
            if (has_wireless) {
                candidates.push_back(ifname);
            }
        }
    } catch (...) {
        return "";
    }

    if (candidates.empty()) {
        return "";
    }

    // Sort to prioritize predictable names: wlan0, wlo1, wlp*
    std::sort(candidates.begin(), candidates.end());
    return candidates.front();
}

} // namespace

WifiInterfaceResult probe_primary_wifi_interface(
    const std::string& base_sysfs_net,
    const std::string& base_sysfs_rfkill,
    int timeout_ms
) {
    int elapsed_ms = 0;
    constexpr int POLL_INTERVAL_MS = 250;

    while (true) {
        std::string iface = find_wifi_iface_once(base_sysfs_net);
        if (!iface.empty()) {
            // Found interface, check rfkill state
            if (is_rfkill_blocked(base_sysfs_rfkill)) {
                return WifiInterfaceResult{WifiHardwareState::BlockedRfkill, iface};
            }
            return WifiInterfaceResult{WifiHardwareState::Available, iface};
        }

        if (elapsed_ms >= timeout_ms) {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
        elapsed_ms += POLL_INTERVAL_MS;
    }

    // Hardware was not detected within timeout
    return WifiInterfaceResult{WifiHardwareState::NotDetected, ""};
}

std::vector<PhysicalInterfaceInfo> get_physical_interfaces(
    const std::string& base_sysfs_net
) {
    std::vector<PhysicalInterfaceInfo> list;
    std::error_code ec;

    if (!fs::exists(base_sysfs_net, ec)) {
        return list;
    }

    // Gather IP addresses from getifaddrs
    struct ifaddrs* ifaddr = nullptr;
    std::vector<std::pair<std::string, std::string>> ip_map;
    if (getifaddrs(&ifaddr) == 0 && ifaddr != nullptr) {
        for (auto* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if (!ifa->ifa_name) continue;
            auto* sa = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
            char ip_buf[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &sa->sin_addr, ip_buf, sizeof(ip_buf))) {
                ip_map.emplace_back(ifa->ifa_name, ip_buf);
            }
        }
        freeifaddrs(ifaddr);
    }

    try {
        for (const auto& entry : fs::directory_iterator(base_sysfs_net, ec)) {
            std::string ifname = entry.path().filename().string();
            if (ifname == "lo") continue;

            if (ifname == "lo" || ifname.rfind("veth", 0) == 0 || ifname.rfind("docker", 0) == 0 ||
                ifname.rfind("br-", 0) == 0 || ifname.rfind("virbr", 0) == 0 ||
                ifname.rfind("tun", 0) == 0 || ifname.rfind("tap", 0) == 0) {
                continue;
            }
            const bool has_dev = fs::exists(entry.path() / "device", ec);
            const bool is_standard_nic = (ifname.rfind("en", 0) == 0 || ifname.rfind("eth", 0) == 0 ||
                                          ifname.rfind("wl", 0) == 0 || ifname.rfind("usb", 0) == 0);
            if (!has_dev && !is_standard_nic) {
                continue;
            }

            PhysicalInterfaceInfo info;
            info.name = ifname;
            info.is_wireless = fs::exists(entry.path() / "wireless", ec) ||
                               fs::exists(entry.path() / "phy80211", ec);

            // Operstate
            std::ifstream op_f(entry.path() / "operstate");
            std::string op_st;
            if (op_f >> op_st) {
                info.operstate = op_st;
            }

            // MAC Address
            std::ifstream mac_f(entry.path() / "address");
            std::string mac_st;
            if (mac_f >> mac_st) {
                info.mac_addr = mac_st;
            }

            // IP Address
            for (const auto& [name, ip] : ip_map) {
                if (name == ifname) {
                    info.ip4_addr = ip;
                    break;
                }
            }

            // Statistics (rx/tx bytes)
            std::ifstream rx_f(entry.path() / "statistics" / "rx_bytes");
            uint64_t rx_bytes = 0;
            if (rx_f >> rx_bytes) {
                info.rx_mb = rx_bytes / (1024 * 1024);
            }

            std::ifstream tx_f(entry.path() / "statistics" / "tx_bytes");
            uint64_t tx_bytes = 0;
            if (tx_f >> tx_bytes) {
                info.tx_mb = tx_bytes / (1024 * 1024);
            }

            list.push_back(std::move(info));
        }
    } catch (...) {}

    std::sort(list.begin(), list.end(), [](const PhysicalInterfaceInfo& a, const PhysicalInterfaceInfo& b) {
        if (a.is_wireless != b.is_wireless) return a.is_wireless > b.is_wireless;
        return a.name < b.name;
    });

    return list;
}

namespace {
std::string trim_nm(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
} // namespace

std::string run_nmcli(const std::vector<std::string>& args, int timeout_ms, int* exit_code_out) {
    std::error_code ec;
    if (!fs::exists("/usr/bin/nmcli", ec)) {
        if (exit_code_out) *exit_code_out = 127;
        return {};
    }
    int pipefd[2]{-1, -1};
    if (::pipe2(pipefd, O_CLOEXEC) != 0) {
        if (exit_code_out) *exit_code_out = 1;
        return {};
    }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        if (exit_code_out) *exit_code_out = 1;
        return {};
    }
    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        ::dup2(pipefd[1], STDERR_FILENO);
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        if (pipefd[1] > 2) ::close(pipefd[1]);
        std::vector<char*> c_args;
        c_args.reserve(args.size() + 2);
        c_args.push_back(const_cast<char*>("/usr/bin/nmcli"));
        for (const auto& a : args) c_args.push_back(const_cast<char*>(a.c_str()));
        c_args.push_back(nullptr);
        ::execv("/usr/bin/nmcli", c_args.data());
        _exit(127);
    }
    ::close(pipefd[1]);
    int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

    std::string out;
    char buf[1024];
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    bool eof = false;
    while (!eof) {
        int rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()).count());
        if (rem <= 0) {
            ::kill(pid, SIGKILL);
            break;
        }
        struct pollfd pfd{};
        pfd.fd = pipefd[0];
        pfd.events = POLLIN;
        int pr = ::poll(&pfd, 1, rem);
        if (pr > 0) {
            while (true) {
                ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
                if (n > 0) {
                    out.append(buf, static_cast<size_t>(n));
                } else if (n == 0) {
                    eof = true;
                    break;
                } else {
                    break;
                }
            }
        } else if (pr == 0) {
            ::kill(pid, SIGKILL);
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    ::close(pipefd[0]);
    int st = 0;
    ::waitpid(pid, &st, 0);
    if (exit_code_out) {
        *exit_code_out = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    return out;
}

std::vector<std::string> split_nmcli_escaped(const std::string& line) {
    std::vector<std::string> cols;
    std::string cur;
    bool esc = false;
    for (char c : line) {
        if (esc) {
            cur.push_back(c);
            esc = false;
        } else if (c == '\\') {
            esc = true;
        } else if (c == ':') {
            cols.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    cols.push_back(std::move(cur));
    return cols;
}

bool nmcli_connect_wifi(const std::string& ssid,
                        const std::string& password,
                        const std::string& preferred_iface,
                        std::string& out_error,
                        int timeout_ms) {
    out_error.clear();
    if (ssid.empty()) {
        out_error = "Network name (SSID) is required.";
        return false;
    }

    int rc = 1;
    std::string ifname = preferred_iface;
    if (ifname.empty()) {
        std::string devs = run_nmcli({"-t", "-f", "DEVICE,TYPE,STATE", "dev"}, 1500, &rc);
        std::istringstream dss(devs);
        std::string line;
        while (std::getline(dss, line)) {
            auto cols = split_nmcli_escaped(line);
            if (cols.size() >= 3 && cols[1] == "wifi" && cols[2] != "unmanaged") {
                ifname = cols[0];
                break;
            }
        }
    }

    if (password.empty()) {
        std::vector<std::string> args = {"--wait", "20", "dev", "wifi", "connect", ssid};
        if (!ifname.empty()) {
            args.push_back("ifname");
            args.push_back(ifname);
        }
        std::string res = trim_nm(run_nmcli(args, timeout_ms, &rc));
        if (rc == 0) return true;
        out_error = res.empty() ? "Connection failed" : res;
        return false;
    }

    // Delete any conflicting saved profiles matching this SSID by name or 802-11-wireless.ssid
    std::string cons = run_nmcli({"-t", "-f", "UUID,NAME,TYPE", "con", "show"}, 2000, nullptr);
    std::istringstream css(cons);
    std::string cline;
    while (std::getline(css, cline)) {
        auto cols = split_nmcli_escaped(cline);
        if (cols.size() < 3 || cols[2] != "802-11-wireless") continue;
        const std::string& uuid = cols[0];
        const std::string& cname = cols[1];
        bool match = (cname == ssid || cname == ("Auto " + ssid));
        if (!match && !uuid.empty()) {
            std::string prof_ssid = trim_nm(run_nmcli({"-g", "802-11-wireless.ssid", "con", "show", "uuid", uuid}, 1200, nullptr));
            if (prof_ssid == ssid) match = true;
        }
        if (match && !uuid.empty()) {
            (void)run_nmcli({"con", "delete", "uuid", uuid}, 2000, nullptr);
        }
    }

    if (ifname.empty()) {
        out_error = "No wireless adapter found";
        return false;
    }

    // Create explicit NetworkManager connection profile (safe key/value properties — no positional password parsing)
    std::vector<std::string> add_args = {
        "con", "add",
        "type", "wifi",
        "ifname", ifname,
        "con-name", ssid,
        "ssid", ssid,
        "wifi-sec.key-mgmt", "wpa-psk",
        "wifi-sec.psk", password
    };
    std::string res = trim_nm(run_nmcli(add_args, 4000, &rc));
    if (rc != 0) {
        out_error = res.empty() ? "Failed to create Wi-Fi profile" : res;
        return false;
    }

    res = trim_nm(run_nmcli({"--wait", "25", "con", "up", "id", ssid}, timeout_ms, &rc));
    if (rc == 0) return true;

    // Retry once with WPA3-Personal (SAE) key-mgmt if AP rejected WPA2-PSK
    int mod_rc = 1;
    (void)run_nmcli({"con", "modify", "id", ssid, "wifi-sec.key-mgmt", "sae", "wifi-sec.psk", password}, 2000, &mod_rc);
    if (mod_rc == 0) {
        std::string res_sae = trim_nm(run_nmcli({"--wait", "25", "con", "up", "id", ssid}, timeout_ms, &rc));
        if (rc == 0) return true;
        if (!res_sae.empty()) res = res_sae;
    }

    // Remove half-configured broken profile on failed authentication so retry starts clean
    (void)run_nmcli({"con", "delete", "id", ssid}, 2000, nullptr);
    out_error = res.empty() ? "Incorrect password or connection timed out" : res;
    return false;
}

static bool is_usb_net_iface(const std::string& ifname) {
    if (ifname.rfind("usb", 0) == 0 || ifname.rfind("enx", 0) == 0) {
        return true;
    }
    std::error_code ec;
    const fs::path devLink = fs::path("/sys/class/net") / ifname / "device";
    if (fs::exists(devLink, ec)) {
        const fs::path canon = fs::weakly_canonical(devLink, ec);
        if (!ec && canon.string().find("/usb") != std::string::npos) {
            return true;
        }
        const fs::path drv = fs::weakly_canonical(devLink / "driver", ec);
        if (!ec) {
            const std::string drvName = drv.filename().string();
            if (drvName == "rndis_host" || drvName == "cdc_ether" ||
                drvName == "cdc_ncm" || drvName == "cdc_eem" ||
                drvName == "ipheth" || drvName == "huawei_cdc_ncm" ||
                drvName == "usbnet") {
                return true;
            }
        }
    }
    return false;
}

static bool has_ipv4_address(const std::string& ifname) {
    struct ifaddrs* ifaddr = nullptr;
    bool found = false;
    if (getifaddrs(&ifaddr) == 0 && ifaddr != nullptr) {
        for (auto* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET || !ifa->ifa_name) continue;
            if (ifname == ifa->ifa_name) {
                found = true;
                break;
            }
        }
        freeifaddrs(ifaddr);
    }
    return found;
}

std::vector<EthernetDeviceInfo> get_ethernet_devices() {
    std::vector<EthernetDeviceInfo> out;
    std::unordered_set<std::string> seen;
    int rc = 1;
    std::string raw = run_nmcli({"-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "dev", "status"}, 1800, &rc);
    if (rc == 0) {
        std::istringstream iss(raw);
        std::string line;
        while (std::getline(iss, line)) {
            auto cols = split_nmcli_escaped(line);
            if (cols.size() < 4 || cols[1] != "ethernet") continue;
            EthernetDeviceInfo info;
            info.device = cols[0];
            info.state = cols[2];
            info.connection = (cols[3] == "--") ? std::string{} : cols[3];
            info.managed = (info.state != "unmanaged");
            info.is_usb = is_usb_net_iface(info.device);

            if (!info.managed) {
                (void)run_nmcli({"dev", "set", info.device, "managed", "yes"}, 1200, nullptr);
            }

            std::ifstream cf("/sys/class/net/" + info.device + "/carrier");
            int car = 0;
            if (cf >> car) info.carrier = (car == 1);
            if (!info.carrier && info.is_usb) {
                info.carrier = true; // USB gadget link is physically plugged even before link UP
            }

            std::ifstream mf("/sys/class/net/" + info.device + "/address");
            mf >> info.mac_addr;

            std::string ip_raw = run_nmcli({"-g", "IP4.ADDRESS[1]", "dev", "show", info.device}, 1000, nullptr);
            ip_raw = trim_nm(ip_raw);
            const auto slash = ip_raw.find('/');
            if (slash != std::string::npos) ip_raw = ip_raw.substr(0, slash);
            info.ip4_addr = ip_raw;
            seen.insert(info.device);
            out.push_back(std::move(info));
        }
    }

    for (const auto& p : get_physical_interfaces("/sys/class/net")) {
        if (p.is_wireless || seen.count(p.name) > 0) continue;
        EthernetDeviceInfo info;
        info.device = p.name;
        info.is_usb = is_usb_net_iface(p.name);
        info.managed = false;
        info.state = (p.operstate == "up" || !p.ip4_addr.empty()) ? "connected" : "disconnected";
        info.ip4_addr = p.ip4_addr;
        info.mac_addr = p.mac_addr;
        info.carrier = (p.operstate == "up") || info.is_usb;
        out.push_back(std::move(info));
    }
    return out;
}

bool nmcli_set_device_connected(const std::string& device, bool connect, std::string& out_error) {
    out_error.clear();
    if (device.empty()) {
        out_error = "No device specified";
        return false;
    }
    if (!connect) {
        int rc = 1;
        std::string res = trim_nm(run_nmcli({"dev", "disconnect", device}, 10000, &rc));
        if (rc == 0) return true;
        out_error = res.empty() ? "Failed to disconnect Ethernet device" : res;
        return false;
    }

    // Ensure NetworkManager manages this interface (essential for newly attached USB tethering)
    (void)run_nmcli({"dev", "set", device, "managed", "yes"}, 2500, nullptr);

    int rc = 1;
    std::string res = trim_nm(run_nmcli({"--wait", "15", "dev", "connect", device}, 16000, &rc));
    if (rc == 0) return true;

    // Look for any saved Ethernet connection profile targeting this interface
    int crc = 1;
    std::string cons = run_nmcli({"-t", "-f", "UUID,DEVICE,TYPE", "con", "show"}, 2000, &crc);
    if (crc == 0) {
        std::istringstream css(cons);
        std::string cline;
        while (std::getline(css, cline)) {
            auto cols = split_nmcli_escaped(cline);
            if (cols.size() >= 3 && cols[1] == device &&
                (cols[2] == "802-3-ethernet" || cols[2] == "ethernet")) {
                int urc = 1;
                std::string ures = trim_nm(run_nmcli({"--wait", "15", "con", "up", "uuid", cols[0]}, 16000, &urc));
                if (urc == 0) return true;
                if (!ures.empty()) res = ures;
            }
        }
    }

    // Create a clean auto-DHCP Ethernet / USB-Tethering profile and bring it up
    const std::string conName = "tinexus-wired-" + device;
    (void)run_nmcli({"con", "delete", "id", conName}, 1500, nullptr);
    int add_rc = 1;
    std::string add_res = trim_nm(run_nmcli({
        "con", "add",
        "type", "ethernet",
        "ifname", device,
        "con-name", conName,
        "autoconnect", "yes",
        "ipv4.method", "auto",
        "ipv6.method", "auto"
    }, 4000, &add_rc));
    if (add_rc == 0) {
        int up_rc = 1;
        std::string up_res = trim_nm(run_nmcli({"--wait", "15", "con", "up", "id", conName}, 16000, &up_rc));
        if (up_rc == 0) return true;
        if (!up_res.empty()) res = up_res;
        (void)run_nmcli({"con", "delete", "id", conName}, 1500, nullptr);
    } else if (!add_res.empty()) {
        res = add_res;
    }

    out_error = res.empty() ? "Failed to activate Ethernet/USB network device" : res;
    return false;
}

bool has_internet_connectivity(std::string* active_iface_out, bool* is_wired_out) {
    bool foundRoute = false;
    std::string defaultIface;
    bool defaultWired = false;

    std::ifstream rf("/proc/net/route");
    if (rf.is_open()) {
        std::string header;
        std::getline(rf, header);
        std::string iface, dest, gw, flagsHex;
        while (rf >> iface >> dest >> gw >> flagsHex) {
            std::string rest;
            std::getline(rf, rest);
            if (iface == "lo") continue;
            if (dest == "00000000") {
                unsigned long flags = 0;
                try { flags = std::stoul(flagsHex, nullptr, 16); } catch (...) {}
                if ((flags & 0x1UL) != 0) {
                    std::error_code ec;
                    const bool isWireless = fs::exists(fs::path("/sys/class/net") / iface / "wireless", ec) ||
                                            fs::exists(fs::path("/sys/class/net") / iface / "phy80211", ec);
                    if (!foundRoute || (!defaultWired && !isWireless)) {
                        foundRoute = true;
                        defaultIface = iface;
                        defaultWired = !isWireless;
                    }
                }
            }
        }
    }

    if (foundRoute && has_ipv4_address(defaultIface)) {
        if (active_iface_out) *active_iface_out = defaultIface;
        if (is_wired_out) *is_wired_out = defaultWired;
        return true;
    }

    int rc = 1;
    std::string conn = trim_nm(run_nmcli({"-t", "-f", "CONNECTIVITY", "general"}, 1500, &rc));
    if (rc == 0 && (conn == "full" || conn == "portal" || conn == "limited")) {
        if (active_iface_out) *active_iface_out = defaultIface;
        if (is_wired_out) *is_wired_out = defaultWired;
        return true;
    }

    int drc = 1;
    std::string devs = run_nmcli({"-t", "-f", "DEVICE,TYPE,STATE", "dev"}, 1200, &drc);
    if (drc == 0) {
        std::istringstream iss(devs);
        std::string line;
        while (std::getline(iss, line)) {
            auto cols = split_nmcli_escaped(line);
            if (cols.size() >= 3 &&
                (cols[2] == "connected" || cols[2].rfind("connected (", 0) == 0)) {
                if (active_iface_out) *active_iface_out = cols[0];
                if (is_wired_out) *is_wired_out = (cols[1] == "ethernet");
                return true;
            }
        }
    }

    if (active_iface_out) active_iface_out->clear();
    if (is_wired_out) *is_wired_out = false;
    return false;
}

} // namespace tinexus::net
