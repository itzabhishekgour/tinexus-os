// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings/WifiManager.hpp"
#include "common/logger.hpp"
#include "common/NetUtils.hpp"

#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <sstream>

namespace tinexus::settings_ui {

namespace {
inline bool safe_exists(const std::string& path_str) noexcept {
    try {
        std::error_code ec;
        return std::filesystem::exists(path_str, ec) && !ec;
    } catch (...) {
        return false;
    }
}

std::string trim_str(const std::string& s) {
    auto start = s.find_first_not_of(" \t\r\n\"");
    if (start == std::string::npos) return "";
    auto end = s.find_last_not_of(" \t\r\n\"");
    return s.substr(start, end - start + 1);
}

std::string run_nmcli_cmd(const std::vector<std::string>& args, int timeout_ms = 5000, int* exit_code_out = nullptr) {
    if (!safe_exists("/usr/bin/nmcli")) {
        if (exit_code_out) *exit_code_out = 127;
        return "";
    }
    int pipefd[2]{-1, -1};
    if (::pipe2(pipefd, O_CLOEXEC) != 0) {
        if (exit_code_out) *exit_code_out = 1;
        return "";
    }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        if (exit_code_out) *exit_code_out = 1;
        return "";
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
                if (n > 0) out.append(buf, static_cast<size_t>(n));
                else if (n == 0) { eof = true; break; }
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else if (errno == EINTR) continue;
                else { eof = true; break; }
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
    while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (exit_code_out) {
        *exit_code_out = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    return out;
}

bool is_nm_running() {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wfree-nonheap-object"
    int rc = 1;
    std::string out = run_nmcli_cmd({"-t", "-f", "RUNNING", "general"}, 1200, &rc);
#pragma GCC diagnostic pop
    return rc == 0 && out.find("running") != std::string::npos;
}

std::vector<std::string> split_nmcli_escaped(const std::string& line) {
    std::vector<std::string> fields;
    std::string cur;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size() && (line[i + 1] == ':' || line[i + 1] == '\\')) {
            cur.push_back(line[i + 1]);
            ++i;
        } else if (line[i] == ':') {
            fields.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(line[i]);
        }
    }
    fields.push_back(cur);
    return fields;
}
} // namespace

WifiManager& WifiManager::instance() {
    static WifiManager s_instance;
    return s_instance;
}

WifiManager::WifiManager() {
    try {
        tinexus::log::info("[WifiManager] Initializing native Wi-Fi engine...");
        trigger_scan();
    } catch (const std::exception& e) {
        tinexus::log::error("[WifiManager] Exception during initialization: {}", e.what());
    } catch (...) {
        tinexus::log::error("[WifiManager] Unknown exception during initialization");
    }
}

WifiManager::~WifiManager() {
    if (m_scan_thread.joinable()) {
        m_scan_thread.join();
    }
    if (m_connect_thread.joinable()) {
        m_connect_thread.join();
    }
}

bool WifiManager::has_wifi_hardware() const noexcept {
    auto res = tinexus::net::probe_primary_wifi_interface("/sys/class/net", "/sys/class/rfkill", 0);
    return res.state != tinexus::net::WifiHardwareState::NotDetected;
}

std::string WifiManager::get_active_interface() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_active_iface.empty()) {
        return m_active_iface;
    }
    auto res = tinexus::net::probe_primary_wifi_interface("/sys/class/net", "/sys/class/rfkill", 0);
    return res.iface_name;
}

void WifiManager::set_wifi_enabled(bool enabled) {
    try {
        m_wifi_enabled.store(enabled);
        if (!is_nm_running()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_connected_ssid.clear();
            m_ip_address.clear();
            m_networks.clear();
            m_status_message = "NetworkManager is unavailable";
            return;
        }
        int rc = 1;
        run_nmcli_cmd({"radio", "wifi", enabled ? "on" : "off"}, 2500, &rc);
        if (!enabled) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_connected_ssid.clear();
            m_ip_address.clear();
            m_networks.clear();
            m_status_message = "Wi-Fi is turned off";
        } else {
            trigger_scan();
        }
    } catch (const std::exception& e) {
        tinexus::log::error("[WifiManager] Error in set_wifi_enabled: {}", e.what());
    } catch (...) {}
}

