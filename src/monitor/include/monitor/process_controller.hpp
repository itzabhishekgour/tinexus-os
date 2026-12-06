// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <sys/types.h>

namespace tinexus::monitor {

class ProcessController {
public:
    static bool read_process_starttime(pid_t pid, uint64_t& out_start_time);

    static bool signal_process_verified(pid_t pid,
                                        uint64_t expected_start_time,
                                        int sig,
                                        pid_t self_pid,
                                        std::string& out_error);

    static bool terminate_process_verified(pid_t pid,
                                           uint64_t expected_start_time,
                                           bool force,
                                           pid_t self_pid,
                                           std::string& out_error);

    static bool suspend_process_verified(pid_t pid,
                                         uint64_t expected_start_time,
                                         pid_t self_pid,
                                         std::string& out_error);

    static bool resume_process_verified(pid_t pid,
                                        uint64_t expected_start_time,
                                        pid_t self_pid,
                                        std::string& out_error);

    static bool terminate_process(pid_t pid, bool force = false);
    static bool suspend_process(pid_t pid);
    static bool resume_process(pid_t pid);
};

} // namespace tinexus::monitor
