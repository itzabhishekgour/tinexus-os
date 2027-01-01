// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <common/AppId.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RuntimePaths.hpp>

#include <cctype>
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
 * @brief Lowercases and strips optional leading path and trailing ".desktop" suffix.
 */
inline std::string normalize_restore_key(std::string_view raw) {
    std::string s = desktop::trim(raw);
    if (auto slash = s.find_last_of('/'); slash != std::string::npos) {
        s = s.substr(slash + 1);
    }
    s = desktop::to_lower(s);
    s = desktop::strip_desktop_suffix(s);
    return s;
}

/**
 * @brief Returns true ONLY for apps whose plain launch should restore an
 *        existing window instead of spawning a new process:
 *        - Tinexus Settings, About, and Monitor (exact IDs, never substrings)
 *        - Third-party apps whose .desktop file declares SingleMainWindow=true
 */
inline bool should_restore_existing_window(std::string_view app_or_desktop_id,
                                           bool desktop_single_main_window = false) noexcept {
    if (desktop_single_main_window) {
        return true;
    }
    const std::string id = normalize_restore_key(app_or_desktop_id);
    if (id.empty()) {
        return false;
    }
    return id == "tinexus-settings" ||
           id == "tinexus-settings-ui" ||
           id == "io.tinexus.shell.settings" ||
           id == "tinexus-about" ||
           id == "tinexus-monitor";
}

/**
 * @brief Sends a single line command over comp-ctl.sock and returns true iff
 *        the compositor replies "OK". Fails closed on missing socket, invalid
 *        ownership, error, or timeout.
 */
inline bool send_comp_ctl_command(std::string_view cmd_line, int timeout_ms = 150) noexcept {
    if (cmd_line.empty() || timeout_ms <= 0) {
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
    req.reserve(cmd_line.size() + 1);
    req.append(cmd_line);
    if (req.back() != '\n') {
        req.push_back('\n');
    }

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

/**
 * @brief Synchronously asks tinexus-comp over comp-ctl.sock to lock the session
 *        and returns true ONLY once the compositor confirms it is locked
 *        (either lock UI active or fail-closed cover raised).
 */
inline bool request_compositor_lock_and_confirm(int timeout_ms = 1500) noexcept {
    return send_comp_ctl_command("lock_confirm", timeout_ms);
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
    std::string req;
    req.reserve(app_id.size() + 8);
    req.append("restore ");
    req.append(app_id);
    return send_comp_ctl_command(req, timeout_ms);
}

/**
 * @brief Single shared restore-or-spawn decision function for Launcher, App Grid,
 *        Applications flyout, Logo Menu, and Files .desktop launching.
 *
 * Returns true ONLY if:
 *   1. @p exec_cmd is a plain app launch (no user args/files/URLs/flags/terminal),
 *   2. The app is Tinexus Settings, About, or Monitor, OR its .desktop entry
 *      declares SingleMainWindow=true, AND
 *   3. tinexus-comp confirms an existing window was restored via comp-ctl.sock.
 *
 * Otherwise returns false so the caller spawns normally.
 */
inline bool try_restore_single_instance_on_launch(std::string_view app_or_desktop_id,
                                                  std::string_view exec_cmd,
                                                  bool in_terminal = false,
                                                  bool desktop_single_main_window = false,
                                                  int timeout_ms = 150) noexcept {
    if (in_terminal || !is_plain_app_launch(exec_cmd, in_terminal)) {
        return false;
    }
    std::string key = normalize_restore_key(app_or_desktop_id);
    if (key.empty()) {
        key = desktop::extract_exec_binary(exec_cmd);
    }
    if (key.empty()) {
        return false;
    }
    if (key == "tinexus-lock") {
        return false;
    }

    bool single_main = desktop_single_main_window;
    if (!single_main) {
        if (auto entry = DesktopEntryResolver::instance().resolve_exact(key)) {
            if (entry->terminal) {
                return false;
            }
            single_main = entry->single_main_window;
        }
    }
    if (!should_restore_existing_window(key, single_main)) {
        return false;
    }
    return try_restore_app_via_compositor(key, timeout_ms);
}

} // namespace tinexus::common