void WifiManager::trigger_scan() {
    if (m_is_scanning.load()) {
        m_pending_rescan.store(true);
        return;
    }

    if (m_scan_thread.joinable()) {
        m_scan_thread.join();
    }

    m_pending_rescan.store(false);
    m_is_scanning.store(true);
    m_scan_thread = std::thread(&WifiManager::scan_worker, this);
}

std::vector<WifiNetwork> WifiManager::get_networks() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_networks;
}

std::string WifiManager::get_connected_ssid() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_connected_ssid;
}

std::string WifiManager::get_connecting_ssid() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_connecting_ssid;
}

std::string WifiManager::get_ip_address() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_ip_address;
}

std::string WifiManager::get_status_message() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status_message;
}

int WifiManager::get_connected_signal_bars() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_connected_signal_bars;
}

void WifiManager::connect(const std::string& ssid, const std::string& password) {
    if (m_is_connecting.load()) return;

    if (m_connect_thread.joinable()) {
        m_connect_thread.join();
    }

    m_is_connecting.store(true);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_connecting_ssid = ssid;
        m_status_message = "Connecting to " + ssid + "...";
    }

    m_connect_thread = std::thread(&WifiManager::connect_worker, this, ssid, password);
}

void WifiManager::disconnect() {
    if (!is_nm_running()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_connected_ssid.clear();
        m_ip_address.clear();
        m_status_message = "NetworkManager is unavailable";
        for (auto& net : m_networks) {
            net.is_connected = false;
        }
        return;
    }
    std::string iface = get_active_interface();
    if (!iface.empty()) {
        int rc = 1;
        run_nmcli_cmd({"dev", "disconnect", iface}, 3000, &rc);
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_connected_ssid.clear();
    m_ip_address.clear();
    m_status_message = "Disconnected";
    for (auto& net : m_networks) {
        net.is_connected = false;
    }
}

// Retained for legacy unit-test contract compatibility until test_wifi_backend_contracts migrates to NM/D-Bus.
std::string WifiManager::build_wpa_supplicant_config() {
    return "ctrl_interface=DIR=/var/run/wpa_supplicant GROUP=netdev\nupdate_config=1\n";
}

void WifiManager::refresh_status_internal() {
    if (!is_nm_running()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_connected_ssid.clear();
        m_ip_address.clear();
        m_connected_signal_bars = 0;
        for (auto& net : m_networks) {
            net.is_connected = false;
        }
        m_status_message = "NetworkManager is unavailable";
        return;
    }

    int rc = 1;
    std::string raw = run_nmcli_cmd({"-t", "-f", "ACTIVE,SSID,SIGNAL", "dev", "wifi"}, 2000, &rc);
    std::string cur_ssid;
    int bars = 0;
    if (rc == 0) {
        std::istringstream iss(raw);
        std::string line;
        while (std::getline(iss, line)) {
            auto cols = split_nmcli_escaped(line);
            if (cols.size() >= 3 && cols[0] == "yes") {
                cur_ssid = cols[1];
                int sig = 50;
                try { sig = std::clamp(std::stoi(cols[2]), 0, 100); } catch (...) {}
                bars = (sig >= 75) ? 4 : (sig >= 50) ? 3 : (sig >= 25) ? 2 : 1;
                break;
            }
        }
    }
    std::string iface = get_active_interface();
    std::string ip;
    if (!iface.empty()) {
        int irc = 1;
        std::string ip_raw = run_nmcli_cmd({"-t", "-f", "IP4.ADDRESS", "dev", "show", iface}, 1500, &irc);
        auto col = ip_raw.find(':');
        if (col != std::string::npos) {
            ip = trim_str(ip_raw.substr(col + 1));
            auto slash = ip.find('/');
            if (slash != std::string::npos) ip = ip.substr(0, slash);
        }
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_connected_ssid = cur_ssid;
    m_ip_address = ip;
    m_connected_signal_bars = bars;
    for (auto& net : m_networks) {
        net.is_connected = (!cur_ssid.empty() && net.ssid == cur_ssid);
    }
    m_status_message = !cur_ssid.empty() ? "Connected" : (m_networks.empty() ? "No Wi-Fi networks found" : "Not Connected");
}

void WifiManager::scan_worker() {
    do {
        m_is_scanning.store(true);
        scan_worker_once();
    } while (m_pending_rescan.exchange(false));
    m_is_scanning.store(false);
}

void WifiManager::scan_worker_once() {
    try {
        if (is_nm_running()) {
            int rc = 1;
            std::string radio = trim_str(run_nmcli_cmd({"radio", "wifi"}, 1200, &rc));
            if (radio == "disabled") {
                m_wifi_enabled.store(false);
                std::lock_guard<std::mutex> lock(m_mutex);
                m_networks.clear();
                m_status_message = "Wi-Fi is turned off";
                m_is_scanning.store(false);
                return;
            }
            m_wifi_enabled.store(true);

            std::string raw = run_nmcli_cmd({"-t", "-f", "ACTIVE,SSID,BSSID,SIGNAL,SECURITY", "dev", "wifi", "list", "--rescan", "yes"}, 7000, &rc);
            if (rc == 0) {
                std::vector<WifiNetwork> parsed;
                std::string active_ssid;
                int active_bars = 0;
                std::istringstream iss(raw);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.empty()) continue;
                    auto cols = split_nmcli_escaped(line);
                    if (cols.size() < 5) continue;
                    const bool is_active = (cols[0] == "yes");
                    const std::string ssid = cols[1];
                    if (ssid.empty()) continue;

                    int sig_pct = 50;
                    try { sig_pct = std::clamp(std::stoi(cols[3]), 0, 100); } catch (...) {}
                    int bars = (sig_pct >= 75) ? 4 : (sig_pct >= 50) ? 3 : (sig_pct >= 25) ? 2 : 1;

                    WifiNetwork net;
                    net.ssid = ssid;
                    net.bssid = cols[2];
                    net.signal_dbm = -100 + (sig_pct / 2);
                    net.signal_bars = bars;
                    net.frequency_mhz = 2412;
                    net.security_str = (cols[4].empty() || cols[4] == "--") ? "Open" : cols[4];
                    net.is_secured = (net.security_str != "Open");
                    net.is_connected = is_active;
                    if (is_active) {
                        active_ssid = ssid;
                        active_bars = bars;
                    }
                    auto it = std::find_if(parsed.begin(), parsed.end(), [&](const WifiNetwork& n) { return n.ssid == net.ssid; });
                    if (it == parsed.end()) parsed.push_back(net);
                    else if (net.is_connected || net.signal_bars > it->signal_bars) *it = net;
                }
                std::sort(parsed.begin(), parsed.end(), [](const WifiNetwork& a, const WifiNetwork& b) {
                    if (a.is_connected != b.is_connected) return a.is_connected > b.is_connected;
                    return a.signal_bars > b.signal_bars;
                });

                std::string nm_iface = get_active_interface();
                std::string ip4;
                if (!nm_iface.empty()) {
                    int irc = 1;
                    std::string ip_raw = run_nmcli_cmd({"-t", "-f", "IP4.ADDRESS", "dev", "show", nm_iface}, 1500, &irc);
                    auto col = ip_raw.find(':');
                    if (col != std::string::npos) {
                        ip4 = trim_str(ip_raw.substr(col + 1));
                        auto slash = ip4.find('/');
                        if (slash != std::string::npos) ip4 = ip4.substr(0, slash);
                    }
                }
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_networks = std::move(parsed);
                    m_connected_ssid = active_ssid;
                    m_connected_signal_bars = active_bars;
                    m_ip_address = ip4;
                    if (!nm_iface.empty()) m_active_iface = nm_iface;
                    m_status_message = active_ssid.empty() ? "Disconnected" : "Connected";
                }
                m_is_scanning.store(false);
                return;
            }
        }

        // Probe sysfs/rfkill asynchronously to distinguish missing hardware or rfkill switch from NetworkManager failure.
        auto hw_res = tinexus::net::probe_primary_wifi_interface("/sys/class/net", "/sys/class/rfkill", 3000);

        if (hw_res.state == tinexus::net::WifiHardwareState::NotDetected) {
            tinexus::log::info("[WifiManager] No physical Wi-Fi hardware detected after 3000ms probe.");
            std::lock_guard<std::mutex> lock(m_mutex);
            m_networks.clear();
            m_active_iface.clear();
            m_status_message = "No Wi-Fi Hardware Detected";
            m_is_scanning.store(false);
            return;
        }

        if (hw_res.state == tinexus::net::WifiHardwareState::BlockedRfkill) {
            tinexus::log::warn("[WifiManager] Wi-Fi adapter '{}' is blocked by rfkill switch/airplane mode.", hw_res.iface_name);
            std::lock_guard<std::mutex> lock(m_mutex);
            m_networks.clear();
            m_active_iface = hw_res.iface_name;
            m_status_message = "Wi-Fi is disabled (Hardware switch / Airplane mode)";
            m_is_scanning.store(false);
            return;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_active_iface = hw_res.iface_name;
            m_networks.clear();
            m_connected_ssid.clear();
            m_ip_address.clear();
            m_connected_signal_bars = 0;
            m_status_message = is_nm_running() ? "Failed to scan Wi-Fi networks" : "NetworkManager is unavailable";
        }
    } catch (const std::exception& e) {
        tinexus::log::error("[WifiManager] Exception in scan_worker: {}", e.what());
    } catch (...) {
        tinexus::log::error("[WifiManager] Unknown exception in scan_worker");
    }
    m_is_scanning.store(false);
}

