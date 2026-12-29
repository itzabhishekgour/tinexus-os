// SPDX-License-Identifier: GPL-2.0-or-later
#include "monitor/process_tree.hpp"
#include <common/PlatformServices.hpp>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pwd.h>
#include <charconv>
#include <climits>
#include <cstring>
#include <cstdio>
#include <cctype>
#include <algorithm>
#include <sstream>

namespace tinexus::monitor {

namespace {

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::pair<std::string, bool> resolve_icon_for_process(const std::string& name_lower,
                                                      const std::string& exe_lower) {
    if (name_lower.find("firefox") != std::string::npos || exe_lower.find("firefox") != std::string::npos) {
        return {"firefox", true};
    }
    if (name_lower.find("chrom") != std::string::npos || exe_lower.find("chrom") != std::string::npos) {
        return {"chromium", true};
    }
    if (name_lower == "tinexus-files" || exe_lower == "tinexus-files") {
        return {"tinexus-files", true};
    }
    if (name_lower.rfind("tinexus-setting", 0) == 0 || exe_lower.rfind("tinexus-setting", 0) == 0) {
        return {"preferences-system", true};
    }
    if (name_lower == "tinexus-terminal" || exe_lower == "tinexus-terminal" ||
        name_lower == "foot" || exe_lower == "foot") {
        return {"utilities-terminal", true};
    }
    if (name_lower == "tinexus-monitor" || exe_lower == "tinexus-monitor") {
        return {"utilities-system-monitor", true};
    }
    if (name_lower == "tinexus-store" || exe_lower == "tinexus-store") {
        return {"system-software-install", true};
    }
    if (name_lower == "tinexus-edit" || exe_lower == "tinexus-edit") {
        return {"accessories-text-editor", true};
    }
    if (name_lower == "tinexus-photos" || exe_lower == "tinexus-photos") {
        return {"image-viewer", true};
    }
    if (name_lower == "tinexus-calc" || exe_lower == "tinexus-calc") {
        return {"accessories-calculator", true};
    }
    if (name_lower.find("pipewire") != std::string::npos ||
        name_lower.find("wireplumber") != std::string::npos ||
        name_lower.find("pulse") != std::string::npos) {
        return {"audio-card", true};
    }
    if (name_lower.find("networkmanager") != std::string::npos ||
        name_lower.find("wpa_supplicant") != std::string::npos) {
        return {"network-wireless", true};
    }
    return {{}, false};
}

} // namespace

ProcessTree::ProcessTree() {
    m_page_size = sysconf(_SC_PAGESIZE);
    if (m_page_size <= 0) m_page_size = 4096;
    long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    m_default_cores = (nprocs > 0) ? static_cast<uint32_t>(nprocs) : 1u;
    m_self_pid = getpid();
    m_current_uid = getuid();
}

uint64_t ProcessTree::read_total_jiffies() {
    int fd = open("/proc/stat", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;

    char buf[512];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';

    uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    if (std::sscanf(buf, "cpu %lu %lu %lu %lu %lu %lu %lu %lu",
                    &user, &nice, &system, &idle, &iowait, &irq, &softirq, &steal) >= 4) {
        return user + nice + system + idle + iowait + irq + softirq + steal;
    }
    return 0;
}

std::string ProcessTree::resolve_username(uid_t uid) {
    auto it = m_uid_cache.find(uid);
    if (it != m_uid_cache.end()) {
        return it->second;
    }

    struct passwd* pw = getpwuid(uid);
    std::string name = pw ? pw->pw_name : std::to_string(uid);
    m_uid_cache[uid] = name;
    return name;
}

std::vector<ProcessInfo> ProcessTree::discover_processes(uint32_t cpu_core_count) {
    std::vector<ProcessInfo> list;
    const uint32_t cores = (cpu_core_count > 0) ? cpu_core_count : m_default_cores;

    auto now = std::chrono::steady_clock::now();
    uint64_t curr_total_jiffies = read_total_jiffies();
    double elapsed_sec = m_has_prev_scan
                             ? std::chrono::duration<double>(now - m_prev_scan_time).count()
                             : 1.0;
    if (elapsed_sec <= 0.05) elapsed_sec = 1.0;

    uint64_t d_total_jiffies = (m_has_prev_scan && curr_total_jiffies >= m_prev_total_jiffies)
                                   ? (curr_total_jiffies - m_prev_total_jiffies)
                                   : 0;

    std::unordered_map<pid_t, PrevProcStats> next_proc_stats;
    next_proc_stats.reserve(m_prev_proc_stats.size() + 32);

    std::unordered_map<pid_t, CachedStaticMeta> next_static_cache;
    next_static_cache.reserve(m_static_cache.size() + 32);

    if (m_uid_cache.size() > 512) {
        m_uid_cache.clear();
    }

    DIR* dir = opendir("/proc");
    if (!dir) return list;

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (ent->d_type != DT_DIR) continue;
        const char* name_begin = ent->d_name;
        const size_t name_len = std::strlen(name_begin);
        if (name_len == 0) continue;
        bool all_digits = true;
        for (size_t i = 0; i < name_len; ++i) {
            if (!std::isdigit(static_cast<unsigned char>(name_begin[i]))) {
                all_digits = false;
                break;
            }
        }
        if (!all_digits) continue;

        pid_t pid = 0;
        const char* name_end = name_begin + name_len;
        auto [ptr, ec] = std::from_chars(name_begin, name_end, pid);
        if (ec != std::errc{} || ptr != name_end || pid <= 0) continue;

        char pid_buf[16];
        std::snprintf(pid_buf, sizeof(pid_buf), "%d", static_cast<int>(pid));

        char path_buf[32];
        char read_buf[1024];

        // 1. Single /proc/[pid]/stat read via dirfd-relative openat (avoids full path lookup)
        std::snprintf(path_buf, sizeof(path_buf), "%d/stat", static_cast<int>(pid));
        int fd_stat = openat(dirfd(dir), path_buf, O_RDONLY | O_CLOEXEC);
        if (fd_stat < 0) continue;

        ssize_t n_stat = read(fd_stat, read_buf, sizeof(read_buf) - 1);
        close(fd_stat);
        if (n_stat <= 0) continue;
        read_buf[n_stat] = '\0';

        char* lparen = std::strchr(read_buf, '(');
        char* rparen = std::strrchr(read_buf, ')');
        if (!lparen || !rparen || rparen <= lparen) continue;

        *rparen = '\0';
        std::string comm_raw(lparen + 1);
        *rparen = ')';

        const char* p_after = rparen + 2;

        char state_ch = 'S';
        int ppid = 0;
        unsigned long utime = 0, stime = 0;
        long num_threads = 1;
        unsigned long long starttime_ull = 0;
        long rss_pages = 0;
        if (std::sscanf(p_after,
                        "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %ld %*d %llu %*u %ld",
                        &state_ch, &ppid, &utime, &stime, &num_threads, &starttime_ull, &rss_pages) < 6) {
            continue;
        }

        const uint64_t start_time_ticks = static_cast<uint64_t>(starttime_ull);
        const uint64_t rss_bytes = (rss_pages > 0)
            ? (static_cast<uint64_t>(rss_pages) * static_cast<uint64_t>(m_page_size))
            : 0;
        const bool is_kthread = (ppid == 2 || pid == 2);

        // 2. Reuse static per-(PID, starttime) metadata on steady-state refreshes (zero string copy)
        auto cache_it = m_static_cache.find(pid);
        CachedStaticMeta* metaPtr = nullptr;
        if (cache_it != m_static_cache.end() && cache_it->second.start_time_ticks == start_time_ticks) {
            metaPtr = &next_static_cache.emplace(pid, std::move(cache_it->second)).first->second;
        } else {
            CachedStaticMeta meta;
            meta.start_time_ticks = start_time_ticks;
            meta.uid = 1000;
            struct stat st{};
            if (fstatat(dirfd(dir), pid_buf, &st, 0) == 0) {
                meta.uid = st.st_uid;
            }
            meta.user = resolve_username(meta.uid);

            std::string proc_name = comm_raw;
            std::string cmdline;
            std::string cmd_base;
            std::string real_exe_base;

            if (!is_kthread) {
                // Read untruncated /proc/[pid]/exe first
                std::snprintf(path_buf, sizeof(path_buf), "%d/exe", static_cast<int>(pid));
                char exe_buf[PATH_MAX];
                ssize_t n_exe = readlinkat(dirfd(dir), path_buf, exe_buf, sizeof(exe_buf) - 1);
                if (n_exe > 0) {
                    exe_buf[n_exe] = '\0';
                    std::string exe_str(exe_buf, static_cast<size_t>(n_exe));
                    auto slash = exe_str.find_last_of('/');
                    real_exe_base = (slash != std::string::npos) ? exe_str.substr(slash + 1) : exe_str;
                }

                // Read /proc/[pid]/cmdline
                std::snprintf(path_buf, sizeof(path_buf), "%d/cmdline", static_cast<int>(pid));
                int fd_cmd = openat(dirfd(dir), path_buf, O_RDONLY | O_CLOEXEC);
                if (fd_cmd >= 0) {
                    char cmd_buf[512];
                    ssize_t n_cmd = read(fd_cmd, cmd_buf, sizeof(cmd_buf) - 1);
                    close(fd_cmd);
                    if (n_cmd > 0) {
                        std::string argv0(cmd_buf, strnlen(cmd_buf, static_cast<size_t>(n_cmd)));
                        auto slash = argv0.find_last_of('/');
                        cmd_base = (slash != std::string::npos) ? argv0.substr(slash + 1) : argv0;
                        auto sp = cmd_base.find(' ');
                        if (sp != std::string::npos) cmd_base = cmd_base.substr(0, sp);

                        for (ssize_t i = 0; i < n_cmd; ++i) {
                            cmdline.push_back(cmd_buf[i] == '\0' ? ' ' : cmd_buf[i]);
                        }
                        while (!cmdline.empty() && cmdline.back() == ' ') cmdline.pop_back();
                    }
                }

                const std::string& best_base = !real_exe_base.empty() ? real_exe_base : cmd_base;
                if (proc_name.size() >= 15 && !best_base.empty() &&
                    to_lower_ascii(best_base).rfind(to_lower_ascii(proc_name), 0) == 0) {
                    proc_name = best_base;
                } else if (!cmd_base.empty() && proc_name.size() >= 15 &&
                           to_lower_ascii(cmd_base).rfind(to_lower_ascii(proc_name), 0) == 0) {
                    proc_name = cmd_base;
                }
            }

            meta.name = proc_name;
            meta.exe_base = !real_exe_base.empty() ? real_exe_base : cmd_base;
            meta.cmdline = cmdline.empty() ? proc_name : cmdline;

            if (pid == 1 || is_kthread || (!proc_name.empty() && proc_name.front() == '[') ||
                proc_name.rfind("tinexus-", 0) == 0 || proc_name.rfind("systemd", 0) == 0 ||
                meta.uid == 0) {
                meta.is_system_daemon = true;
            }

            const auto policy = tinexus::platform::PlatformServices::classify_kill_policy(
                pid, real_exe_base, cmd_base, comm_raw, m_self_pid);
            meta.is_protected = (policy == tinexus::platform::KillPolicy::Blocked);
            meta.requires_strong_warning = (policy == tinexus::platform::KillPolicy::StrongWarning);
            meta.kill_policy = (policy == tinexus::platform::KillPolicy::Blocked)
                ? "blocked"
                : (policy == tinexus::platform::KillPolicy::StrongWarning ? "warn" : "allow");

            auto iconRes = resolve_icon_for_process(
                to_lower_ascii(meta.name), to_lower_ascii(meta.exe_base));
            meta.icon_name = std::move(iconRes.first);
            meta.has_app_icon = iconRes.second;
            metaPtr = &next_static_cache.emplace(pid, std::move(meta)).first->second;
        }
        CachedStaticMeta& meta = *metaPtr;

        // 3. Real per-process /proc/[pid]/io throughput parsing (skip permanently if EACCES)
        bool has_io = false;
        uint64_t curr_r_bytes = 0;
        uint64_t curr_w_bytes = 0;
        if (!is_kthread && !meta.io_denied) {
            std::snprintf(path_buf, sizeof(path_buf), "%d/io", static_cast<int>(pid));
            int fd_io = openat(dirfd(dir), path_buf, O_RDONLY | O_CLOEXEC);
            if (fd_io >= 0) {
                char io_buf[512];
                ssize_t n_io = read(fd_io, io_buf, sizeof(io_buf) - 1);
                close(fd_io);
                if (n_io > 0) {
                    io_buf[n_io] = '\0';
                    const char* rb = std::strstr(io_buf, "read_bytes:");
                    const char* wb = std::strstr(io_buf, "write_bytes:");
                    if (rb && std::sscanf(rb + 11, "%lu", &curr_r_bytes) == 1 &&
                        wb && std::sscanf(wb + 12, "%lu", &curr_w_bytes) == 1) {
                        has_io = true;
                    }
                }
            } else if (errno == EACCES || errno == EPERM) {
                meta.io_denied = true;
            }
        }

        // 4. top-compatible %CPU (100% = 1 full core) & Disk Throughput Delta Calculation
        const uint64_t curr_utime_stime = utime + stime;
        float cpu_pct = 0.0f;
        uint64_t read_rate = 0;
        uint64_t write_rate = 0;

        auto prev_it = m_prev_proc_stats.find(pid);
        if (prev_it != m_prev_proc_stats.end() &&
            prev_it->second.start_time_ticks == start_time_ticks &&
            d_total_jiffies > 0) {
            uint64_t d_proc_ticks = (curr_utime_stime >= prev_it->second.utime_stime)
                                        ? (curr_utime_stime - prev_it->second.utime_stime)
                                        : 0;
            const float raw_pct = (static_cast<float>(d_proc_ticks) / static_cast<float>(d_total_jiffies))
                                  * 100.0f * static_cast<float>(cores);
            cpu_pct = std::clamp(raw_pct, 0.0f, static_cast<float>(cores) * 100.0f);

            if (has_io && elapsed_sec > 0.05) {
                uint64_t d_read = (curr_r_bytes >= prev_it->second.read_bytes)
                                      ? (curr_r_bytes - prev_it->second.read_bytes)
                                      : 0;
                uint64_t d_write = (curr_w_bytes >= prev_it->second.write_bytes)
                                       ? (curr_w_bytes - prev_it->second.write_bytes)
                                       : 0;
                read_rate = static_cast<uint64_t>(static_cast<double>(d_read) / elapsed_sec);
                write_rate = static_cast<uint64_t>(static_cast<double>(d_write) / elapsed_sec);
            }
        }

        next_proc_stats[pid] = {start_time_ticks, curr_utime_stime, curr_r_bytes, curr_w_bytes};

        // 5. Assemble ProcessInfo
        ProcessInfo info;
        info.pid = pid;
        info.ppid = ppid;
        info.uid = meta.uid;
        info.threads = static_cast<uint32_t>(std::max<long>(1, num_threads));
        info.start_time_ticks = start_time_ticks;
        info.name = meta.name;
        info.exe_base = meta.exe_base;
        info.cmdline = meta.cmdline;
        info.icon_name = meta.icon_name;
        info.has_app_icon = meta.has_app_icon;
        info.user = meta.user;
        info.rss_bytes = rss_bytes;
        info.cpu_percent = cpu_pct;
        info.read_bytes_sec = read_rate;
        info.write_bytes_sec = write_rate;
        info.has_io_permission = has_io;
        info.state = state_ch;
        info.is_system_daemon = meta.is_system_daemon;
        info.is_protected = meta.is_protected;
        info.requires_strong_warning = meta.requires_strong_warning;
        info.kill_policy = meta.kill_policy;

        switch (state_ch) {
            case 'R': info.state_str = "Running"; break;
            case 'S': info.state_str = "Sleeping"; break;
            case 'D': info.state_str = "Disk Sleep"; break;
            case 'Z': info.state_str = "Zombie"; break;
            case 'T': info.state_str = "Stopped"; break;
            case 'I': info.state_str = "Idle"; break;
            default:  info.state_str = "Sleeping"; break;
        }

        uint64_t total_io = read_rate + write_rate;
        if (cpu_pct >= 50.0f || total_io >= 5 * 1024 * 1024) {
            info.energy_impact = "High";
        } else if (cpu_pct >= 10.0f || total_io >= 500 * 1024) {
            info.energy_impact = "Moderate";
        } else {
            info.energy_impact = "Low";
        }

        list.push_back(std::move(info));
    }
    closedir(dir);

    m_prev_proc_stats = std::move(next_proc_stats);
    m_static_cache = std::move(next_static_cache);
    m_prev_total_jiffies = curr_total_jiffies;
    m_prev_scan_time = now;
    m_has_prev_scan = true;

    return list;
}

} // namespace tinexus::monitor
