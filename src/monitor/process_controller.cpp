// SPDX-License-Identifier: GPL-2.0-or-later
#include "monitor/process_controller.hpp"
#include "common/PlatformServices.hpp"
#include "common/logger.hpp"
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace tinexus::monitor {

bool ProcessController::read_process_starttime(pid_t pid, uint64_t& out_start_time) {
    out_start_time = 0;
    if (pid <= 0) return false;

    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", static_cast<int>(pid));
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;

    char buf[1024];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';

    const char* rparen = std::strrchr(buf, ')');
    if (!rparen || rparen[1] == '\0') return false;

    char state = 'S';
    int ppid = 0;
    unsigned long utime = 0;
    unsigned long stime = 0;
    long num_threads = 0;
    unsigned long long starttime = 0;
    const int parsed = std::sscanf(
        rparen + 2,
        "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %ld %*d %llu",
        &state, &ppid, &utime, &stime, &num_threads, &starttime);
    if (parsed < 6 || starttime == 0) return false;

    out_start_time = static_cast<uint64_t>(starttime);
    return true;
}

bool ProcessController::signal_process_verified(pid_t pid,
                                                uint64_t expected_start_time,
                                                int sig,
                                                pid_t self_pid,
                                                std::string& out_error) {
    out_error.clear();
    if (pid <= 1) {
        out_error = "Protected system PID cannot be signaled.";
        return false;
    }
    if (expected_start_time == 0) {
        out_error = "Missing process start-time token; aborted to prevent PID-reuse hazard.";
        return false;
    }

    int pidfd = -1;
#ifdef SYS_pidfd_open
    pidfd = static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
    if (pidfd < 0 && errno != ENOSYS) {
        const int err = errno;
        out_error = (err == ESRCH)
            ? "Process no longer exists."
            : std::string("Cannot open process handle: ") + std::strerror(err);
        return false;
    }
#endif

    uint64_t live_start = 0;
    if (!read_process_starttime(pid, live_start)) {
        if (pidfd >= 0) close(pidfd);
        out_error = "Process exited before signal delivery.";
        return false;
    }
    if (live_start != expected_start_time) {
        if (pidfd >= 0) close(pidfd);
        out_error = "PID was reused by another process; action aborted.";
        return false;
    }

    std::string exe_base, cmd_base, comm;
    tinexus::platform::PlatformServices::read_pid_names(pid, exe_base, cmd_base, comm);
    const auto policy = tinexus::platform::PlatformServices::classify_kill_policy(
        pid, exe_base, cmd_base, comm, self_pid);
    if (policy == tinexus::platform::KillPolicy::Blocked) {
        if (pidfd >= 0) close(pidfd);
        out_error = "Protected core platform process; signaling is blocked.";
        return false;
    }

    int rc = -1;
#ifdef SYS_pidfd_send_signal
    if (pidfd >= 0) {
        rc = static_cast<int>(syscall(SYS_pidfd_send_signal, pidfd, sig, nullptr, 0));
    } else
#endif
    {
        rc = kill(pid, sig);
    }
    const int send_err = errno;
    if (pidfd >= 0) close(pidfd);

    if (rc != 0) {
        if (send_err == EPERM || send_err == EACCES) {
            out_error = "Permission denied while signaling PID " + std::to_string(pid) + ".";
        } else if (send_err == ESRCH) {
            out_error = "Process already exited.";
        } else {
            out_error = std::string("Signal failed: ") + std::strerror(send_err);
        }
        return false;
    }

    log::info("ProcessController: Sent signal {} to PID {} (starttime={})", sig, pid, expected_start_time);
    return true;
}

bool ProcessController::terminate_process_verified(pid_t pid,
                                                   uint64_t expected_start_time,
                                                   bool force,
                                                   pid_t self_pid,
                                                   std::string& out_error) {
    return signal_process_verified(pid, expected_start_time, force ? SIGKILL : SIGTERM, self_pid, out_error);
}

bool ProcessController::suspend_process_verified(pid_t pid,
                                                 uint64_t expected_start_time,
                                                 pid_t self_pid,
                                                 std::string& out_error) {
    return signal_process_verified(pid, expected_start_time, SIGSTOP, self_pid, out_error);
}

bool ProcessController::resume_process_verified(pid_t pid,
                                                uint64_t expected_start_time,
                                                pid_t self_pid,
                                                std::string& out_error) {
    return signal_process_verified(pid, expected_start_time, SIGCONT, self_pid, out_error);
}

bool ProcessController::terminate_process(pid_t pid, bool force) {
    uint64_t st = 0;
    std::string err;
    if (!read_process_starttime(pid, st)) return false;
    return terminate_process_verified(pid, st, force, getpid(), err);
}

bool ProcessController::suspend_process(pid_t pid) {
    uint64_t st = 0;
    std::string err;
    if (!read_process_starttime(pid, st)) return false;
    return suspend_process_verified(pid, st, getpid(), err);
}

bool ProcessController::resume_process(pid_t pid) {
    uint64_t st = 0;
    std::string err;
    if (!read_process_starttime(pid, st)) return false;
    return resume_process_verified(pid, st, getpid(), err);
}

} // namespace tinexus::monitor
