// SPDX-License-Identifier: GPL-2.0-or-later
#include <ipcd/protocol/display_protocol.hpp>
#include <ipcd/protocol/header.hpp>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <poll.h>
#include <set>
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

    const std::string rt_dir = "/tmp/tinexus-ipcd-route-test-" + std::to_string(::getpid());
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

    int consumer = -1;
    for (int i = 0; i < 60; ++i) {
        consumer = connect_sock(sock_path);
        if (consumer >= 0) break;
        ::usleep(50000);
    }
    int producer = connect_sock(sock_path);
    if (consumer < 0 || producer < 0) {
        ::kill(pid, SIGTERM);
        ::waitpid(pid, nullptr, 0);
        std::filesystem::remove_all(rt_dir, ec);
        std::fprintf(stderr, "FAIL: Could not connect to tinexus-ipcd at %s\n", sock_path.c_str());
        return 1;
    }

    const uint16_t first = static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_FIRST);
    const uint16_t last  = static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_LAST);
    CHECK(first <= last);

    // Subscribe consumer to EVERY display message type in [DISPLAY_MSG_FIRST .. DISPLAY_MSG_LAST].
    for (uint16_t t = first; t <= last; ++t) {
        struct {
            Header hdr;
            uint16_t topic;
        } __attribute__((packed)) sub{};
        sub.hdr.magic = TINEXUS_IPC_MAGIC;
        sub.hdr.version = TINEXUS_IPC_VERSION_1;
        sub.hdr.msg_type = static_cast<uint16_t>(MessageType::SYS_SUBSCRIBE_TOPIC);
        sub.hdr.payload_len = sizeof(sub.topic);
        sub.topic = t;
        CHECK(write_all(consumer, &sub, sizeof(sub)));
    }
    // Give ipcd event loop time to process all subscriptions.
    ::usleep(80000);

    // Send a uniquely tagged payload for EVERY display message type from producer.
    // SHELL_CLIENT_DISCONNECTED is broker-only; shell/blur/shortcut-inhibit types
    // require verified first-party peer executables (KI-070).
    const uint16_t shell_disc = static_cast<uint16_t>(DisplayMessageType::SHELL_CLIENT_DISCONNECTED);
    auto is_identity_gated = [](uint16_t t) {
        return t == static_cast<uint16_t>(DisplayMessageType::PREVIEW_SLOTS_SHM_INFO) ||
               t == static_cast<uint16_t>(DisplayMessageType::PREVIEW_CLIENT_ACK) ||
               t == static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_STATE) ||
               t == static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_REGION) ||
               t == static_cast<uint16_t>(DisplayMessageType::SHORTCUTS_INHIBIT);
    };
    std::set<uint16_t> expected;
    for (uint16_t t = first; t <= last; ++t) {
        if (t != shell_disc && !is_identity_gated(t)) {
            expected.insert(t);
        }
        struct {
            Header hdr;
            uint32_t tag;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = TINEXUS_IPC_MAGIC;
        msg.hdr.version = TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = t;
        msg.hdr.payload_len = sizeof(msg.tag);
        msg.tag = 0xCAFE0000u | t;
        CHECK(write_all(producer, &msg, sizeof(msg)));
    }

    std::set<uint16_t> received;
    bool spoof_received = false;
    while (received.size() < expected.size()) {
        Header hdr{};
        if (!read_all_timeout(consumer, &hdr, sizeof(hdr), 2000)) {
            std::fprintf(stderr, "FAIL: timed out waiting for routed display msgs (%zu/%zu received)\n",
                         received.size(), expected.size());
            break;
        }
        std::vector<uint8_t> body(hdr.payload_len);
        if (hdr.payload_len > 0) {
            CHECK(read_all_timeout(consumer, body.data(), body.size(), 2000));
        }
        if (hdr.msg_type == shell_disc) {
            spoof_received = true;
            std::fprintf(stderr, "FAIL: client-originated SHELL_CLIENT_DISCONNECTED was forwarded\n");
            break;
        }
        if (hdr.msg_type >= first && hdr.msg_type <= last) {
            CHECK(body.size() == sizeof(uint32_t));
            uint32_t tag = 0;
            std::memcpy(&tag, body.data(), sizeof(tag));
            CHECK(tag == (0xCAFE0000u | hdr.msg_type));
            received.insert(hdr.msg_type);
        }
    }

    // Wait briefly to confirm the spoofed SHELL_CLIENT_DISCONNECTED was not queued/delayed.
    if (!spoof_received) {
        Header extra{};
        if (read_all_timeout(consumer, &extra, sizeof(extra), 250)) {
            if (extra.msg_type == shell_disc) {
                spoof_received = true;
                std::fprintf(stderr, "FAIL: delayed client-originated SHELL_CLIENT_DISCONNECTED was forwarded\n");
            }
        }
    }

    ::close(producer);
    ::close(consumer);
    ::kill(pid, SIGTERM);
    ::waitpid(pid, nullptr, 0);
    std::filesystem::remove_all(rt_dir, ec);

    if (spoof_received || received != expected) {
        for (uint16_t t : expected) {
            if (!received.count(t)) {
                std::fprintf(stderr, "MISSING routed DisplayMessageType: 0x%04x\n", t);
            }
        }
        return 1;
    }

    std::printf("PASS: test_ipcd_display_routing (%zu/%zu routed types; client SHELL_CLIENT_DISCONNECTED dropped)\n",
                received.size(), expected.size());
    return 0;
}
