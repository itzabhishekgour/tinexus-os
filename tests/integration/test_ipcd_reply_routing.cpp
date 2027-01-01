// SPDX-License-Identifier: GPL-2.0-or-later
#include <ipcd/protocol/header.hpp>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

static bool write_all(int fd, const void* buf, size_t len) {
    const auto* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::write(fd, p + sent, len - sent);
        if (n > 0) sent += static_cast<size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

static bool read_all_timeout(int fd, void* buf, size_t len, int timeout_ms) {
    auto* p = static_cast<uint8_t*>(buf);
    size_t got = 0;
    while (got < len) {
        struct pollfd pfd{fd, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, timeout_ms);
        if (pr <= 0) return false;
        const ssize_t n = ::read(fd, p + got, len - got);
        if (n > 0) got += static_cast<size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

static int connect_sock(const std::string& path) {
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char** argv) {
    using namespace tinexus::ipcd::protocol;
    const char* ipcd_bin = (argc >= 2) ? argv[1] : "./tinexus-ipcd";

    const std::string rt_dir = "/tmp/tinexus-ipcd-reply-test-" + std::to_string(::getpid());
    std::error_code ec;
    std::filesystem::remove_all(rt_dir, ec);
    std::filesystem::create_directories(rt_dir + "/tinexus", ec);
    ::chmod(rt_dir.c_str(), 0700);
    ::chmod((rt_dir + "/tinexus").c_str(), 0700);
    const std::string sock_path = rt_dir + "/tinexus/ipc.sock";

    pid_t pid = ::fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        ::setenv("XDG_RUNTIME_DIR", rt_dir.c_str(), 1);
        ::setenv("TINEXUS_LOG_LEVEL", "error", 1);
        ::execl(ipcd_bin, ipcd_bin, static_cast<char*>(nullptr));
        ::_exit(127);
    }

    int provider = -1;
    for (int i = 0; i < 60; ++i) {
        provider = connect_sock(sock_path);
        if (provider >= 0) break;
        ::usleep(50000);
    }
    int requester = connect_sock(sock_path);
    int rc = 1;
    if (provider >= 0 && requester >= 0) {
        // Register mock 'wallpaper' service
        const std::string svc_name = "wallpaper";
        Header reg{};
        reg.magic = TINEXUS_IPC_MAGIC;
        reg.version = TINEXUS_IPC_VERSION_1;
        reg.msg_type = static_cast<uint16_t>(MessageType::SYS_REGISTER_SERVICE);
        reg.sequence_id = 1;
        reg.payload_len = static_cast<uint32_t>(svc_name.size() + 1);
        std::vector<uint8_t> reg_buf(sizeof(reg) + reg.payload_len);
        std::memcpy(reg_buf.data(), &reg, sizeof(reg));
        std::memcpy(reg_buf.data() + sizeof(reg), svc_name.c_str(), svc_name.size() + 1);
        if (write_all(provider, reg_buf.data(), reg_buf.size())) {
            // Drain SYS_SERVICE_EVENT registration ack (header + 1 byte payload)
            Header ack_hdr{};
            uint8_t ack_byte = 0;
            CHECK(read_all_timeout(provider, &ack_hdr, sizeof(ack_hdr), 1000));
            CHECK(ack_hdr.msg_type == static_cast<uint16_t>(MessageType::SYS_SERVICE_EVENT));
            CHECK(ack_hdr.payload_len == 1);
            CHECK(read_all_timeout(provider, &ack_byte, 1, 1000));
            CHECK(ack_byte == 1);

            // Requester sends WALLPAPER_STATUS_QUERY
            Header q{};
            q.magic = TINEXUS_IPC_MAGIC;
            q.version = TINEXUS_IPC_VERSION_1;
            q.msg_type = static_cast<uint16_t>(MessageType::WALLPAPER_STATUS_QUERY);
            q.sequence_id = 42;
            q.payload_len = 0;
            if (write_all(requester, &q, sizeof(q))) {
                Header fwd{};
                if (read_all_timeout(provider, &fwd, sizeof(fwd), 1000)) {
                    if (fwd.msg_type == static_cast<uint16_t>(MessageType::WALLPAPER_STATUS_QUERY) &&
                        fwd.sequence_id == 42 &&
                        fwd.flags != 0) {
                        // Provider replies with the forwarded flags so ipcd routes back to requester
                        Header rep{};
                        rep.magic = TINEXUS_IPC_MAGIC;
                        rep.version = TINEXUS_IPC_VERSION_1;
                        rep.msg_type = static_cast<uint16_t>(MessageType::WALLPAPER_STATUS_REPLY);
                        rep.flags = fwd.flags;
                        rep.sequence_id = fwd.sequence_id;
                        rep.payload_len = 0;
                        if (write_all(provider, &rep, sizeof(rep))) {
                            Header got{};
                            if (read_all_timeout(requester, &got, sizeof(got), 1000) &&
                                got.msg_type == static_cast<uint16_t>(MessageType::WALLPAPER_STATUS_REPLY) &&
                                got.sequence_id == 42) {
                                rc = 0;
                            } else {
                                std::fprintf(stderr, "FAIL: requester did not receive routed WALLPAPER_STATUS_REPLY\n");
                            }
                        }
                    } else {
                        std::fprintf(stderr, "FAIL: provider received msg_type=%u seq=%u flags=%u (expected flags != 0)\n",
                                     fwd.msg_type, fwd.sequence_id, fwd.flags);
                    }
                } else {
                    std::fprintf(stderr, "FAIL: provider timed out waiting for WALLPAPER_STATUS_QUERY\n");
                }
            }
        }
    } else {
        std::fprintf(stderr, "FAIL: could not connect to tinexus-ipcd at %s\n", sock_path.c_str());
    }

    if (provider >= 0) ::close(provider);
    if (requester >= 0) ::close(requester);
    ::kill(pid, SIGTERM);
    ::waitpid(pid, nullptr, 0);
    std::filesystem::remove_all(rt_dir, ec);
    if (rc == 0) {
        std::printf("PASS: integration_test_ipcd_reply_routing\n");
    }
    return rc;
}
