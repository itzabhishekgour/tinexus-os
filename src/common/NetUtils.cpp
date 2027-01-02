// SPDX-License-Identifier: Apache-2.0
#include "common/NetUtils.hpp"
#include "common/logger.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_set>
#include <systemd/sd-bus.h>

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

std::string run_tool_capture(const std::string& exe_path,
                             const std::vector<std::string>& args,
                             int timeout_ms,
                             int* exit_code_out) {
    std::error_code ec;
    if (!fs::exists(exe_path, ec)) {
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
        c_args.push_back(const_cast<char*>(exe_path.c_str()));
        for (const auto& a : args) c_args.push_back(const_cast<char*>(a.c_str()));
        c_args.push_back(nullptr);
        ::execv(exe_path.c_str(), c_args.data());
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

std::string upper_mac(std::string mac) {
    for (char& c : mac) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return mac;
}

int ieee80211_freq_to_chan(int freq_mhz) {
    if (freq_mhz == 2484) return 14;
    if (freq_mhz >= 2412 && freq_mhz <= 2472) return (freq_mhz - 2407) / 5;
    if (freq_mhz >= 5000 && freq_mhz < 5925) return (freq_mhz - 5000) / 5;
    if (freq_mhz >= 5955 && freq_mhz <= 7115) return (freq_mhz - 5950) / 5;
    return 0;
}

std::string format_band_channel(int freq_mhz, int chan_hint) {
    if (freq_mhz <= 0) return {};
    const char* band = (freq_mhz >= 5925) ? "6 GHz" : ((freq_mhz >= 5000) ? "5 GHz" : "2.4 GHz");
    const int ch = (chan_hint > 0) ? chan_hint : ieee80211_freq_to_chan(freq_mhz);
    if (ch > 0) return std::string(band) + " (" + std::to_string(ch) + ")";
    return std::string(band);
}

bool is_valid_ifname(std::string_view name) {
    if (name.empty() || name.size() > 15 || name.front() == '-') return false;
    for (char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

int wifi_gen_rank_from_bitrate_line(std::string_view line, int freq_mhz) {
    // Rank: 0=unknown, 1=b, 2=g, 3=a, 4=n, 5=ac, 6=ax, 7=be
    auto contains_token = [](std::string_view hay, std::string_view tok) {
        size_t pos = 0;
        while ((pos = hay.find(tok, pos)) != std::string_view::npos) {
            const bool left_ok = (pos == 0) || std::isspace(static_cast<unsigned char>(hay[pos - 1]));
            const size_t end = pos + tok.size();
            const bool right_ok = (end == hay.size()) || std::isspace(static_cast<unsigned char>(hay[end]));
            if (left_ok && right_ok) return true;
            pos = end;
        }
        return false;
    };

    if (contains_token(line, "EHT-MCS")) return 7;
    if (contains_token(line, "HE-MCS")) return 6;
    if (contains_token(line, "VHT-MCS")) return 5;
    if (contains_token(line, "HT-MCS") || contains_token(line, "MCS")) return 4;

    // Legacy OFDM / CCK bitrate fallback when no MCS token is present.
    const size_t unit_pos = line.find("MBit/s");
    if (unit_pos != std::string_view::npos) {
        std::string num_str(line.substr(0, unit_pos));
        num_str = trim_nm(num_str);
        char* endp = nullptr;
        const double mbps = std::strtod(num_str.c_str(), &endp);
        if (endp != num_str.c_str() && mbps > 0.0) {
            if (std::fabs(mbps - 1.0) < 0.05 || std::fabs(mbps - 2.0) < 0.05 ||
                std::fabs(mbps - 5.5) < 0.05 || std::fabs(mbps - 11.0) < 0.05) {
                return 1; // 802.11b
            }
            if (std::fabs(mbps - 6.0) < 0.05 || std::fabs(mbps - 9.0) < 0.05 ||
                std::fabs(mbps - 12.0) < 0.05 || std::fabs(mbps - 18.0) < 0.05 ||
                std::fabs(mbps - 24.0) < 0.05 || std::fabs(mbps - 36.0) < 0.05 ||
                std::fabs(mbps - 48.0) < 0.05 || std::fabs(mbps - 54.0) < 0.05) {
                return (freq_mhz >= 4900) ? 3 : 2; // 802.11a vs 802.11g
            }
        }
    }
    return 0;
}

std::string wifi_gen_label(int rank, int freq_mhz) {
    switch (rank) {
        case 7: return "Wi-Fi 7 (802.11be)";
        case 6: return (freq_mhz >= 5925) ? "Wi-Fi 6E (802.11ax)" : "Wi-Fi 6 (802.11ax)";
        case 5: return "Wi-Fi 5 (802.11ac)";
        case 4: return "Wi-Fi 4 (802.11n)";
        case 3: return "802.11a";
        case 2: return "802.11g";
        case 1: return "802.11b";
        default: return {};
    }
}

std::string extract_bitrate_mbps_str(std::string_view rhs) {
    const size_t unit_pos = rhs.find("MBit/s");
    if (unit_pos == std::string_view::npos) return {};
    std::string raw = trim_nm(std::string(rhs.substr(0, unit_pos)));
    char* endp = nullptr;
    const double val = std::strtod(raw.c_str(), &endp);
    if (endp == raw.c_str() || !std::isfinite(val) || val <= 0.0) return {};
    // Strip trailing ".0" (e.g. "300.0" -> "300") while keeping real decimals ("433.3").
    if (raw.size() > 2 && raw.compare(raw.size() - 2, 2, ".0") == 0) {
        raw.resize(raw.size() - 2);
    }
    return raw;
}
} // namespace

IwLinkInfo parse_iw_link_info(std::string_view output) {
    IwLinkInfo info;
    if (output.empty()) return info;

    std::vector<std::string> bitrate_lines;
    std::string text(output);
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = trim_nm(line);
        if (t.empty()) continue;
        if (t.rfind("Not connected", 0) == 0) {
            return IwLinkInfo{};
        }
        if (t.rfind("Connected to ", 0) == 0) {
            info.connected = true;
            continue;
        }
        if (t.rfind("freq:", 0) == 0) {
            const std::string rhs = trim_nm(t.substr(5));
            char* endp = nullptr;
            const double f = std::strtod(rhs.c_str(), &endp);
            if (endp != rhs.c_str() && std::isfinite(f) && f > 0.0) {
                info.freq_mhz = static_cast<int>(std::lround(f));
            }
            continue;
        }
        if (t.rfind("signal:", 0) == 0) {
            const std::string rhs = trim_nm(t.substr(7));
            char* endp = nullptr;
            const long sig = std::strtol(rhs.c_str(), &endp, 10);
            if (endp != rhs.c_str() && sig >= -120 && sig <= 20) {
                info.signal_dbm = static_cast<int>(sig);
                info.has_signal = true;
            }
            continue;
        }
        if (t.rfind("rx bitrate:", 0) == 0) {
            const std::string rhs = trim_nm(t.substr(11));
            info.rx_bitrate = extract_bitrate_mbps_str(rhs);
            bitrate_lines.push_back(rhs);
            continue;
        }
        if (t.rfind("tx bitrate:", 0) == 0) {
            const std::string rhs = trim_nm(t.substr(11));
            info.tx_bitrate = extract_bitrate_mbps_str(rhs);
            bitrate_lines.push_back(rhs);
            continue;
        }
    }

    if (!info.connected) return IwLinkInfo{};

    int best_rank = 0;
    for (const auto& bl : bitrate_lines) {
        best_rank = std::max(best_rank, wifi_gen_rank_from_bitrate_line(bl, info.freq_mhz));
    }
    info.protocol = wifi_gen_label(best_rank, info.freq_mhz);

    if (!info.rx_bitrate.empty() && !info.tx_bitrate.empty()) {
        info.link_speed = info.rx_bitrate + "/" + info.tx_bitrate + " (Mbps)";
    } else if (!info.rx_bitrate.empty()) {
        info.link_speed = info.rx_bitrate + " (Mbps)";
    } else if (!info.tx_bitrate.empty()) {
        info.link_speed = info.tx_bitrate + " (Mbps)";
    }

    return info;
}

std::string run_nmcli(const std::vector<std::string>& args, int timeout_ms, int* exit_code_out) {
    return run_tool_capture("/usr/bin/nmcli", args, timeout_ms, exit_code_out);
}

std::string parse_nmcli_ipv4_output(int rc, std::string_view output) {
    if (rc != 0 || output.empty()) {
        return {};
    }
    auto trim_sv = [](std::string_view sv) -> std::string_view {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
            sv.remove_suffix(1);
        }
        return sv;
    };

    std::istringstream iss{std::string(output)};
    std::string line;
    while (std::getline(iss, line)) {
        std::string_view sv = trim_sv(line);
        if (sv.empty() || sv == "--") {
            continue;
        }
        if (sv.rfind("Error:", 0) == 0) {
            return {};
        }
        // Handle terse "-t -f IP4.ADDRESS" format: "IP4.ADDRESS[1]:10.0.0.2/24"
        if (sv.rfind("IP4.ADDRESS", 0) == 0) {
            const size_t colon = sv.find(':');
            if (colon != std::string_view::npos) {
                sv = trim_sv(sv.substr(colon + 1));
            }
        }
        // Multiple addresses from "-g IP4.ADDRESS" are separated by " | "
        const size_t pipe = sv.find('|');
        if (pipe != std::string_view::npos) {
            sv = trim_sv(sv.substr(0, pipe));
        }
        const size_t slash = sv.find('/');
        if (slash != std::string_view::npos) {
            sv = trim_sv(sv.substr(0, slash));
        }
        std::string candidate(sv);
        struct in_addr addr{};
        if (!candidate.empty() && ::inet_pton(AF_INET, candidate.c_str(), &addr) == 1) {
            return candidate;
        }
    }
    return {};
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

namespace {

constexpr const char* kNmService = "org.freedesktop.NetworkManager";
constexpr const char* kNmPath = "/org/freedesktop/NetworkManager";
constexpr const char* kNmIface = "org.freedesktop.NetworkManager";
constexpr const char* kNmSettingsPath = "/org/freedesktop/NetworkManager/Settings";
constexpr const char* kNmSettingsIface = "org.freedesktop.NetworkManager.Settings";
constexpr const char* kNmConnIface = "org.freedesktop.NetworkManager.Settings.Connection";
constexpr const char* kNmActiveConnIface = "org.freedesktop.NetworkManager.Connection.Active";
constexpr const char* kNmDeviceIface = "org.freedesktop.NetworkManager.Device";

constexpr uint32_t kNmDeviceTypeWifi = 2;
constexpr uint32_t kNmDeviceStateUnmanaged = 10;
constexpr uint32_t kNmActiveStateActivated = 2;
constexpr uint32_t kNmActiveStateDeactivating = 3;
constexpr uint32_t kNmActiveStateDeactivated = 4;

int append_sv_str(sd_bus_message* m, const char* key, const char* val) {
    int r = sd_bus_message_open_container(m, 'e', "sv");
    if (r < 0) return r;
    r = sd_bus_message_append_basic(m, 's', key);
    if (r < 0) return r;
    r = sd_bus_message_open_container(m, 'v', "s");
    if (r < 0) return r;
    r = sd_bus_message_append_basic(m, 's', val);
    if (r < 0) return r;
    r = sd_bus_message_close_container(m);
    if (r < 0) return r;
    return sd_bus_message_close_container(m);
}

int append_sv_bytes(sd_bus_message* m, const char* key, const std::vector<uint8_t>& bytes) {
    int r = sd_bus_message_open_container(m, 'e', "sv");
    if (r < 0) return r;
    r = sd_bus_message_append_basic(m, 's', key);
    if (r < 0) return r;
    r = sd_bus_message_open_container(m, 'v', "ay");
    if (r < 0) return r;
    r = sd_bus_message_append_array(m, 'y', bytes.data(), bytes.size());
    if (r < 0) return r;
    r = sd_bus_message_close_container(m);
    if (r < 0) return r;
    return sd_bus_message_close_container(m);
}

int append_sv_strv(sd_bus_message* m, const char* key, const std::vector<std::string>& vals) {
    int r = sd_bus_message_open_container(m, 'e', "sv");
    if (r < 0) return r;
    r = sd_bus_message_append_basic(m, 's', key);
    if (r < 0) return r;
    r = sd_bus_message_open_container(m, 'v', "as");
    if (r < 0) return r;
    r = sd_bus_message_open_container(m, 'a', "s");
    if (r < 0) return r;
    for (const auto& v : vals) {
        r = sd_bus_message_append_basic(m, 's', v.c_str());
        if (r < 0) return r;
    }
    r = sd_bus_message_close_container(m);
    if (r < 0) return r;
    r = sd_bus_message_close_container(m);
    if (r < 0) return r;
    return sd_bus_message_close_container(m);
}

std::string resolve_current_username() {
    struct passwd pwd{};
    struct passwd* res = nullptr;
    std::array<char, 4096> buf{};
    if (::getpwuid_r(::getuid(), &pwd, buf.data(), buf.size(), &res) != 0 ||
        !res || !res->pw_name || res->pw_name[0] == '\0') {
        return {};
    }
    return std::string(res->pw_name);
}

int build_add_and_activate_message(sd_bus* bus,
                                   const WifiConnectionSpec& spec,
                                   const std::string& password,
                                   const std::string& device_path,
                                   sd_bus_message** out_msg) {
    sd_bus_message* m = nullptr;
    int r = sd_bus_message_new_method_call(bus, &m, kNmService, kNmPath, kNmIface, "AddAndActivateConnection2");
    if (r < 0) return r;

    auto abort_msg = [&]() {
        sd_bus_message_unref(m);
        return r;
    };

    // connection settings: a{sa{sv}}
    if ((r = sd_bus_message_open_container(m, 'a', "{sa{sv}}")) < 0) return abort_msg();

    // "connection" section
    if ((r = sd_bus_message_open_container(m, 'e', "sa{sv}")) < 0) return abort_msg();
    if ((r = sd_bus_message_append_basic(m, 's', "connection")) < 0) return abort_msg();
    if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
    if ((r = append_sv_str(m, "id", spec.id.c_str())) < 0) return abort_msg();
    if ((r = append_sv_str(m, "type", spec.type.c_str())) < 0) return abort_msg();
    if ((r = append_sv_str(m, "uuid", spec.uuid.c_str())) < 0) return abort_msg();
    if ((r = append_sv_strv(m, "permissions", spec.permissions)) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    // "802-11-wireless" section
    if ((r = sd_bus_message_open_container(m, 'e', "sa{sv}")) < 0) return abort_msg();
    if ((r = sd_bus_message_append_basic(m, 's', "802-11-wireless")) < 0) return abort_msg();
    if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
    if ((r = append_sv_bytes(m, "ssid", spec.ssid_bytes)) < 0) return abort_msg();
    if ((r = append_sv_str(m, "mode", spec.mode.c_str())) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    // "802-11-wireless-security" section (omitted cleanly for open networks)
    if (spec.has_security) {
        if ((r = sd_bus_message_open_container(m, 'e', "sa{sv}")) < 0) return abort_msg();
        if ((r = sd_bus_message_append_basic(m, 's', "802-11-wireless-security")) < 0) return abort_msg();
        if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
        if ((r = append_sv_str(m, "key-mgmt", spec.key_mgmt_str.c_str())) < 0) return abort_msg();
        if ((r = append_sv_str(m, "psk", password.c_str())) < 0) return abort_msg();
        if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
        if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
    }

    // "ipv4" section
    if ((r = sd_bus_message_open_container(m, 'e', "sa{sv}")) < 0) return abort_msg();
    if ((r = sd_bus_message_append_basic(m, 's', "ipv4")) < 0) return abort_msg();
    if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
    if ((r = append_sv_str(m, "method", spec.ipv4_method.c_str())) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    // "ipv6" section
    if ((r = sd_bus_message_open_container(m, 'e', "sa{sv}")) < 0) return abort_msg();
    if ((r = sd_bus_message_append_basic(m, 's', "ipv6")) < 0) return abort_msg();
    if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
    if ((r = append_sv_str(m, "method", spec.ipv6_method.c_str())) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    // device object path, specific_object ("/"), empty options a{sv}
    if ((r = sd_bus_message_append_basic(m, 'o', device_path.c_str())) < 0) return abort_msg();
    if ((r = sd_bus_message_append_basic(m, 'o', "/")) < 0) return abort_msg();
    if ((r = sd_bus_message_open_container(m, 'a', "{sv}")) < 0) return abort_msg();
    if ((r = sd_bus_message_close_container(m)) < 0) return abort_msg();

    *out_msg = m;
    return 0;
}

std::string nm_find_wifi_device_path(sd_bus* bus, const std::string& preferred_iface) {
    if (!preferred_iface.empty()) {
        sd_bus_error err = SD_BUS_ERROR_NULL;
        sd_bus_message* reply = nullptr;
        int r = sd_bus_call_method(bus, kNmService, kNmPath, kNmIface, "GetDeviceByIpIface",
                                   &err, &reply, "s", preferred_iface.c_str());
        if (r >= 0 && reply) {
            const char* dev_path = nullptr;
            if (sd_bus_message_read_basic(reply, 'o', &dev_path) >= 0 && dev_path && *dev_path != '\0') {
                std::string res(dev_path);
                sd_bus_message_unref(reply);
                sd_bus_error_free(&err);
                return res;
            }
        }
        if (reply) sd_bus_message_unref(reply);
        sd_bus_error_free(&err);
        return {};
    }

    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    int r = sd_bus_call_method(bus, kNmService, kNmPath, kNmIface, "GetDevices", &err, &reply, "");
    if (r < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        sd_bus_error_free(&err);
        return {};
    }

    std::vector<std::string> devices;
    if (sd_bus_message_enter_container(reply, 'a', "o") >= 0) {
        const char* p = nullptr;
        while (sd_bus_message_read_basic(reply, 'o', &p) > 0) {
            if (p && *p != '\0') devices.emplace_back(p);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);

    for (const auto& dpath : devices) {
        uint32_t dev_type = 0;
        uint32_t dev_state = 0;
        sd_bus_error p_err = SD_BUS_ERROR_NULL;
        if (sd_bus_get_property_trivial(bus, kNmService, dpath.c_str(), kNmDeviceIface, "DeviceType",
                                        &p_err, 'u', &dev_type) < 0 || dev_type != kNmDeviceTypeWifi) {
            sd_bus_error_free(&p_err);
            continue;
        }
        sd_bus_error_free(&p_err);
        if (sd_bus_get_property_trivial(bus, kNmService, dpath.c_str(), kNmDeviceIface, "State",
                                        &p_err, 'u', &dev_state) >= 0 && dev_state != kNmDeviceStateUnmanaged) {
            sd_bus_error_free(&p_err);
            return dpath;
        }
        sd_bus_error_free(&p_err);
    }
    return {};
}

void nm_delete_connection(sd_bus* bus, const std::string& conn_path) {
    if (!bus || conn_path.empty()) return;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    const int r = sd_bus_call_method(bus, kNmService, conn_path.c_str(), kNmConnIface, "Delete", &err, &reply, "");
    if (r < 0) {
        tinexus::log::warn("[NetUtils] Skipping NM profile delete for '{}' ({}): {}",
                           conn_path,
                           err.name ? err.name : "dbus_error",
                           err.message ? err.message : std::strerror(-r));
    }
    if (reply) sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
}

void nm_delete_matching_wifi_profiles(sd_bus* bus, const std::string& ssid, const std::string& username) {
    if (username.empty()) return;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    if (sd_bus_call_method(bus, kNmService, kNmSettingsPath, kNmSettingsIface, "ListConnections", &err, &reply, "") < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        sd_bus_error_free(&err);
        return;
    }

    std::vector<std::string> conn_paths;
    if (sd_bus_message_enter_container(reply, 'a', "o") >= 0) {
        const char* p = nullptr;
        while (sd_bus_message_read_basic(reply, 'o', &p) > 0) {
            if (p && *p != '\0') conn_paths.emplace_back(p);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);

    for (const auto& cpath : conn_paths) {
        sd_bus_error gerr = SD_BUS_ERROR_NULL;
        sd_bus_message* greply = nullptr;
        if (sd_bus_call_method(bus, kNmService, cpath.c_str(), kNmConnIface, "GetSettings", &gerr, &greply, "") < 0 || !greply) {
            if (greply) sd_bus_message_unref(greply);
            sd_bus_error_free(&gerr);
            continue;
        }

        std::string con_type;
        std::string con_id;
        std::string prof_ssid;
        std::vector<std::string> con_permissions;

        if (sd_bus_message_enter_container(greply, 'a', "{sa{sv}}") >= 0) {
            while (sd_bus_message_enter_container(greply, 'e', "sa{sv}") > 0) {
                const char* sec = nullptr;
                if (sd_bus_message_read_basic(greply, 's', &sec) >= 0 && sec &&
                    (std::strcmp(sec, "connection") == 0 || std::strcmp(sec, "802-11-wireless") == 0)) {
                    const bool in_conn = (std::strcmp(sec, "connection") == 0);
                    if (sd_bus_message_enter_container(greply, 'a', "{sv}") >= 0) {
                        while (sd_bus_message_enter_container(greply, 'e', "sv") > 0) {
                            const char* key = nullptr;
                            if (sd_bus_message_read_basic(greply, 's', &key) >= 0 && key) {
                                if (in_conn && (std::strcmp(key, "type") == 0 || std::strcmp(key, "id") == 0) &&
                                    sd_bus_message_verify_type(greply, 'v', "s") > 0) {
                                    if (sd_bus_message_enter_container(greply, 'v', "s") >= 0) {
                                        const char* val = nullptr;
                                        if (sd_bus_message_read_basic(greply, 's', &val) >= 0 && val) {
                                            if (std::strcmp(key, "type") == 0) con_type = val;
                                            else con_id = val;
                                        }
                                        sd_bus_message_exit_container(greply);
                                    }
                                } else if (in_conn && std::strcmp(key, "permissions") == 0 &&
                                           sd_bus_message_verify_type(greply, 'v', "as") > 0) {
                                    if (sd_bus_message_enter_container(greply, 'v', "as") >= 0) {
                                        if (sd_bus_message_enter_container(greply, 'a', "s") >= 0) {
                                            const char* perm = nullptr;
                                            while (sd_bus_message_read_basic(greply, 's', &perm) > 0) {
                                                if (perm && *perm != '\0') con_permissions.emplace_back(perm);
                                            }
                                            sd_bus_message_exit_container(greply);
                                        }
                                        sd_bus_message_exit_container(greply);
                                    }
                                } else if (!in_conn && std::strcmp(key, "ssid") == 0 &&
                                           sd_bus_message_verify_type(greply, 'v', "ay") > 0) {
                                    if (sd_bus_message_enter_container(greply, 'v', "ay") >= 0) {
                                        const void* ptr = nullptr;
                                        size_t len = 0;
                                        if (sd_bus_message_read_array(greply, 'y', &ptr, &len) >= 0 && ptr && len > 0) {
                                            prof_ssid.assign(static_cast<const char*>(ptr), len);
                                        }
                                        sd_bus_message_exit_container(greply);
                                    }
                                } else {
                                    sd_bus_message_skip(greply, "v");
                                }
                            }
                            sd_bus_message_exit_container(greply);
                        }
                        sd_bus_message_exit_container(greply);
                    }
                } else {
                    sd_bus_message_skip(greply, "a{sv}");
                }
                sd_bus_message_exit_container(greply);
            }
            sd_bus_message_exit_container(greply);
        }
        sd_bus_message_unref(greply);
        sd_bus_error_free(&gerr);

        // Only delete profiles owned by the caller; never touch system-wide profiles.
        if (con_type == "802-11-wireless" &&
            wifi_permissions_contain_user(con_permissions, username) &&
            (con_id == ssid || con_id == ("Auto " + ssid) || prof_ssid == ssid)) {
            nm_delete_connection(bus, cpath);
        }
    }
}

struct ActiveConnWaitCtx {
    std::string target_path;
    uint32_t state{0};
    uint32_t reason{0};
    bool terminal{false};
};

int on_active_conn_state_changed(sd_bus_message* m, void* userdata, sd_bus_error*) {
    auto* ctx = static_cast<ActiveConnWaitCtx*>(userdata);
    if (!ctx || ctx->target_path.empty()) return 0;
    const char* mpath = sd_bus_message_get_path(m);
    if (!mpath || ctx->target_path != mpath) return 0;

    uint32_t st = 0;
    uint32_t rsn = 0;
    if (sd_bus_message_read(m, "uu", &st, &rsn) >= 0) {
        ctx->state = st;
        ctx->reason = rsn;
        if (st == kNmActiveStateActivated || st == kNmActiveStateDeactivated) {
            ctx->terminal = true;
        }
    }
    return 0;
}

bool wait_for_active_connection(sd_bus* bus,
                                ActiveConnWaitCtx& ctx,
                                int timeout_ms,
                                std::string& out_error) {
    uint32_t initial_state = 0;
    sd_bus_error serr = SD_BUS_ERROR_NULL;
    if (sd_bus_get_property_trivial(bus, kNmService, ctx.target_path.c_str(), kNmActiveConnIface,
                                    "State", &serr, 'u', &initial_state) < 0) {
        sd_bus_error_free(&serr);
        if (!ctx.terminal) {
            out_error = "Wi-Fi connection failed to initialize.";
            return false;
        }
    } else {
        sd_bus_error_free(&serr);
        ctx.state = initial_state;
        if (initial_state == kNmActiveStateActivated) {
            return true;
        }
        if (initial_state == kNmActiveStateDeactivated) {
            out_error = "Incorrect password or connection rejected.";
            return false;
        }
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1000, timeout_ms));
    while (!ctx.terminal) {
        while (sd_bus_process(bus, nullptr) > 0) {
            if (ctx.terminal) break;
        }
        if (ctx.terminal) break;

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            out_error = "Connection timed out";
            return false;
        }
        const auto rem_us = std::chrono::duration_cast<std::chrono::microseconds>(deadline - now).count();
        const uint64_t wait_us = static_cast<uint64_t>(std::min<int64_t>(rem_us, 1000000LL));
        int wr = sd_bus_wait(bus, wait_us);
        if (wr < 0 && wr != -EINTR) {
            out_error = "Failed while waiting for NetworkManager activation";
            return false;
        }
        if (wr == 0) {
            // Re-check property only on idle 1s slice in case ActiveConnection vanished without DEACTIVATED signal
            uint32_t polled_state = 0;
            sd_bus_error perr = SD_BUS_ERROR_NULL;
            if (sd_bus_get_property_trivial(bus, kNmService, ctx.target_path.c_str(), kNmActiveConnIface,
                                            "State", &perr, 'u', &polled_state) < 0) {
                sd_bus_error_free(&perr);
                break;
            }
            sd_bus_error_free(&perr);
            ctx.state = polled_state;
            if (polled_state == kNmActiveStateActivated) {
                return true;
            }
            if (polled_state == kNmActiveStateDeactivated ||
                (polled_state == kNmActiveStateDeactivating && ctx.reason != 0)) {
                break;
            }
        }
    }

    if (ctx.state == kNmActiveStateActivated) {
        return true;
    }
    if (out_error.empty()) {
        out_error = "Incorrect password or connection timed out";
    }
    return false;
}

} // namespace

std::string wifi_key_mgmt_to_string(WifiKeyMgmt mgmt) {
    switch (mgmt) {
        case WifiKeyMgmt::WpaPsk: return "wpa-psk";
        case WifiKeyMgmt::Sae:    return "sae";
        case WifiKeyMgmt::None:   return {};
    }
    return {};
}

std::vector<WifiKeyMgmt> wifi_key_mgmt_attempts(bool has_password) {
    if (!has_password) {
        return {WifiKeyMgmt::None};
    }
    return {WifiKeyMgmt::WpaPsk, WifiKeyMgmt::Sae};
}

std::string generate_uuid_v4() {
    std::array<uint8_t, 16> bytes{};
    bool seeded = false;
    int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        size_t total = 0;
        while (total < bytes.size()) {
            ssize_t n = ::read(fd, bytes.data() + total, bytes.size() - total);
            if (n > 0) total += static_cast<size_t>(n);
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        ::close(fd);
        seeded = (total == bytes.size());
    }
    if (!seeded) {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        for (size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<uint8_t>(gen() & 0xFFU);
        }
    }
    bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0FU) | 0x40U);
    bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3FU) | 0x80U);

    char buf[37]{};
    std::snprintf(buf, sizeof(buf),
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  bytes[0], bytes[1], bytes[2], bytes[3],
                  bytes[4], bytes[5], bytes[6], bytes[7],
                  bytes[8], bytes[9], bytes[10], bytes[11],
                  bytes[12], bytes[13], bytes[14], bytes[15]);
    return std::string(buf);
}

bool wifi_permissions_contain_user(const std::vector<std::string>& permissions,
                                   const std::string& username) {
    if (username.empty()) return false;
    const std::string exact_colon = "user:" + username + ":";
    const std::string exact_bare = "user:" + username;
    for (const auto& entry : permissions) {
        if (entry == exact_bare || entry.rfind(exact_colon, 0) == 0) {
            return true;
        }
    }
    return false;
}

bool build_wifi_connection_spec(const std::string& ssid,
                                bool has_password,
                                WifiKeyMgmt key_mgmt,
                                const std::string& username,
                                WifiConnectionSpec& out_spec,
                                std::string& out_error,
                                const std::string& uuid) {
    out_error.clear();
    if (ssid.empty()) {
        out_error = "Network name (SSID) is required.";
        return false;
    }
    if (username.empty() || username.find(':') != std::string::npos) {
        out_error = "Unable to resolve current user account for per-user Wi-Fi profile.";
        return false;
    }

    WifiConnectionSpec spec;
    spec.id = ssid;
    spec.uuid = uuid.empty() ? generate_uuid_v4() : uuid;
    spec.type = "802-11-wireless";
    spec.permissions = {"user:" + username + ":"};
    spec.ssid_bytes.assign(ssid.begin(), ssid.end());
    spec.mode = "infrastructure";
    if (has_password && key_mgmt != WifiKeyMgmt::None) {
        spec.has_security = true;
        spec.key_mgmt = key_mgmt;
        spec.key_mgmt_str = wifi_key_mgmt_to_string(key_mgmt);
    } else {
        spec.has_security = false;
        spec.key_mgmt = WifiKeyMgmt::None;
        spec.key_mgmt_str.clear();
    }
    spec.ipv4_method = "auto";
    spec.ipv6_method = "auto";
    out_spec = std::move(spec);
    return true;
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

    const std::string username = resolve_current_username();
    if (username.empty()) {
        out_error = "Unable to resolve current user account for Wi-Fi connection.";
        return false;
    }

    sd_bus* bus = nullptr;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        out_error = "NetworkManager system D-Bus is unavailable.";
        return false;
    }

    const std::string device_path = nm_find_wifi_device_path(bus, preferred_iface);
    if (device_path.empty()) {
        sd_bus_flush_close_unref(bus);
        out_error = "No wireless adapter found";
        return false;
    }

    // Delete only per-user conflicting profiles owned by this caller; leave system-wide profiles intact.
    nm_delete_matching_wifi_profiles(bus, ssid, username);

    const std::vector<WifiKeyMgmt> attempts = wifi_key_mgmt_attempts(!password.empty());
    for (WifiKeyMgmt km : attempts) {
        WifiConnectionSpec spec;
        std::string spec_err;
        if (!build_wifi_connection_spec(ssid, !password.empty(), km, username, spec, spec_err)) {
            out_error = spec_err;
            sd_bus_flush_close_unref(bus);
            return false;
        }

        ActiveConnWaitCtx wait_ctx;
        sd_bus_slot* match_slot = nullptr;
        const int mr = sd_bus_add_match(
            bus, &match_slot,
            "type='signal',sender='org.freedesktop.NetworkManager',"
            "interface='org.freedesktop.NetworkManager.Connection.Active',"
            "member='StateChanged'",
            on_active_conn_state_changed, &wait_ctx);
        if (mr < 0) {
            out_error = "Failed to subscribe to NetworkManager activation events.";
            sd_bus_flush_close_unref(bus);
            return false;
        }

        sd_bus_message* call = nullptr;
        if (build_add_and_activate_message(bus, spec, password, device_path, &call) < 0 || !call) {
            sd_bus_slot_unref(match_slot);
            out_error = "Failed to build Wi-Fi D-Bus connection request.";
            sd_bus_flush_close_unref(bus);
            return false;
        }

        sd_bus_error call_err = SD_BUS_ERROR_NULL;
        sd_bus_message* reply = nullptr;
        const int cr = sd_bus_call(bus, call, 15000000ULL, &call_err, &reply);
        sd_bus_message_unref(call);

        if (cr < 0 || !reply) {
            std::string msg = (call_err.message && *call_err.message) ? call_err.message : "Failed to create Wi-Fi profile";
            if (reply) sd_bus_message_unref(reply);
            sd_bus_error_free(&call_err);
            sd_bus_slot_unref(match_slot);
            out_error = std::move(msg);
            continue;
        }

        const char* settings_cstr = nullptr;
        const char* active_cstr = nullptr;
        std::string settings_path;
        std::string active_path;
        if (sd_bus_message_read(reply, "oo", &settings_cstr, &active_cstr) >= 0) {
            if (settings_cstr) settings_path = settings_cstr;
            if (active_cstr) active_path = active_cstr;
        }
        sd_bus_message_unref(reply);
        sd_bus_error_free(&call_err);

        if (active_path.empty()) {
            sd_bus_slot_unref(match_slot);
            if (!settings_path.empty()) nm_delete_connection(bus, settings_path);
            out_error = "NetworkManager returned an invalid active connection path.";
            continue;
        }

        wait_ctx.target_path = active_path;
        std::string attempt_err;
        const bool ok = wait_for_active_connection(bus, wait_ctx, timeout_ms, attempt_err);
        sd_bus_slot_unref(match_slot);

        if (ok) {
            sd_bus_flush_close_unref(bus);
            return true;
        }

        // Remove failed profile before retrying next key-mgmt or returning error
        if (!settings_path.empty()) {
            nm_delete_connection(bus, settings_path);
        }
        out_error = attempt_err.empty() ? "Incorrect password or connection timed out" : attempt_err;
    }

    sd_bus_flush_close_unref(bus);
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

IfaceIpDetails get_iface_ip_details(const std::string& device, bool query_wireless) {
    IfaceIpDetails details;
    if (device.empty()) return details;

    std::ifstream mf("/sys/class/net/" + device + "/address");
    std::string raw_mac;
    if (mf >> raw_mac) details.mac_addr = upper_mac(raw_mac);

    // 1. Hardware Manufacturer & Description via udevadm hwdb + USB sysfs fallback
    int urc = 1;
    std::string udev_raw = run_tool_capture("/usr/bin/udevadm",
        {"info", "-q", "property", "-p", "/sys/class/net/" + device}, 800, &urc);
    if (urc == 0) {
        std::istringstream uiss(udev_raw);
        std::string uline;
        std::string usb_vendor, usb_model;
        while (std::getline(uiss, uline)) {
            const auto eq = uline.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = uline.substr(0, eq);
            const std::string v = trim_nm(uline.substr(eq + 1));
            if (k == "ID_VENDOR_FROM_DATABASE") details.manufacturer = v;
            else if (k == "ID_MODEL_FROM_DATABASE") details.description = v;
            else if (k == "ID_VENDOR") usb_vendor = v;
            else if (k == "ID_MODEL") usb_model = v;
        }
        if (details.manufacturer.empty()) details.manufacturer = usb_vendor;
        if (details.description.empty()) details.description = usb_model;
    }
    if (details.manufacturer.empty()) {
        std::ifstream vf("/sys/class/net/" + device + "/device/../manufacturer");
        if (vf.is_open()) { std::getline(vf, details.manufacturer); details.manufacturer = trim_nm(details.manufacturer); }
    }
    if (details.description.empty()) {
        std::ifstream pf("/sys/class/net/" + device + "/device/../product");
        if (pf.is_open()) { std::getline(pf, details.description); details.description = trim_nm(details.description); }
    }

    // 2. Driver name + version via ethtool -i (then sysfs fallback)
    int erc = 1;
    std::string eth_raw = run_tool_capture("/usr/sbin/ethtool", {"-i", device}, 800, &erc);
    if (erc != 0) {
        eth_raw = run_tool_capture("/sbin/ethtool", {"-i", device}, 800, &erc);
    }
    if (erc == 0) {
        std::istringstream eiss(eth_raw);
        std::string eline;
        std::string drv_name, drv_ver, fw_ver;
        while (std::getline(eiss, eline)) {
            const auto col = eline.find(':');
            if (col == std::string::npos) continue;
            const std::string k = trim_nm(eline.substr(0, col));
            const std::string v = trim_nm(eline.substr(col + 1));
            if (k == "driver") drv_name = v;
            else if (k == "version") drv_ver = v;
            else if (k == "firmware-version" && v != "N/A") fw_ver = v;
        }
        if (!drv_name.empty() && !drv_ver.empty()) {
            details.driver_version = drv_name + " (" + drv_ver + ")";
        } else if (!drv_ver.empty()) {
            details.driver_version = drv_ver;
        } else {
            details.driver_version = drv_name;
        }
        if (details.description.empty() && !drv_name.empty()) {
            details.description = drv_name + " (" + device + ")";
        }
    }
    if (details.driver_version.empty()) {
        std::error_code ec;
        const fs::path drv_link = fs::weakly_canonical(fs::path("/sys/class/net") / device / "device" / "driver", ec);
        if (!ec && !drv_link.filename().empty()) {
            std::string mod_ver;
            std::ifstream mv(drv_link / "module" / "version");
            if (mv.is_open()) std::getline(mv, mod_ver);
            mod_ver = trim_nm(mod_ver);
            details.driver_version = mod_ver.empty()
                ? drv_link.filename().string()
                : (drv_link.filename().string() + " (" + mod_ver + ")");
        }
    }

    // 3. IPv4 + IPv6 + Gateway + DNS via nmcli (only when NM is reachable)
    // Note: nmcli 1.54+ rejects subscripted fields like IP4.ADDRESS[1] in "dev show".
    auto unescape_nm = [](const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                out.push_back(s[++i]);
            } else {
                out.push_back(s[i]);
            }
        }
        return out;
    };
    int nm_rc = 1;
    std::string dev_raw = run_nmcli(
        {"-g", "IP4.ADDRESS,IP4.GATEWAY,IP4.DNS,IP6.ADDRESS,IP6.GATEWAY,IP6.DNS", "dev", "show", device},
        1000, &nm_rc);
    if (nm_rc == 0) {
        std::istringstream iss(dev_raw);
        std::string line;
        int idx = 0;
        while (std::getline(iss, line)) {
            line = trim_nm(line);
            if (line.rfind("Error:", 0) == 0) break;
            if (idx == 0) {
                const std::string parsed_ip = parse_nmcli_ipv4_output(nm_rc, line);
                if (!parsed_ip.empty()) details.ip4_addr = parsed_ip;
            } else if (idx == 1) {
                details.gateway = unescape_nm(line);
            } else if (idx == 2) {
                std::string dns_clean = unescape_nm(line);
                for (size_t i = 0; i < dns_clean.size(); ++i) {
                    if (dns_clean[i] == '|' || dns_clean[i] == ' ') dns_clean[i] = ',';
                }
                details.dns = dns_clean;
            } else if (idx == 3) {
                std::string first = unescape_nm(line);
                const auto pipe = first.find('|');
                if (pipe != std::string::npos) first = trim_nm(first.substr(0, pipe));
                const auto slash = first.find('/');
                const std::string addr = (slash != std::string::npos) ? first.substr(0, slash) : first;
                if (addr.rfind("fe80:", 0) == 0 || addr.rfind("FE80:", 0) == 0) {
                    details.ipv6_link_local = addr;
                } else if (!addr.empty()) {
                    details.ipv6_addr = addr;
                }
            } else if (idx == 4) {
                details.ipv6_gateway = unescape_nm(line);
            } else if (idx == 5) {
                details.ipv6_dns = unescape_nm(line);
            }
            ++idx;
        }
    }

    // 4. Direct kernel getifaddrs() for exact IPv4, global IPv6, and link-local IPv6%scope
    struct ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) == 0 && ifaddr != nullptr) {
        for (auto* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || !ifa->ifa_name || device != ifa->ifa_name) continue;
            if (ifa->ifa_addr->sa_family == AF_INET && details.ip4_addr.empty()) {
                auto* sa = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
                char ip_buf[INET_ADDRSTRLEN]{};
                if (inet_ntop(AF_INET, &sa->sin_addr, ip_buf, sizeof(ip_buf))) {
                    details.ip4_addr = ip_buf;
                }
            } else if (ifa->ifa_addr->sa_family == AF_INET6) {
                auto* sa6 = reinterpret_cast<struct sockaddr_in6*>(ifa->ifa_addr);
                char ip6_buf[INET6_ADDRSTRLEN]{};
                if (inet_ntop(AF_INET6, &sa6->sin6_addr, ip6_buf, sizeof(ip6_buf))) {
                    std::string s(ip6_buf);
                    if (IN6_IS_ADDR_LINKLOCAL(&sa6->sin6_addr)) {
                        if (sa6->sin6_scope_id > 0) s += "%" + std::to_string(sa6->sin6_scope_id);
                        if (details.ipv6_link_local.empty()) details.ipv6_link_local = s;
                    } else if (!IN6_IS_ADDR_LOOPBACK(&sa6->sin6_addr)) {
                        if (details.ipv6_addr.empty()) details.ipv6_addr = s;
                    }
                }
            }
        }
        freeifaddrs(ifaddr);
    }

    // Fallback to /etc/resolv.conf for DNS when NM didn't return dev DNS (e.g. wpa_supplicant + udhcpc)
    if (details.dns.empty() && details.ipv6_dns.empty() && !details.ip4_addr.empty()) {
        std::ifstream rf("/etc/resolv.conf");
        std::string rline;
        while (std::getline(rf, rline)) {
            rline = trim_nm(rline);
            if (rline.rfind("nameserver", 0) != 0) continue;
            std::string ns = trim_nm(rline.substr(10));
            if (ns.find(':') != std::string::npos) {
                if (!details.ipv6_dns.empty()) details.ipv6_dns += ", ";
                details.ipv6_dns += ns;
            } else if (!ns.empty()) {
                if (!details.dns.empty()) details.dns += ", ";
                details.dns += ns;
            }
        }
    }

    // 5. Wireless Link / Channel / Speed via NetworkManager sd-bus (Device.Wireless + ActiveAccessPoint)
    if (query_wireless) {
        sd_bus* bus = nullptr;
        if (sd_bus_open_system(&bus) >= 0 && bus) {
            const std::string dev_path = nm_find_wifi_device_path(bus, device);
            if (!dev_path.empty()) {
                constexpr const char* kNmWirelessIface = "org.freedesktop.NetworkManager.Device.Wireless";
                constexpr const char* kNmApIface = "org.freedesktop.NetworkManager.AccessPoint";

                uint32_t dev_bitrate_kbps = 0;
                sd_bus_error berr = SD_BUS_ERROR_NULL;
                (void)sd_bus_get_property_trivial(bus, kNmService, dev_path.c_str(),
                                                  kNmWirelessIface, "Bitrate",
                                                  &berr, 'u', &dev_bitrate_kbps);
                sd_bus_error_free(&berr);

                std::string ap_path;
                sd_bus_error aperr = SD_BUS_ERROR_NULL;
                sd_bus_message* ap_reply = nullptr;
                if (sd_bus_get_property(bus, kNmService, dev_path.c_str(),
                                        kNmWirelessIface, "ActiveAccessPoint",
                                        &aperr, &ap_reply, "o") >= 0 && ap_reply) {
                    const char* ap_cstr = nullptr;
                    if (sd_bus_message_read_basic(ap_reply, 'o', &ap_cstr) >= 0 && ap_cstr) {
                        ap_path = ap_cstr;
                    }
                }
                if (ap_reply) sd_bus_message_unref(ap_reply);
                sd_bus_error_free(&aperr);

                uint32_t freq_mhz = 0;
                uint8_t strength_pct = 0;
                uint32_t ap_max_bitrate_kbps = 0;
                if (!ap_path.empty() && ap_path != "/") {
                    sd_bus_error ferr = SD_BUS_ERROR_NULL;
                    (void)sd_bus_get_property_trivial(bus, kNmService, ap_path.c_str(),
                                                      kNmApIface, "Frequency",
                                                      &ferr, 'u', &freq_mhz);
                    sd_bus_error_free(&ferr);

                    sd_bus_error sterr = SD_BUS_ERROR_NULL;
                    (void)sd_bus_get_property_trivial(bus, kNmService, ap_path.c_str(),
                                                      kNmApIface, "Strength",
                                                      &sterr, 'y', &strength_pct);
                    sd_bus_error_free(&sterr);
                    (void)strength_pct;

                    sd_bus_error merr = SD_BUS_ERROR_NULL;
                    (void)sd_bus_get_property_trivial(bus, kNmService, ap_path.c_str(),
                                                      kNmApIface, "MaxBitrate",
                                                      &merr, 'u', &ap_max_bitrate_kbps);
                    sd_bus_error_free(&merr);
                }

                if (freq_mhz > 0) {
                    details.band_channel = format_band_channel(static_cast<int>(freq_mhz), 0);
                }
                const uint32_t eff_kbps = (dev_bitrate_kbps > 0) ? dev_bitrate_kbps : ap_max_bitrate_kbps;
                if (eff_kbps > 0) {
                    const uint32_t mbps = (eff_kbps + 500U) / 1000U;
                    if (mbps > 0) {
                        details.link_speed = std::to_string(mbps) + " (Mbps)";
                    }
                }
            }
            sd_bus_flush_close_unref(bus);
        }
        // Query live nl80211 link state via `iw dev <iface> link` for PHY protocol
        // generation (802.11n/ac/ax/be) and negotiated RX/TX bitrates that NetworkManager
        // D-Bus does not expose. No shell invocation; strict interface name validation.
        details.protocol.clear();
        if (is_valid_ifname(device)) {
            int iw_rc = 127;
            std::string iw_out = run_tool_capture("/usr/sbin/iw", {"dev", device, "link"}, 1500, &iw_rc);
            if (iw_rc == 127) {
                iw_out = run_tool_capture("/usr/bin/iw", {"dev", device, "link"}, 1500, &iw_rc);
            }
            if (iw_rc == 0 && !iw_out.empty()) {
                const IwLinkInfo iw = parse_iw_link_info(iw_out);
                if (iw.connected) {
                    if (!iw.protocol.empty()) {
                        details.protocol = iw.protocol;
                    }
                    if (details.band_channel.empty() && iw.freq_mhz > 0) {
                        details.band_channel = format_band_channel(iw.freq_mhz, 0);
                    }
                    if (!iw.link_speed.empty()) {
                        details.link_speed = iw.link_speed;
                    }
                }
            }
        }
    }

    return details;
}

