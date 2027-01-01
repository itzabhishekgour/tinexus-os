// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SERVICED_RUNTIME_SOCKET_HPP
#define TINEXUS_SERVICED_RUNTIME_SOCKET_HPP

#include "serviced/process_manager.hpp"
#include <functional>
#include <string>

namespace tinexus::serviced {

class RuntimeControlSocket {
public:
    explicit RuntimeControlSocket(ProcessManager& pm);
    ~RuntimeControlSocket();

    bool start();
    void set_signal_fd(int fd, std::function<void()> cb);
    void run_accept_loop();
    void stop();
    void process_command(int client_fd, std::string_view cmd);
    static bool is_caller_authorized(int client_fd, uid_t expected_uid);

private:
    ProcessManager& m_pm;
    std::string m_socket_path;
    int m_server_fd{-1};
    int m_signal_fd{-1};
    std::function<void()> m_signal_cb;
    bool m_running{false};
};

} // namespace tinexus::serviced

#endif // TINEXUS_SERVICED_RUNTIME_SOCKET_HPP
