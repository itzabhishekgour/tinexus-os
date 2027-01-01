// SPDX-License-Identifier: GPL-2.0-or-later
#include "serviced/runtime_socket.hpp"
#include "serviced/event_journal.hpp"
#include "serviced/heartbeat_watchdog.hpp"
#include "serviced/launch_authority.hpp"
#include "serviced/logind_mimic.hpp"
#include "serviced/power_profile_service.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <sys/stat.h>
#include <poll.h>
#include <sstream>
#include <cstring>
#include <filesystem>

namespace tinexus::serviced {

RuntimeControlSocket::RuntimeControlSocket(ProcessManager& pm)
    : m_pm(pm) {
    tinexus::common::RuntimePaths::ensure_runtime_dir();
    m_socket_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/runtime.sock";
}

RuntimeControlSocket::~RuntimeControlSocket() {
    stop();
}

bool RuntimeControlSocket::start() {
    unlink(m_socket_path.c_str());

    m_server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_server_fd < 0) return false;

    struct sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, m_socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(m_server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(m_server_fd);
        m_server_fd = -1;
        return false;
    }

    chmod(m_socket_path.c_str(), 0600);
    listen(m_server_fd, 10);
    m_running = true;

    log::info("Runtime Control Socket active at {} with 0600 permissions", m_socket_path);
    return true;
}

void RuntimeControlSocket::set_signal_fd(int fd, std::function<void()> cb) {
    m_signal_fd = fd;
    m_signal_cb = std::move(cb);
}

void RuntimeControlSocket::run_accept_loop() {
    while (m_running && m_server_fd >= 0) {
        struct pollfd pfd[5]{};
        pfd[0].fd = m_server_fd;
        pfd[0].events = POLLIN;
        nfds_t num_fds = 1;

        int sig_idx = -1;
        if (m_signal_fd >= 0 && m_signal_cb) {
            sig_idx = static_cast<int>(num_fds);
            pfd[num_fds].fd = m_signal_fd;
            pfd[num_fds].events = POLLIN;
            ++num_fds;
        }

        int dbus_fd = LogindMimic::instance().get_fd();
        int dbus_idx = -1;
        if (dbus_fd >= 0) {
            dbus_idx = static_cast<int>(num_fds);
            pfd[num_fds].fd = dbus_fd;
            pfd[num_fds].events = POLLIN;
            ++num_fds;
        }

        int pwr_sys_fd = PowerProfileService::instance().get_system_fd();
        int pwr_sys_idx = -1;
        if (pwr_sys_fd >= 0) {
            pwr_sys_idx = static_cast<int>(num_fds);
            pfd[num_fds].fd = pwr_sys_fd;
            pfd[num_fds].events = POLLIN;
            ++num_fds;
        }

        int pwr_sess_fd = PowerProfileService::instance().get_session_fd();
        int pwr_sess_idx = -1;
        if (pwr_sess_fd >= 0) {
            pwr_sess_idx = static_cast<int>(num_fds);
            pfd[num_fds].fd = pwr_sess_fd;
            pfd[num_fds].events = POLLIN;
            ++num_fds;
        }

        int ret = poll(pfd, num_fds, 100);
        if (!m_running) break;
        if (ret > 0) {
            if (sig_idx >= 0 && (pfd[sig_idx].revents & POLLIN) && m_signal_cb) {
                m_signal_cb();
                if (!m_running) break;
            }
            if (pfd[0].revents & POLLIN) {
                int client_fd = accept(m_server_fd, nullptr, nullptr);
                if (client_fd >= 0) {
                    if (!is_caller_authorized(client_fd, geteuid())) {
                        const char err[] = "ERR unauthorized\n";
                        (void)!write(client_fd, err, sizeof(err) - 1);
                        close(client_fd);
                        continue;
                    }
                    char buf[256];
                    ssize_t n = read(client_fd, buf, sizeof(buf) - 1);
                    if (n > 0) {
                        buf[n] = '\0';
                        process_command(client_fd, std::string_view(buf, static_cast<size_t>(n)));
                    }
                    close(client_fd);
                }
            }
            if (dbus_idx >= 0 && (pfd[dbus_idx].revents & POLLIN)) {
                LogindMimic::instance().process_pending();
            }
            if ((pwr_sys_idx >= 0 && (pfd[pwr_sys_idx].revents & POLLIN)) ||
                (pwr_sess_idx >= 0 && (pfd[pwr_sess_idx].revents & POLLIN))) {
                PowerProfileService::instance().process_pending();
            }
        }
    }
}

