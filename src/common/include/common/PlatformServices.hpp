// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <vector>
#include <sys/types.h>

namespace tinexus::platform {

enum class KillPolicy {
    Allow = 0,
    StrongWarning = 1,
    Blocked = 2
};

struct ServiceInfo {
    std::string id;
    std::string name;
    std::string role;
    pid_t pid{0};
    bool active{false};
    std::string status_str{"STANDBY"};
    bool is_protected{false}; // True for tinexus-serviced, tinexus-comp, tinexus-session, tinexus-lock
    bool can_restart{false};  // True only when tinexus-serviced confirms non-critical supervised restart
};

class PlatformServices {
public:
    /**
     * @brief Discovers Tinexus platform services and their active PIDs in a single /proc pass.
     */
    static std::vector<ServiceInfo> query_supervised_services();

    /**
     * @brief Looks up a specific process PID by executable basename (fallback cmdline/comm).
     */
    static pid_t find_pid_by_name(const std::string& comm_name);

    /**
     * @brief Resolves executable/cmdline/comm identity for a single PID cleanly (handles 15-char comm truncation).
     */
    static void read_pid_names(pid_t pid, std::string& out_exe_base, std::string& out_cmdline_base, std::string& out_comm);

    /**
     * @brief Classifies kill policy (Blocked / StrongWarning / Allow) without full /proc scans.
     */
    static KillPolicy classify_kill_policy(pid_t pid,
                                           const std::string& exe_base,
                                           const std::string& cmdline_base,
                                           const std::string& comm,
                                           pid_t self_pid = 0);

    /**
     * @brief Checks if a specific process PID belongs to a blocked core platform daemon (or PID <= 1).
     */
    static bool is_protected_pid(pid_t pid);
};

} // namespace tinexus::platform
