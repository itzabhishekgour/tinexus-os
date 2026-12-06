// SPDX-License-Identifier: Apache-2.0
#include "tinexus/client.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace tinexus {

class Client::Impl {
public:
    Impl() : search_service(&connected), action_service(&connected) {}
    ~Impl() {
        if (sock_fd >= 0) {
            ::close(sock_fd);
            sock_fd = -1;
        }
    }

    int sock_fd{-1};
    bool connected{false};
    SearchService search_service;
    ActionService action_service;
};

Client::Client() : m_impl(std::make_unique<Impl>()) {}
Client::~Client() = default;

Result<bool> Client::connect(const std::string& endpoint) {
    disconnect();

    const std::string target = endpoint.empty() ? common::RuntimePaths::get_ipc_socket_path() : endpoint;
    sockaddr_un addr{};
    if (target.empty() || target.size() >= sizeof(addr.sun_path)) {
        return Error{EINVAL, "Invalid IPC socket endpoint length: '" + target + "'"};
    }

    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        const int err = errno;
        return Error{err, std::string("Failed to create AF_UNIX socket: ") + std::strerror(err)};
    }

    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, target.c_str(), target.size() + 1);
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        const int err = errno;
        ::close(fd);
        log::warn("SDK Client: Failed to connect to IPC socket '{}': {}", target, std::strerror(err));
        return Error{err, "Failed to connect to IPC socket '" + target + "': " + std::strerror(err)};
    }

    m_impl->sock_fd = fd;
    m_impl->connected = true;
    log::info("SDK Client: Connected to platform IPC socket '{}'", target);
    return Result<bool>(true);
}

void Client::disconnect() {
    if (m_impl->sock_fd >= 0) {
        ::close(m_impl->sock_fd);
        m_impl->sock_fd = -1;
    }
    if (m_impl->connected) {
        log::info("SDK Client: Disconnected from platform.");
    }
    m_impl->connected = false;
}

bool Client::is_connected() const noexcept {
    return m_impl->connected;
}

SearchService& Client::search() noexcept {
    return m_impl->search_service;
}

ActionService& Client::actions() noexcept {
    return m_impl->action_service;
}

Result<std::vector<SearchResultItem>> SearchService::query(const std::string& term) {
    if (!m_connected || !*m_connected) {
        return Error{ENOTCONN, "SDK client is not connected to a Tinexus IPC session"};
    }
    if (term.empty()) {
        return Error{EINVAL, "Search query term must not be empty"};
    }
    log::warn("SDK SearchService: RPC transport for query '{}' is pending D-Bus client binding", term);
    return Error{ENOTSUP, "SearchService RPC dispatch requires live io.tinexus.shell.Search D-Bus bindings"};
}

std::future<Result<std::vector<SearchResultItem>>> SearchService::query_async(const std::string& term) {
    return std::async(std::launch::async, [this, term]() {
        return query(term);
    });
}

Result<bool> ActionService::execute(const ActionRequest& req) {
    if (!m_connected || !*m_connected) {
        return Error{ENOTCONN, "SDK client is not connected to a Tinexus IPC session"};
    }
    if (req.target.empty()) {
        return Error{EINVAL, "ActionRequest target must not be empty"};
    }
    log::warn("SDK ActionService: RPC transport for '{}' is pending D-Bus client binding", req.target);
    return Error{ENOTSUP, "ActionService RPC dispatch requires live io.tinexus.shell.Supervisor D-Bus bindings"};
}

std::future<Result<bool>> ActionService::execute_async(const ActionRequest& req) {
    return std::async(std::launch::async, [this, req]() {
        return execute(req);
    });
}

} // namespace tinexus
