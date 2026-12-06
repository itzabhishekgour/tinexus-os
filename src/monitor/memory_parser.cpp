// SPDX-License-Identifier: GPL-2.0-or-later
#include "monitor/memory_parser.hpp"
#include "common/MemoryInfo.hpp"
#include "common/logger.hpp"

namespace tinexus::monitor {

MemoryMetrics MemoryParser::parse_memory() {
    MemoryMetrics mem;
    const auto info = tinexus::common::read_memory_info("/proc/meminfo");
    if (!info.valid) {
        log::error("MemoryParser: Failed to open /proc/meminfo");
        return mem;
    }

    mem.total_ram_bytes = info.total_bytes;
    mem.available_ram_bytes = info.available_bytes;
    mem.used_ram_bytes = info.used_bytes;
    mem.free_ram_bytes = info.free_bytes;
    mem.buffers_bytes = info.buffers_bytes;
    mem.cached_bytes = info.cached_bytes;
    mem.sreclaimable_bytes = info.sreclaimable_bytes;
    mem.total_swap_bytes = info.swap_total_bytes;
    mem.free_swap_bytes = info.swap_free_bytes;
    mem.used_swap_bytes = info.swap_used_bytes;
    return mem;
}

} // namespace tinexus::monitor
