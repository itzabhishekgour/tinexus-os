// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/RestoreClient.hpp>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

namespace {

int bind_mock_sock(const std::string& path) {
    ::unlink(path.c_str());
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(fd >= 0);
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    CHECK(::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0);
    ::chmod(path.c_str(), 0600);
    CHECK(::listen(fd, 4) == 0);
    return fd;
}

bool run_mock_case(const std::string& sock_path, const char* reply_or_null, int timeout_ms, bool expect_ok) {
    int srv = bind_mock_sock(sock_path);
    std::atomic<bool> saw_lock_confirm{false};
    std::thread th([&]() {
        struct pollfd pfd{srv, POLLIN, 0};
        if (::poll(&pfd, 1, 2000) <= 0) return;
        int cli = ::accept(srv, nullptr, nullptr);
        if (cli < 0) return;
        char buf[128]{};
        const ssize_t n = ::recv(cli, buf, sizeof(buf) - 1, 0);
        if (n > 0) {
            saw_lock_confirm.store(std::string_view(buf, static_cast<size_t>(n)) == "lock_confirm\n");
        }
        if (reply_or_null) {
            (void)::send(cli, reply_or_null, std::strlen(reply_or_null), MSG_NOSIGNAL);
        } else {
            ::usleep(350000);
        }
        ::close(cli);
    });

    const bool got = tinexus::common::request_compositor_lock_and_confirm(timeout_ms);
    th.join();
    ::close(srv);
    ::unlink(sock_path.c_str());
    return got == expect_ok && saw_lock_confirm.load();
}

} // namespace

int main() {
    const std::string rt_dir = "/tmp/tinexus-lock-confirm-test-" + std::to_string(::getpid());
    const std::string tinexus_dir = rt_dir + "/tinexus";
    std::error_code ec;
    std::filesystem::remove_all(rt_dir, ec);
    std::filesystem::create_directories(tinexus_dir, ec);
    ::chmod(rt_dir.c_str(), 0700);
    ::chmod(tinexus_dir.c_str(), 0700);
    ::setenv("XDG_RUNTIME_DIR", rt_dir.c_str(), 1);

    const std::string sock_path = tinexus_dir + "/comp-ctl.sock";

    // Missing socket must fail closed.
    CHECK(!tinexus::common::request_compositor_lock_and_confirm(150));
    // MISS reply must fail closed.
    CHECK(run_mock_case(sock_path, "MISS\n", 500, false));
    // Timeout with no reply must fail closed.
    CHECK(run_mock_case(sock_path, nullptr, 150, false));
    // OK reply confirms locked state.
    CHECK(run_mock_case(sock_path, "OK\n", 500, true));

    std::filesystem::remove_all(rt_dir, ec);
    std::printf("PASS: unit_test_comp_ctl_lock_confirm\n");
    return 0;
}