std::vector<SavedWifiProfile> get_saved_wifi_profiles() {
    std::vector<SavedWifiProfile> out;
    int rc = 1;
    std::string raw = run_nmcli({"-t", "-f", "NAME,UUID,TYPE,AUTOCONNECT", "con", "show"}, 1800, &rc);
    if (rc != 0) return out;
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        auto cols = split_nmcli_escaped(line);
        if (cols.size() < 4 || cols[2] != "802-11-wireless" || cols[0].empty()) continue;
        SavedWifiProfile prof;
        prof.name = cols[0];
        prof.uuid = cols[1];
        prof.autoconnect = (cols[3] == "yes" || cols[3] == "true");
        out.push_back(std::move(prof));
    }
    return out;
}

bool nmcli_forget_wifi(const std::string& ssid, std::string& out_error) {
    out_error.clear();
    if (ssid.empty()) {
        out_error = "Network name is required.";
        return false;
    }
    int rc = 1;
    bool deleted_any = false;
    std::string cons = run_nmcli({"-t", "-f", "UUID,NAME,TYPE", "con", "show"}, 2000, &rc);
    if (rc == 0) {
        std::istringstream css(cons);
        std::string cline;
        while (std::getline(css, cline)) {
            auto cols = split_nmcli_escaped(cline);
            if (cols.size() < 3 || cols[2] != "802-11-wireless") continue;
            const std::string& uuid = cols[0];
            const std::string& cname = cols[1];
            bool match = (cname == ssid || cname == ("Auto " + ssid));
            if (!match && !uuid.empty()) {
                int prc = 1;
                std::string prof_ssid = trim_nm(run_nmcli({"-g", "802-11-wireless.ssid", "con", "show", "uuid", uuid}, 1200, &prc));
                if (prc == 0 && prof_ssid == ssid) match = true;
            }
            if (match && !uuid.empty()) {
                int drc = 1;
                std::string dres = trim_nm(run_nmcli({"con", "delete", "uuid", uuid}, 2500, &drc));
                if (drc == 0) deleted_any = true;
                else if (out_error.empty() && !dres.empty()) out_error = dres;
            }
        }
    }
    if (deleted_any) return true;
    int drc = 1;
    std::string dres = trim_nm(run_nmcli({"con", "delete", "id", ssid}, 2500, &drc));
    if (drc == 0) return true;
    if (out_error.empty()) out_error = dres.empty() ? "Saved Wi-Fi profile not found" : dres;
    return false;
}

