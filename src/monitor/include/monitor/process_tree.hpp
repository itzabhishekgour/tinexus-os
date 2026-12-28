// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_MONITOR_PROCESS_TREE_HPP
#define TINEXUS_MONITOR_PROCESS_TREE_HPP

#include "monitor/metrics_snapshot.hpp"
#include <vector>
#include <unordered_map>
#include <chrono>
#include <string>
#include <sys/types.h>

namespace tinexus::monitor {

class ProcessTree {
public:
    ProcessTree();
    ~ProcessTree() = default;

    std::vector<ProcessInfo> discover_processes(uint32_t cpu_core_count = 0);

private:
    struct PrevProcStats {
        uint64_t start_time_ticks{0};
        uint64_t utime_stime{0};
        uint64_t read_bytes{0};
        uint64_t write_bytes{0};
    };

    struct CachedStaticMeta {
        uint64_t start_time_ticks{0};
        uid_t uid{1000};
        std::string name;
        std::string exe_base;
        std::string cmdline;
        std::string user;
        std::string icon_name;
        bool has_app_icon{false};
        bool is_system_daemon{false};
        bool is_protected{false};
        bool requires_strong_warning{false};
        bool io_denied{false};
        std::string kill_policy{"allow"};
    };

    long m_page_size{4096};
    uint32_t m_default_cores{1};
    pid_t m_self_pid{0};
    uid_t m_current_uid{0};
    uint64_t m_prev_total_jiffies{0};
    std::chrono::steady_clock::time_point m_prev_scan_time{};
    bool m_has_prev_scan{false};

    std::unordered_map<pid_t, PrevProcStats> m_prev_proc_stats;
    std::unordered_map<pid_t, CachedStaticMeta> m_static_cache;
    std::unordered_map<uid_t, std::string> m_uid_cache;

    uint64_t read_total_jiffies();
    std::string resolve_username(uid_t uid);
};

} // namespace tinexus::monitor

#endif // TINEXUS_MONITOR_PROCESS_TREE_HPP