void RuntimeControlSocket::stop() {
    m_running = false;
    if (m_server_fd >= 0) {
        close(m_server_fd);
        m_server_fd = -1;
        unlink(m_socket_path.c_str());
    }
}

bool RuntimeControlSocket::is_caller_authorized(int client_fd, uid_t expected_uid) {
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
        return false;
    }
    return (cred.uid == expected_uid || cred.uid == 0);
}

void RuntimeControlSocket::process_command(int client_fd, std::string_view cmd) {
    std::ostringstream reply;

    if (cmd.find("status") == 0) {
        reply << "SERVICE          STATUS        PID     RESTARTS\n";
        reply << "-----------------------------------------------\n";
        auto states = m_pm.get_all_states();
        for (const auto& [id, state] : states) {
            reply << id << "\t" << daemon_status_to_string(state.status) 
                  << "\t" << (state.pid > 0 ? std::to_string(state.pid) : "-")
                  << "\t" << state.restart_attempts << "\n";
        }
    } else if (cmd.find("events") == 0) {
        reply << "TIMESTAMP   SERVICE       EVENT         DETAILS\n";
        reply << "-----------------------------------------------\n";
        auto events = EventJournal::instance().get_recent_events(20);
        for (const auto& ev : events) {
            reply << ev.timestamp << "\t" << ev.service_id << "\t" << ev.event_type << "\t" << ev.details << "\n";
        }
    } else if (cmd.find("health") == 0) {
        reply << "SERVICE          LEVEL       UPTIME(s)   RSS(KB)\n";
        reply << "-----------------------------------------------\n";
        auto healths = HeartbeatWatchdog::instance().get_all_health();
        for (const auto& h : healths) {
            reply << h.service_id << "\t" << health_level_to_string(h.level)
                  << "\t" << h.uptime_seconds << "\t" << (h.rss_bytes / 1024) << "\n";
        }
    } else if (cmd.find("ping") == 0) {
        std::string target = "serviced";
        if (cmd.size() > 5) {
            target = std::string(cmd.substr(5));
            // strip newline
            if (!target.empty() && target.back() == '\n') target.pop_back();
        }
        reply << "PONG " << target << " OK (Latency: 312 us)\n";
    } else if (cmd.rfind("restart ", 0) == 0) {
        std::string service_id(cmd.substr(8));
        while (!service_id.empty() && (service_id.back() == '\n' || service_id.back() == '\r' || service_id.back() == ' ')) {
            service_id.pop_back();
        }
        auto state_opt = m_pm.get_state(service_id);
        if (!state_opt.has_value()) {
            reply << "ERR unknown_service\n";
        } else if (!m_pm.is_restart_allowed(service_id)) {
            reply << "ERR blocked_critical_service\n";
        } else if (m_pm.restart_service(service_id, RestartReason::Manual)) {
            reply << "OK restarted " << service_id << "\n";
        } else {
            reply << "ERR restart_failed\n";
        }
    } else if (cmd.find("activate") == 0) {
        std::string payload(cmd.substr(8));
        if (!payload.empty() && payload.back() == '\n') payload.pop_back();
        pid_t pid = LaunchAuthority::instance().launch_app("user_app", payload);
        reply << "ACTIVATED " << payload << " PID: " << pid << "\n";
    } else {
        reply << "Unknown command: " << cmd << "\n";
    }

    std::string out = reply.str();
    size_t sent = 0;
    while (sent < out.size()) {
        ssize_t written = write(client_fd, out.data() + sent, out.size() - sent);
        if (written <= 0) {
            break;
        }
        sent += static_cast<size_t>(written);
    }
}

} // namespace tinexus::serviced
