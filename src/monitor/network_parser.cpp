// SPDX-License-Identifier: GPL-2.0-or-later
#include "monitor/network_parser.hpp"
#include "common/logger.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>

namespace tinexus::monitor {

NetworkMetrics NetworkParser::parse_network() {
    NetworkMetrics net;
    auto now = std::chrono::steady_clock::now();

    std::ifstream file("/proc/net/dev");
    if (!file.is_open()) return net;

    std::string line;
    // Skip two header lines
    std::getline(file, line);
    std::getline(file, line);

    uint64_t total_rx_bytes = 0;
    uint64_t total_tx_bytes = 0;
    uint64_t best_up_traffic = 0;
    std::string up_iface;
    uint64_t max_iface_traffic = 0;
    std::string traffic_iface;
    std::string first_non_lo;

    while (std::getline(file, line)) {
        auto colon = line.find(':');
        if (colon == std::string::npos) continue;

        std::string iface = line.substr(0, colon);
        // Trim spaces
        auto start = iface.find_first_not_of(" \t");
        if (start != std::string::npos) iface = iface.substr(start);

        if (iface == "lo") continue; // Skip loopback

        std::istringstream ss(line.substr(colon + 1));
        uint64_t rx_bytes, rx_packets, rx_errs, rx_drop, rx_fifo, rx_frame, rx_compressed, rx_multicast;
        uint64_t tx_bytes;

        if (ss >> rx_bytes >> rx_packets >> rx_errs >> rx_drop >> rx_fifo >> rx_frame >> rx_compressed >> rx_multicast >> tx_bytes) {
            total_rx_bytes += rx_bytes;
            total_tx_bytes += tx_bytes;

            if (first_non_lo.empty()) first_non_lo = iface;

            const uint64_t sum_bytes = rx_bytes + tx_bytes;
            std::string oper;
            std::ifstream opf("/sys/class/net/" + iface + "/operstate");
            if (opf.is_open()) opf >> oper;

            if (oper == "up" && (up_iface.empty() || sum_bytes > best_up_traffic)) {
                best_up_traffic = sum_bytes;
                up_iface = iface;
            }
            if (sum_bytes > max_iface_traffic) {
                max_iface_traffic = sum_bytes;
                traffic_iface = iface;
            }
        }
    }

    if (!up_iface.empty()) {
        net.active_interface = up_iface;
    } else if (!traffic_iface.empty()) {
        net.active_interface = traffic_iface;
    } else {
        net.active_interface = first_non_lo; // Empty ("Offline" in UI) if no NIC exists
    }

    if (m_has_prev) {
        double elapsed_sec = std::chrono::duration<double>(now - m_prev_time).count();
        if (elapsed_sec > 0.05) {
            uint64_t d_rx = (total_rx_bytes >= m_prev_rx_bytes)
                                ? (total_rx_bytes - m_prev_rx_bytes)
                                : 0;
            uint64_t d_tx = (total_tx_bytes >= m_prev_tx_bytes)
                                ? (total_tx_bytes - m_prev_tx_bytes)
                                : 0;

            net.rx_bytes_sec = static_cast<uint64_t>(static_cast<double>(d_rx) / elapsed_sec);
            net.tx_bytes_sec = static_cast<uint64_t>(static_cast<double>(d_tx) / elapsed_sec);
        }
    }

    m_prev_rx_bytes = total_rx_bytes;
    m_prev_tx_bytes = total_tx_bytes;
    m_prev_time = now;
    m_has_prev = true;

    return net;
}

} // namespace tinexus::monitor
