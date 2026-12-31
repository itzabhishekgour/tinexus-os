// SPDX-License-Identifier: GPL-2.0-or-later
#include "terminal/pty_process.hpp"
#include "common/logger.hpp"
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <sys/wait.h>
#include <termios.h>
#include <cstring>

namespace tinexus::terminal {

PtyProcess::~PtyProcess() {
    terminate();
}

bool PtyProcess::spawn(const std::string& shell_path, const std::vector<std::string>& args_list, uint16_t cols, uint16_t rows, const std::string& working_dir) {
    log::info("PtyProcess: Opening master PTY...");
    m_master_fd = posix_openpt(O_RDWR | O_NOCTTY);
    if (m_master_fd == -1) {
        log::error("PtyProcess: Failed to open master PTY!");
        return false;
    }

    // Set non-blocking mode
    int flags = fcntl(m_master_fd, F_GETFL, 0);
    fcntl(m_master_fd, F_SETFL, flags | O_NONBLOCK);

    if (grantpt(m_master_fd) != 0 || unlockpt(m_master_fd) != 0) {
        log::error("PtyProcess: Failed to grant/unlock PTY!");
        close(m_master_fd);
        m_master_fd = -1;
        return false;
    }

    char* pts_name = ptsname(m_master_fd);
    if (!pts_name) {
        log::error("PtyProcess: Failed to get pts name!");
        close(m_master_fd);
        m_master_fd = -1;
        return false;
    }

    set_window_size(cols, rows);

    m_child_pid = fork();
    if (m_child_pid < 0) {
        log::error("PtyProcess: Failed to fork child process!");
        close(m_master_fd);
        m_master_fd = -1;
        return false;
    }

    if (m_child_pid == 0) {
        // Child Process
        close(m_master_fd);
        setsid();

        int slave_fd = open(pts_name, O_RDWR);
        if (slave_fd == -1) {
            _exit(1);
        }

        dup2(slave_fd, STDIN_FILENO);
        dup2(slave_fd, STDOUT_FILENO);
        dup2(slave_fd, STDERR_FILENO);
        if (slave_fd > STDERR_FILENO) close(slave_fd);

        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);

        if (!working_dir.empty()) {
            if (::chdir(working_dir.c_str()) != 0) {
                // Continue with inherited cwd if requested directory is unavailable.
            }
        }
        
        std::vector<const char*> exec_args;
        exec_args.push_back(shell_path.c_str());
        for (const auto& arg : args_list) {
            exec_args.push_back(arg.c_str());
        }
        exec_args.push_back(nullptr);
        
        execvp(shell_path.c_str(), const_cast<char* const*>(exec_args.data()));
        
        // If we get here, execvp failed. Write error to PTY before dying.
        const char* err_msg = "Failed to execute shell: ";
        if (write(STDOUT_FILENO, err_msg, strlen(err_msg)) >= 0 &&
            write(STDOUT_FILENO, shell_path.c_str(), shell_path.length()) >= 0) {
            if (write(STDOUT_FILENO, "\r\n", 2) < 0) {}
        }
        _exit(1);
    }

    m_exit_code = -1;
    log::info("PtyProcess: Spawned child shell '{}' (PID: {}) on PTY '{}'", shell_path, m_child_pid, pts_name);
    return true;
}

ssize_t PtyProcess::read_bytes(char* buffer, size_t max_len) {
    if (m_master_fd < 0) return -1;
    errno = 0;
    ssize_t n = read(m_master_fd, buffer, max_len);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        return 0;
    }
    return n;
}

ssize_t PtyProcess::write_bytes(const char* data, size_t len) {
    if (m_master_fd < 0 || !data || len == 0) return -1;
    size_t written = 0;
    int eagainRetries = 0;
    while (written < len) {
        ssize_t n = write(m_master_fd, data + written, len - written);
        if (n > 0) {
            written += static_cast<size_t>(n);
            eagainRetries = 0;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (++eagainRetries > 50) break;
            usleep(1000);
            continue;
        }
        return (written > 0) ? static_cast<ssize_t>(written) : -1;
    }
    return static_cast<ssize_t>(written);
}

bool PtyProcess::set_window_size(uint16_t cols, uint16_t rows, uint16_t xpixel, uint16_t ypixel) {
    if (m_master_fd < 0) return false;
    struct winsize ws {};
    ws.ws_col = cols;
    ws.ws_row = rows;
    ws.ws_xpixel = xpixel;
    ws.ws_ypixel = ypixel;
    return ioctl(m_master_fd, TIOCSWINSZ, &ws) == 0;
}

bool PtyProcess::is_running() const noexcept {
    if (m_child_pid <= 0) return false;
    int status = 0;
    pid_t res = waitpid(m_child_pid, &status, WNOHANG);
    if (res == 0) return true;
    if (res == m_child_pid) {
        if (WIFEXITED(status)) {
            m_exit_code = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            m_exit_code = 128 + WTERMSIG(status);
        } else {
            m_exit_code = -1;
        }
        m_child_pid = -1;
    }
    return false;
}

void PtyProcess::terminate() {
    if (m_master_fd >= 0) {
        close(m_master_fd);
        m_master_fd = -1;
    }
    if (m_child_pid > 0) {
        auto wait_briefly = [this](int max_steps_10ms) {
            for (int i = 0; i < max_steps_10ms; ++i) {
                if (!is_running()) return true;
                usleep(10000);
            }
            return !is_running();
        };

        kill(m_child_pid, SIGHUP);
        if (!wait_briefly(10)) {
            kill(m_child_pid, SIGTERM);
            if (!wait_briefly(10)) {
                kill(m_child_pid, SIGKILL);
                int status = 0;
                if (waitpid(m_child_pid, &status, 0) == m_child_pid) {
                    if (WIFEXITED(status)) m_exit_code = WEXITSTATUS(status);
                    else if (WIFSIGNALED(status)) m_exit_code = 128 + WTERMSIG(status);
                }
                m_child_pid = -1;
            }
        }
    }
}

} // namespace tinexus::terminal
