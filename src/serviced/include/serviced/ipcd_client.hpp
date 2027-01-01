// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SERVICED_IPCD_CLIENT_HPP
#define TINEXUS_SERVICED_IPCD_CLIENT_HPP

#include "serviced/install_handler.hpp"
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/install.hpp"
#include "ipcd/protocol/uninstall.hpp"
#include "ipcd/transport/fd_passing.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <poll.h>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <algorithm>
#include <cerrno>
#include <atomic>
#include <string>
#include <vector>
#include <cstring>

namespace tinexus::serviced {

class IpcdClient {
public:
    static IpcdClient& instance() noexcept {
        static IpcdClient client;
        return client;
    }

    bool start() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_running || m_thread.joinable()) {
            return true;
        }
        m_socket_path = tinexus::common::RuntimePaths::get_ipc_socket_path();

        m_running = true;
        m_thread = std::thread(&IpcdClient::run_loop, this);
        return true;
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_running = false;
            if (m_fd != -1) {
                ::shutdown(m_fd, SHUT_RDWR);
            }
        }
        m_cv.notify_all();
        if (m_thread.joinable()) m_thread.join();
        close_connection();
    }

private:
    IpcdClient() = default;
    ~IpcdClient() { stop(); }
    IpcdClient(const IpcdClient&) = delete;
    IpcdClient& operator=(const IpcdClient&) = delete;

    void close_connection() noexcept {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_fd != -1) {
            ::close(m_fd);
            m_fd = -1;
        }
    }

    int try_connect_once(const std::string& path) {
        int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd == -1) return -1;

        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);

        if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            ::close(fd);
            return -1;
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running) {
            ::close(fd);
            return -1;
        }
        m_fd = fd;
        return fd;
    }

    bool wait_backoff(int delay_ms) {
        std::unique_lock<std::mutex> lock(m_mutex);
        return !m_cv.wait_for(lock, std::chrono::milliseconds(delay_ms), [this]() {
            return !m_running.load();
        });
    }

    static bool send_all(int fd, const void* data, size_t len) noexcept {
        const auto* ptr = static_cast<const uint8_t*>(data);
        size_t sent = 0;
        while (sent < len) {
            const ssize_t n = ::send(fd, ptr + sent, len - sent, MSG_NOSIGNAL);
            if (n > 0) {
                sent += static_cast<size_t>(n);
            } else if (n < 0 && errno == EINTR) {
                continue;
            } else {
                return false;
            }
        }
        return true;
    }

    bool register_service(const std::string& name) {
        using namespace tinexus::ipcd::protocol;
        Header hdr{};
        hdr.magic = TINEXUS_IPC_MAGIC;
        hdr.version = TINEXUS_IPC_VERSION_1;
        hdr.msg_type = static_cast<uint16_t>(MessageType::SYS_REGISTER_SERVICE);
        hdr.payload_len = static_cast<uint32_t>(name.size() + 1); // include null

        std::vector<uint8_t> buf(sizeof(hdr) + hdr.payload_len);
        std::memcpy(buf.data(), &hdr, sizeof(hdr));
        std::memcpy(buf.data() + sizeof(hdr), name.c_str(), name.size() + 1);

        return send_all(m_fd, buf.data(), buf.size());
    }

    void send_reply(uint32_t seq_id, tinexus::ipcd::protocol::MessageType type, uint16_t flags = 0) {
        using namespace tinexus::ipcd::protocol;
        Header hdr{};
        hdr.magic = TINEXUS_IPC_MAGIC;
        hdr.version = TINEXUS_IPC_VERSION_1;
        hdr.msg_type = static_cast<uint16_t>(type);
        hdr.flags = flags;
        hdr.sequence_id = seq_id;
        hdr.payload_len = 0;

        if (!send_all(m_fd, &hdr, sizeof(hdr))) {
            log::warn("[serviced-ipc] Failed to write full reply header");
        }
    }

    void run_loop() {
        constexpr int kMinBackoffMs = 500;
        constexpr int kMaxBackoffMs = 5000;
        int backoff_ms = kMinBackoffMs;
        bool warned_unavailable = false;

        while (m_running) {
            const int fd = try_connect_once(m_socket_path);
            if (fd == -1) {
                if (!m_running) break;
                if (!warned_unavailable) {
                    log::warn("[serviced-ipc] ipcd not available at {} - retrying in background", m_socket_path);
                    warned_unavailable = true;
                }
                if (!wait_backoff(backoff_ms)) break;
                backoff_ms = std::min(backoff_ms * 2, kMaxBackoffMs);
                continue;
            }

            if (!register_service("supervisor")) {
                close_connection();
                if (!m_running) break;
                if (!warned_unavailable) {
                    log::warn("[serviced-ipc] Failed to register with ipcd - retrying");
                    warned_unavailable = true;
                }
                if (!wait_backoff(backoff_ms)) break;
                backoff_ms = std::min(backoff_ms * 2, kMaxBackoffMs);
                continue;
            }

            backoff_ms = kMinBackoffMs;
            warned_unavailable = false;
            log::info("[serviced-ipc] Registered as 'supervisor' with tinexus-ipcd");

            std::vector<uint8_t> read_buf;
            while (m_running) {
                struct pollfd pfd{};
                pfd.fd = fd;
                pfd.events = POLLIN;

                int poll_ret = ::poll(&pfd, 1, 500);
                if (poll_ret < 0) {
                    if (errno == EINTR) continue;
                    if (m_running) {
                        log::warn("[serviced-ipc] poll error on ipcd socket: {} — reconnecting", strerror(errno));
                    }
                    break;
                }
                if (poll_ret == 0) {
                    continue;
                }

                if (!(pfd.revents & POLLIN)) {
                    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
                        if (m_running) {
                            log::warn("[serviced-ipc] Connection to ipcd hung up or error (revents=0x{:x}) — reconnecting", pfd.revents);
                        }
                        break;
                    }
                    continue;
                }

                std::vector<int> pending_fds;
                ssize_t n = tinexus::ipcd::transport::recvmsg_with_fds(fd, read_buf, pending_fds);

                if (n <= 0) {
                    if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
                    for (int pfd_tmp : pending_fds) {
                        ::close(pfd_tmp);
                    }
                    if (m_running) {
                        log::warn("[serviced-ipc] Connection to ipcd lost - reconnecting");
                    }
                    break;
                }

                bool bad_frame = false;
                while (read_buf.size() >= sizeof(tinexus::ipcd::protocol::Header)) {
                    tinexus::ipcd::protocol::Header hdr{};
                    std::memcpy(&hdr, read_buf.data(), sizeof(hdr));

                    if (hdr.magic != tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC ||
                        hdr.payload_len > 4u * 1024u * 1024u) {
                        log::error("[serviced-ipc] Invalid IPC frame (magic=0x{:08x}, len={}) - reconnecting",
                                   hdr.magic, hdr.payload_len);
                        bad_frame = true;
                        break;
                    }

                    if (read_buf.size() < sizeof(hdr) + hdr.payload_len) {
                        break; // Wait for full payload
                    }

                    if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::MessageType::SYS_INSTALL_REQUEST)) {
                        if (hdr.payload_len >= sizeof(tinexus::ipcd::protocol::InstallRequestPayload)) {
                            auto* req = reinterpret_cast<const tinexus::ipcd::protocol::InstallRequestPayload*>(read_buf.data() + sizeof(hdr));
                            std::vector<uint8_t> signature(req->signature.begin(), req->signature.end());

                            std::string app_name(reinterpret_cast<const char*>(read_buf.data() + sizeof(hdr) + sizeof(tinexus::ipcd::protocol::InstallRequestPayload)), req->app_name_len);

                            int payload_fd = -1;
                            if (!pending_fds.empty()) {
                                payload_fd = pending_fds.front();
                                pending_fds.erase(pending_fds.begin());
                            }

                            if (payload_fd != -1) {
                                bool success = InstallHandler::instance().handle_install_request(app_name, payload_fd, signature);
                                if (success) {
                                    send_reply(hdr.sequence_id, tinexus::ipcd::protocol::MessageType::SYS_INSTALL_OK, hdr.flags);
                                } else {
                                    send_reply(hdr.sequence_id, tinexus::ipcd::protocol::MessageType::SYS_INSTALL_FAILED, hdr.flags);
                                }
                                // InstallHandler takes ownership and closes payload_fd
                            } else {
                                log::error("[serviced-ipc] No FD received with INSTALL_REQUEST");
                                send_reply(hdr.sequence_id, tinexus::ipcd::protocol::MessageType::SYS_INSTALL_FAILED, hdr.flags);
                            }
                        }
                    } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::MessageType::SYS_UNINSTALL_REQUEST)) {
                        if (hdr.payload_len >= sizeof(tinexus::ipcd::protocol::UninstallRequestPayload)) {
                            auto* req = reinterpret_cast<const tinexus::ipcd::protocol::UninstallRequestPayload*>(read_buf.data() + sizeof(hdr));
                            // Ensure null termination safely
                            char safe_name[65] = {0};
                            std::strncpy(safe_name, req->app_name, 64);
                            std::string app_name(safe_name);

                            bool success = InstallHandler::instance().handle_uninstall_request(app_name);
                            if (success) {
                                send_reply(hdr.sequence_id, tinexus::ipcd::protocol::MessageType::SYS_UNINSTALL_OK, hdr.flags);
                            } else {
                                send_reply(hdr.sequence_id, tinexus::ipcd::protocol::MessageType::SYS_UNINSTALL_FAILED, hdr.flags);
                            }
                        }
                    }

                    // Close any remaining FDs that weren't used
                    for (int unused_fd : pending_fds) {
                        ::close(unused_fd);
                    }
                    pending_fds.clear();

                    read_buf.erase(read_buf.begin(), read_buf.begin() + sizeof(hdr) + hdr.payload_len);
                }
                if (bad_frame) {
                    for (int unused_fd : pending_fds) {
                        ::close(unused_fd);
                    }
                    pending_fds.clear();
                    break;
                }
            }

            close_connection();
            if (!m_running) break;
            warned_unavailable = true;
            if (!wait_backoff(backoff_ms)) break;
            backoff_ms = std::min(backoff_ms * 2, kMaxBackoffMs);
        }
    }

    int m_fd{-1};
    std::string m_socket_path;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::atomic<bool> m_running{false};
    std::thread m_thread;
};

} // namespace tinexus::serviced

#endif // TINEXUS_SERVICED_IPCD_CLIENT_HPP
