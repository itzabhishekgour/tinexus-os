// SPDX-License-Identifier: Apache-2.0
#include "common/PlatformServices.hpp"
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <unordered_map>
#include <unistd.h>
#include <climits>

namespace tinexus::platform {

namespace {

std::string basename_of(std::string_view p) {
    auto slash = p.find_last_of('/');
    std::string_view base = (slash != std::string_view::npos) ? p.substr(slash + 1) : p;
    auto sp = base.find(' ');
    if (sp != std::string_view::npos) base = base.substr(0, sp);
    return std::string(base);
}

bool matches_binary_name(std::string_view target,
                         std::string_view exe_base,
                         std::string_view cmdline_base,
                         std::string_view comm) {
    if (!exe_base.empty() && exe_base == target) return true;
    if (!cmdline_base.empty() && cmdline_base == target) return true;
    // Only fall back to /proc/[pid]/comm when both untruncated paths are unavailable
    if (exe_base.empty() && cmdline_base.empty() && !comm.empty()) {
        if (comm == target) return true;
        if (comm.size() >= 15 && target.size() > 15 && target.rfind(comm, 0) == 0) return true;
    }
    return false;
}

} // namespace

void PlatformServices::read_pid_names(pid_t pid,
                                      std::string& out_exe_base,
                                      std::string& out_cmdline_base,
                                      std::string& out_comm) {
    out_exe_base.clear();
    out_cmdline_base.clear();
    out_comm.clear();
    if (pid <= 0) return;

    char path_buf[64];
    char exe_buf[PATH_MAX];
    std::snprintf(path_buf, sizeof(path_buf), "/proc/%d/exe", static_cast<int>(pid));
    ssize_t len = readlink(path_buf, exe_buf, sizeof(exe_buf) - 1);
    if (len > 0) {
        exe_buf[len] = '\0';
        out_exe_base = basename_of(std::string_view(exe_buf, static_cast<size_t>(len)));
    }

    std::snprintf(path_buf, sizeof(path_buf), "/proc/%d/cmdline", static_cast<int>(pid));
    int fd_cmd = open(path_buf, O_RDONLY | O_CLOEXEC);
    if (fd_cmd >= 0) {
        char cmd_buf[512];
        ssize_t n_cmd = read(fd_cmd, cmd_buf, sizeof(cmd_buf) - 1);
        close(fd_cmd);
        if (n_cmd > 0) {
            size_t argv0_len = strnlen(cmd_buf, static_cast<size_t>(n_cmd));
            out_cmdline_base = basename_of(std::string_view(cmd_buf, argv0_len));
        }
    }

    std::snprintf(path_buf, sizeof(path_buf), "/proc/%d/comm", static_cast<int>(pid));
    int fd_comm = open(path_buf, O_RDONLY | O_CLOEXEC);
    if (fd_comm >= 0) {
        char cbuf[64];
        ssize_t n_comm = read(fd_comm, cbuf, sizeof(cbuf) - 1);
        close(fd_comm);
        if (n_comm > 0) {
            while (n_comm > 0 && (cbuf[n_comm - 1] == '\n' || cbuf[n_comm - 1] == '\r')) {
                --n_comm;
            }
            out_comm.assign(cbuf, static_cast<size_t>(n_comm));
        }
    }
}

KillPolicy PlatformServices::classify_kill_policy(pid_t pid,
                                                  const std::string& exe_base,
                                                  const std::string& cmdline_base,
                                                  const std::string& comm,
                                                  pid_t self_pid) {
    if (pid <= 1) {
        return KillPolicy::Blocked;
    }

    static constexpr std::array<const char*, 7> kBlockedBins = {
        "tinexus-serviced",
        "tinexus-comp",
        "dbus-daemon",
        "dbus-broker",
        "dbus-broker-launch",
        "tinexus-session",
        "tinexus-lock"
    };
    for (const char* bin : kBlockedBins) {
        if (matches_binary_name(bin, exe_base, cmdline_base, comm)) {
            return KillPolicy::Blocked;
        }
    }

    if (self_pid > 0 && pid == self_pid) {
        return KillPolicy::StrongWarning;
    }

    static constexpr std::array<const char*, 5> kWarnBins = {
        "tinexus-shell",
        "tinexus-dock",
        "tinexus-desktop",
        "tinexus-polkit-agent",
        "tinexus-monitor"
    };
    for (const char* bin : kWarnBins) {
        if (matches_binary_name(bin, exe_base, cmdline_base, comm)) {
            return KillPolicy::StrongWarning;
        }
    }

    return KillPolicy::Allow;
}

pid_t PlatformServices::find_pid_by_name(const std::string& comm_name) {
    DIR* dir = opendir("/proc");
    if (!dir) return 0;

    struct dirent* ent;
    pid_t found_pid = 0;

    while ((ent = readdir(dir)) != nullptr) {
        if (ent->d_type != DT_DIR) continue;
        if (!std::isdigit(static_cast<unsigned char>(ent->d_name[0]))) continue;
        char* endp = nullptr;
        long pval = std::strtol(ent->d_name, &endp, 10);
        if (!endp || *endp != '\0' || pval <= 0) continue;

        pid_t pid = static_cast<pid_t>(pval);
        std::string exe_base, cmd_base, comm;
        read_pid_names(pid, exe_base, cmd_base, comm);
        if (matches_binary_name(comm_name, exe_base, cmd_base, comm)) {
            found_pid = pid;
            break;
        }
    }
    closedir(dir);
    return found_pid;
}

std::vector<ServiceInfo> PlatformServices::query_supervised_services() {
    struct DaemonMeta {
        const char* id;
        const char* bin;
        const char* role;
        bool is_protected;
    };

    static constexpr DaemonMeta daemons[] = {
        {"serviced",      "tinexus-serviced",      "Platform Supervisor (Supervision Tree)", true},
        {"comp",          "tinexus-comp",          "Wayland Compositor & DRM Server",        true},
        {"session",       "tinexus-session",       "Session Lifecycle & Environment",        true},
        {"lock",          "tinexus-lock",          "Screen Locker & PAM Gatekeeper",         true},
        {"shell",         "tinexus-shell",         "Top Bar, Overview & Window HUD",         false},
        {"dock",          "tinexus-dock",          "Application Dock & Stacks",              false},
        {"desktop",       "tinexus-desktop",       "Desktop Layer & Icons Surface",          false},
        {"wallpaper",     "tinexus-wallpaper",     "Layer-Shell Wallpaper Renderer",         false},
        {"polkit-agent",  "tinexus-polkit-agent",  "Polkit Authorization Dialog",            false},
        {"ipcd",          "tinexus-ipcd",          "IPC Broker & Router Daemon",             false},
        {"searchd",       "tinexus-searchd",       "Ranking Engine & Index Daemon",          false},
        {"notifications", "tinexus-notifications", "Desktop Notification Daemon",            false},
        {"clipd",         "tinexus-clipd",         "Wayland Clipboard History Daemon",       false},
        {"settings",      "tinexus-settings",      "Configuration Authority Daemon",         false}
    };

    // Single /proc pass across all processes instead of O(N_daemons * N_procs)
    std::unordered_map<std::string, pid_t> activePids;
    if (DIR* dir = opendir("/proc")) {
        struct dirent* ent;
        while ((ent = readdir(dir)) != nullptr) {
            if (ent->d_type != DT_DIR) continue;
            if (!std::isdigit(static_cast<unsigned char>(ent->d_name[0]))) continue;
            char* endp = nullptr;
            long pval = std::strtol(ent->d_name, &endp, 10);
            if (!endp || *endp != '\0' || pval <= 0) continue;

            pid_t pid = static_cast<pid_t>(pval);
            std::string exe_base, cmd_base, comm;
            read_pid_names(pid, exe_base, cmd_base, comm);
            for (const auto& d : daemons) {
                if (activePids.find(d.bin) == activePids.end() &&
                    matches_binary_name(d.bin, exe_base, cmd_base, comm)) {
                    activePids[d.bin] = pid;
                }
            }
        }
        closedir(dir);
    }

    std::vector<ServiceInfo> services;
    services.reserve(sizeof(daemons) / sizeof(daemons[0]));

    for (const auto& d : daemons) {
        ServiceInfo info;
        info.id = d.id;
        info.name = d.bin;
        info.role = d.role;
        info.is_protected = d.is_protected;
        info.can_restart = false; // Enabled only when serviced explicitly reports manageable non-critical unit
        auto it = activePids.find(d.bin);
        info.pid = (it != activePids.end()) ? it->second : 0;

        if (info.pid > 0) {
            info.active = true;
            info.status_str = "ACTIVE (PID " + std::to_string(info.pid) + ")";
        } else {
            info.active = false;
            info.status_str = "STANDBY";
        }
        services.push_back(std::move(info));
    }

    return services;
}

bool PlatformServices::is_protected_pid(pid_t pid) {
    if (pid <= 1) return true;
    std::string exe_base, cmd_base, comm;
    read_pid_names(pid, exe_base, cmd_base, comm);
    return classify_kill_policy(pid, exe_base, cmd_base, comm, 0) == KillPolicy::Blocked;
}

} // namespace tinexus::platform