// Retained for legacy unit-test contract compatibility until test_wifi_backend_contracts migrates to NM/D-Bus.
std::vector<std::string> WifiManager::build_wpa_network_commands(const std::string& net_id,
                                                                 const std::string& ssid,
                                                                 const std::string& password) {
    std::vector<std::string> cmds;
    cmds.push_back("SET_NETWORK " + net_id + " ssid \"" + ssid + "\"");
    if (!password.empty()) {
        cmds.push_back("SET_NETWORK " + net_id + " psk \"" + password + "\"");
        cmds.push_back("SET_NETWORK " + net_id + " key_mgmt WPA-PSK WPA-PSK-SHA256 SAE");
        cmds.push_back("SET_NETWORK " + net_id + " ieee80211w 1"); // 1 = optional PMF (WPA3 transition mode compliant)
        cmds.push_back("SET_NETWORK " + net_id + " proto RSN WPA");
        cmds.push_back("SET_NETWORK " + net_id + " pairwise CCMP"); // CCMP ONLY (Strictly zero TKIP in pairwise!)
        cmds.push_back("SET_NETWORK " + net_id + " group CCMP TKIP"); // Group cipher legacy fallback
    } else {
        cmds.push_back("SET_NETWORK " + net_id + " key_mgmt NONE");
    }
    return cmds;
}

