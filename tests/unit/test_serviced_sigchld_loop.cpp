// SPDX-License-Identifier: GPL-2.0-or-later
#include "serviced/dep_graph.hpp"
#include "serviced/process_manager.hpp"
#include "serviced/runtime_socket.hpp"
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <sys/wait.h>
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
int g_pipe[2]{-1, -1};
volatile sig_atomic_t g_chld{0};

void on_sigchld(int sig) {
    const int saved = errno;
    if (sig == SIGCHLD) {
        g_chld = 1;
    }
    if (g_pipe[1] >= 0) {
        const unsigned char b = 1;
        (void)::write(g_pipe[1], &b, 1);
    }
    errno = saved;
}
} // namespace

int main() {
    const std::string rt_dir = "/tmp/tinexus-serviced-sigchld-test-" + std::to_string(::getpid());
    std::error_code ec;
    std::filesystem::remove_all(rt_dir, ec);
    std::filesystem::create_directories(rt_dir, ec);
    ::chmod(rt_dir.c_str(), 0700);
    ::setenv("XDG_RUNTIME_DIR", rt_dir.c_str(), 1);

    CHECK(::pipe2(g_pipe, O_NONBLOCK | O_CLOEXEC) == 0);

    struct sigaction sa{};
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    CHECK(::sigaction(SIGCHLD, &sa, nullptr) == 0);

    tinexus::serviced::DependencyGraph graph;
    tinexus::serviced::ProcessManager pm(graph);
    tinexus::serviced::RuntimeControlSocket sock(pm);
    CHECK(sock.start());

    const auto main_thread = std::this_thread::get_id();
    pid_t reaped_pid = -1;
    int reaped_status = -1;
    bool callback_on_main_thread = false;

    sock.set_signal_fd(g_pipe[0], [&]() {
        unsigned char buf[32];
        while (::read(g_pipe[0], buf, sizeof(buf)) > 0) {
        }
        callback_on_main_thread = (std::this_thread::get_id() == main_thread);
        if (g_chld) {
            g_chld = 0;
            int st = 0;
            pid_t p = 0;
            while ((p = ::waitpid(-1, &st, WNOHANG)) > 0) {
                reaped_pid = p;
                reaped_status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
            }
        }
        sock.stop();
    });

    const pid_t child = ::fork();
    CHECK(child >= 0);
    if (child == 0) {
        ::_exit(7);
    }

    sock.run_accept_loop();

    CHECK(callback_on_main_thread);
    CHECK(reaped_pid == child);
    CHECK(reaped_status == 7);

    ::close(g_pipe[0]);
    ::close(g_pipe[1]);
    std::filesystem::remove_all(rt_dir, ec);
    std::printf("PASS: unit_test_serviced_sigchld_loop\n");
    return 0;
}