std::vector<EthernetDeviceInfo> get_ethernet_devices() {
    std::vector<EthernetDeviceInfo> out;
    std::unordered_set<std::string> seen;
    int rc = 1;
    std::string raw = run_nmcli({"-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "dev", "status"}, 1800, &rc);
    auto fill_details = [](EthernetDeviceInfo& info) {
        const auto details = get_iface_ip_details(info.device, false);
        if (!details.mac_addr.empty()) info.mac_addr = details.mac_addr;
        if (!details.ip4_addr.empty()) info.ip4_addr = details.ip4_addr;
        info.gateway = details.gateway;
        info.dns = details.dns;
        info.ipv6_addr = details.ipv6_addr;
        info.ipv6_link_local = details.ipv6_link_local;
        info.ipv6_gateway = details.ipv6_gateway;
        info.ipv6_dns = details.ipv6_dns;
        info.manufacturer = details.manufacturer;
        info.description = details.description;
        info.driver_version = details.driver_version;
    };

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

            std::ifstream spf("/sys/class/net/" + info.device + "/speed");
            int spd = 0;
            if (spf >> spd && spd > 0) info.speed_mbps = spd;

            uint64_t rxb = 0, txb = 0;
            std::ifstream rxf("/sys/class/net/" + info.device + "/statistics/rx_bytes");
            if (rxf >> rxb) info.rx_mb = rxb / (1024 * 1024);
            std::ifstream txf("/sys/class/net/" + info.device + "/statistics/tx_bytes");
            if (txf >> txb) info.tx_mb = txb / (1024 * 1024);

            fill_details(info);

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
        info.mac_addr = upper_mac(p.mac_addr);
        info.rx_mb = p.rx_mb;
        info.tx_mb = p.tx_mb;
        std::ifstream spf("/sys/class/net/" + info.device + "/speed");
        int spd = 0;
        if (spf >> spd && spd > 0) info.speed_mbps = spd;
        info.carrier = (p.operstate == "up") || info.is_usb;
        fill_details(info);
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