std::vector<std::string> WifiManager::build_dhcp_client_args(const std::string& iface,
                                                             const std::string& hostname) {
    return {
        "-i", iface,
        "-s", "/usr/share/udhcpc/default.script",
        "-x", "hostname:" + hostname,
        "-q", "-n"
    };
}

void WifiManager::connect_worker(std::string ssid, std::string password) {
    try {
        if (!is_nm_running()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_connecting_ssid.clear();
            m_status_message = "NetworkManager is unavailable";
            m_is_connecting.store(false);
            return;
        }

        std::string iface = get_active_interface();
        std::string err_str;
        const bool ok = tinexus::net::nmcli_connect_wifi(ssid, password, iface, err_str, 25000);
        if (ok) {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_connected_ssid = ssid;
                m_connecting_ssid.clear();
                m_status_message = "Connected";
            }
            m_is_connecting.store(false);
            scan_worker();
            return;
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        m_connecting_ssid.clear();
        m_status_message = err_str.empty() ? "Connection failed. Verify password." : err_str;
    } catch (const std::exception& e) {
        tinexus::log::error("[WifiManager] Exception in connect_worker: {}", e.what());
    } catch (...) {
        tinexus::log::error("[WifiManager] Unknown exception in connect_worker");
    }
    m_is_connecting.store(false);
}

} // namespace tinexus::settings_ui
