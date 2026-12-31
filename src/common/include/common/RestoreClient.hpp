// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <common/RuntimePaths.hpp>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace tinexus::common {

/**
 * @brief Validates an app_id/desktop_id token before sending over comp-ctl.sock.
 */
inline bool is_valid_ctl_app_id(std::string_view app_id) noexcept {
    if (app_id.empty() || app_id.size() > 256) {
        return false;
    }
    for (char ch : app_id) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (uc < 0x20 || uc == 0x7f) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Synchronously asks tinexus-comp over comp-ctl.sock to restore and focus
 *        an existing window matching @p app_id (exact app_id / StartupWMClass).
 *
 * Returns true ONLY if the compositor replies "OK". On any miss, socket error,
 * invalid ownership, or timeout, returns false so the caller falls back to spawn.
 */
inline bool try_restore_app_via_compositor(std::string_view app_id, int timeout_ms = 150) noexcept {
    if (!is_valid_ctl_app_id(app_id) || timeout_ms <= 0) {
        return false;
    }
    const std::string sock_path = RuntimePaths::get_comp_ctl_socket_path();
    if (sock_path.empty() || sock_path.size() >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }

    struct stat st{};
    if (::lstat(sock_path.c_str(), &st) != 0 || !S_ISSOCK(st.st_mode) || st.st_uid != ::getuid()) {
        return false;
    }

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    auto remaining_ms = [&deadline]() noexcept -> int {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return 0;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        return ms > 0 ? static_cast<int>(ms) : 1;
    };

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, sock_path.c_str(), sock_path.size());

    if (::connect(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (errno != EINPROGRESS) {
            ::close(fd);
            return false;
        }
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLOUT;
        if (::poll(&pfd, 1, remaining_ms()) <= 0) {
            ::close(fd);
            return false;
        }
        int so_err = 0;
        socklen_t so_len = sizeof(so_err);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &so_len) != 0 || so_err != 0) {
            ::close(fd);
            return false;
        }
    }

    std::string req;
    req.reserve(app_id.size() + 9);
    req.append("restore ");
    req.append(app_id);
    req.push_back('\n');

    size_t sent = 0;
    while (sent < req.size()) {
        const int rem = remaining_ms();
        if (rem <= 0) {
            ::close(fd);
            return false;
        }
        const ssize_t n = ::send(fd, req.data() + sent, req.size() - sent, MSG_NOSIGNAL);
        if (n > 0) {
            sent += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd{};
            pfd.fd = fd;
            pfd.events = POLLOUT;
            if (::poll(&pfd, 1, rem) <= 0) {
                ::close(fd);
                return false;
            }
            continue;
        }
        ::close(fd);
        return false;
    }

    char resp[64]{};
    size_t got = 0;
    while (got < sizeof(resp) - 1) {
        const int rem = remaining_ms();
        if (rem <= 0) {
            break;
        }
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, rem);
        if (pr <= 0) {
            break;
        }
        const ssize_t n = ::recv(fd, resp + got, sizeof(resp) - 1 - got, 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
            if (std::memchr(resp, '\n', got) != nullptr) {
                break;
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        break;
    }

    ::close(fd);
    resp[got] = '\0';
    return std::strncmp(resp, "OK\n", 3) == 0 || std::strcmp(resp, "OK") == 0;
}

} // namespace tinexus::common
