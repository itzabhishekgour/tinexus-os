// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>

namespace tinexus::common {

struct MemoryInfo {
    uint64_t total_bytes{0};
    uint64_t available_bytes{0};
    uint64_t used_bytes{0};
    uint64_t free_bytes{0};
    uint64_t buffers_bytes{0};
    uint64_t cached_bytes{0};
    uint64_t sreclaimable_bytes{0};
    uint64_t swap_total_bytes{0};
    uint64_t swap_free_bytes{0};
    uint64_t swap_used_bytes{0};
    bool valid{false};

    double total_gib() const {
        return static_cast<double>(total_bytes) / (1024.0 * 1024.0 * 1024.0);
    }

    double used_gib() const {
        return static_cast<double>(used_bytes) / (1024.0 * 1024.0 * 1024.0);
    }

    double available_gib() const {
        return static_cast<double>(available_bytes) / (1024.0 * 1024.0 * 1024.0);
    }

    double used_percent() const {
        return total_bytes > 0
            ? (static_cast<double>(used_bytes) * 100.0) / static_cast<double>(total_bytes)
            : 0.0;
    }
};

/**
 * @brief Reads authoritative Linux memory statistics from /proc/meminfo.
 *
 * Uses MemTotal - MemAvailable (matching Activity Monitor / htop / free -h)
 * with a fallback to MemFree + Buffers + Cached + SReclaimable when
 * MemAvailable is unavailable.
 */
inline MemoryInfo read_memory_info(const std::string& meminfo_path = "/proc/meminfo") {
    MemoryInfo info;
    std::ifstream file(meminfo_path);
    if (!file.is_open()) {
        return info;
    }

    uint64_t mem_total_kb = 0;
    uint64_t mem_free_kb = 0;
    uint64_t mem_avail_kb = 0;
    uint64_t buffers_kb = 0;
    uint64_t cached_kb = 0;
    uint64_t sreclaimable_kb = 0;
    uint64_t swap_total_kb = 0;
    uint64_t swap_free_kb = 0;
    bool has_total = false;
    bool has_avail = false;

    std::string key;
    uint64_t val = 0;
    std::string unit;
    while (file >> key >> val) {
        std::getline(file, unit);
        if (key == "MemTotal:") {
            mem_total_kb = val;
            has_total = true;
        } else if (key == "MemAvailable:") {
            mem_avail_kb = val;
            has_avail = true;
        } else if (key == "MemFree:") {
            mem_free_kb = val;
        } else if (key == "Buffers:") {
            buffers_kb = val;
        } else if (key == "Cached:") {
            cached_kb = val;
        } else if (key == "SReclaimable:") {
            sreclaimable_kb = val;
        } else if (key == "SwapTotal:") {
            swap_total_kb = val;
        } else if (key == "SwapFree:") {
            swap_free_kb = val;
        }
    }

    if (!has_total || mem_total_kb == 0) {
        return info;
    }

    info.total_bytes = mem_total_kb * uint64_t{1024};
    if (has_avail) {
        info.available_bytes = std::min<uint64_t>(info.total_bytes, mem_avail_kb * uint64_t{1024});
    } else {
        uint64_t reclaimable_kb = mem_free_kb + buffers_kb + cached_kb + sreclaimable_kb;
        info.available_bytes = std::min<uint64_t>(info.total_bytes, reclaimable_kb * uint64_t{1024});
    }
    info.free_bytes = mem_free_kb * uint64_t{1024};
    info.buffers_bytes = buffers_kb * uint64_t{1024};
    info.cached_bytes = cached_kb * uint64_t{1024};
    info.sreclaimable_bytes = sreclaimable_kb * uint64_t{1024};
    info.used_bytes = (info.total_bytes > info.available_bytes)
        ? (info.total_bytes - info.available_bytes)
        : 0;

    info.swap_total_bytes = swap_total_kb * uint64_t{1024};
    info.swap_free_bytes = std::min<uint64_t>(info.swap_total_bytes, swap_free_kb * uint64_t{1024});
    info.swap_used_bytes = (info.swap_total_bytes > info.swap_free_bytes)
        ? (info.swap_total_bytes - info.swap_free_bytes)
        : 0;

    info.valid = true;
    return info;
}

inline std::string format_memory_summary(const MemoryInfo& info) {
    if (!info.valid) {
        return "Unknown";
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (info.total_gib() >= 1.0) {
        oss << info.total_gib() << " GB (" << info.used_gib() << " GB used)";
    } else {
        uint64_t total_mb = info.total_bytes / (1024ULL * 1024ULL);
        uint64_t used_mb = info.used_bytes / (1024ULL * 1024ULL);
        oss << total_mb << " MB (" << used_mb << " MB used)";
    }
    return oss.str();
}

} // namespace tinexus::common
