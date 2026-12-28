// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace tinexus::app_installer {

struct SubprocessResult {
    bool started{false};
    bool cancelled{false};
    int exit_code{-1};
    std::string stdout_data;
    std::string stderr_data;
};

// Runs an executable directly via fork/execv (never /bin/sh, never system/popen).
inline SubprocessResult run_argv(const std::vector<std::string>& argv,
                                 std::atomic<bool>* cancel = nullptr,
                                 size_t max_output_bytes = 16u * 1024u * 1024u) {
    SubprocessResult res;
    if (argv.empty() || argv[0].empty()) {
        return res;
    }

    int out_pipe[2]{-1, -1};
    int err_pipe[2]{-1, -1};
    if (::pipe2(out_pipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        return res;
    }
    if (::pipe2(err_pipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return res;
    }

    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& s : argv) {
        cargv.push_back(const_cast<char*>(s.c_str()));
    }
    cargv.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        ::close(err_pipe[0]);
        ::close(err_pipe[1]);
        return res;
    }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (devnull != STDIN_FILENO) ::close(devnull);
        }
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(err_pipe[1], STDERR_FILENO);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        ::close(err_pipe[0]);
        ::close(err_pipe[1]);
        ::setenv("LC_ALL", "C", 1);
        ::execv(cargv[0], cargv.data());
        _exit(127);
    }

    res.started = true;
    ::close(out_pipe[1]);
    ::close(err_pipe[1]);

    bool out_open = true;
    bool err_open = true;
    char buf[8192];

    auto drain_fd = [&](int fd, std::string& target, bool& open_flag) {
        while (true) {
            const ssize_t n = ::read(fd, buf, sizeof(buf));
            if (n > 0) {
                if (target.size() < max_output_bytes) {
                    const size_t keep = std::min(static_cast<size_t>(n), max_output_bytes - target.size());
                    target.append(buf, keep);
                }
            } else if (n == 0) {
                open_flag = false;
                break;
            } else {
                if (errno == EINTR) continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                open_flag = false;
                break;
            }
        }
    };

    while (out_open || err_open) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            res.cancelled = true;
            ::kill(pid, SIGTERM);
            break;
        }
        struct pollfd pfds[2]{};
        nfds_t nfds = 0;
        if (out_open) {
            pfds[nfds].fd = out_pipe[0];
            pfds[nfds].events = POLLIN;
            ++nfds;
        }
        if (err_open) {
            pfds[nfds].fd = err_pipe[0];
            pfds[nfds].events = POLLIN;
            ++nfds;
        }
        if (nfds == 0) break;
        const int pr = ::poll(pfds, nfds, 100);
        if (pr < 0 && errno != EINTR) break;
        if (pr > 0) {
            for (nfds_t i = 0; i < nfds; ++i) {
                if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                    if (out_open && pfds[i].fd == out_pipe[0]) {
                        drain_fd(out_pipe[0], res.stdout_data, out_open);
                    } else if (err_open && pfds[i].fd == err_pipe[0]) {
                        drain_fd(err_pipe[0], res.stderr_data, err_open);
                    }
                }
            }
        }
    }

    ::close(out_pipe[0]);
    ::close(err_pipe[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) {
        res.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        res.exit_code = 128 + WTERMSIG(status);
    }
    return res;
}

} // namespace tinexus::app_installer
