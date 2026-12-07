// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// UsersAdminHelper.cpp — Atomic Pure-C++20 Root User Management Helper
// Invoked cleanly by Settings via sudo -n / pkexec (zero /bin/sh, zero Qt).
// ============================================================================
#include "settings/PasswordPolicy.hpp"
#include <cerrno>
#include <cstring>
#include <iostream>
#include <pwd.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

bool is_valid_username(const std::string& u) {
    if (u.empty() || u.size() > 32) return false;
    const unsigned char c0 = static_cast<unsigned char>(u[0]);
    if (!((c0 >= 'a' && c0 <= 'z') || c0 == '_')) return false;
    for (size_t i = 1; i < u.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(u[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

bool is_valid_groups_csv(const std::string& g) {
    if (g.empty()) return false;
    std::stringstream ss(g);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        if (!is_valid_username(tok)) return false;
    }
    return true;
}

bool write_all(int fd, const char* data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = ::write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

std::string read_all(int fd) {
    std::string out;
    char buf[1024];
    for (;;) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    return out;
}

int run_exec(const char* prog,
             const std::vector<std::string>& args,
             const std::string* stdin_data,
             std::string* stdout_out,
             std::string* stderr_out) {
    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
    int err_pipe[2]{-1, -1};

    if (stdin_data && ::pipe(in_pipe) != 0) return -1;
    if (::pipe(out_pipe) != 0 || ::pipe(err_pipe) != 0) {
        if (in_pipe[0] >= 0) { ::close(in_pipe[0]); ::close(in_pipe[1]); }
        if (out_pipe[0] >= 0) { ::close(out_pipe[0]); ::close(out_pipe[1]); }
        return -1;
    }

    pid_t pid = ::fork();
    if (pid < 0) {
        if (in_pipe[0] >= 0) { ::close(in_pipe[0]); ::close(in_pipe[1]); }
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        ::close(err_pipe[0]); ::close(err_pipe[1]);
        return -1;
    }

    if (pid == 0) {
        if (stdin_data) {
            ::dup2(in_pipe[0], STDIN_FILENO);
            ::close(in_pipe[0]);
            ::close(in_pipe[1]);
        }
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(err_pipe[1], STDERR_FILENO);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        ::close(err_pipe[0]); ::close(err_pipe[1]);

        std::vector<char*> argv_ptrs;
        argv_ptrs.reserve(args.size() + 1);
        for (const auto& s : args) {
            argv_ptrs.push_back(const_cast<char*>(s.c_str()));
        }
        argv_ptrs.push_back(nullptr);
        ::execv(prog, argv_ptrs.data());
        ::_exit(127);
    }

    if (stdin_data) {
        ::close(in_pipe[0]);
        write_all(in_pipe[1], stdin_data->data(), stdin_data->size());
        ::close(in_pipe[1]);
    }
    ::close(out_pipe[1]);
    ::close(err_pipe[1]);

    const std::string so = read_all(out_pipe[0]);
    const std::string se = read_all(err_pipe[0]);
    ::close(out_pipe[0]);
    ::close(err_pipe[0]);
    if (stdout_out) *stdout_out = so;
    if (stderr_out) *stderr_out = se;

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool verify_passwd_status_p(const std::string& username, std::string& diag) {
    std::string out, err;
    const int rc = run_exec("/usr/bin/passwd", {"/usr/bin/passwd", "-S", username}, nullptr, &out, &err);
    if (rc != 0) {
        diag = err.empty() ? "passwd -S failed" : err;
        return false;
    }
    std::istringstream iss(out);
    std::string u, status;
    iss >> u >> status;
    if (status != "P") {
        diag = "shadow password status is '" + status + "' (expected 'P')";
        return false;
    }
    return true;
}

bool read_chpasswd_stdin(const std::string& expected_user, std::string& payload_out, std::string& err_out) {
    char buf[512]{};
    size_t used = 0;
    while (used < sizeof(buf) - 1) {
        ssize_t n = ::read(STDIN_FILENO, buf + used, sizeof(buf) - 1 - used);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        used += static_cast<size_t>(n);
    }
    std::string raw(buf, used);
    ::explicit_bzero(buf, sizeof(buf));

    while (!raw.empty() && (raw.back() == '\n' || raw.back() == '\r')) {
        raw.pop_back();
    }
    const auto colon = raw.find(':');
    if (colon == std::string::npos) {
        ::explicit_bzero(raw.data(), raw.size());
        err_out = "Invalid password payload format";
        return false;
    }
    const std::string user_part = raw.substr(0, colon);
    const std::string pass_part = raw.substr(colon + 1);
    if (user_part != expected_user ||
        pass_part.size() < static_cast<size_t>(tinexus::settings_ui::kMinPasswordLength) ||
        pass_part == expected_user ||
        pass_part.find('\n') != std::string::npos ||
        pass_part.find('\r') != std::string::npos ||
        pass_part.find('\0') != std::string::npos) {
        ::explicit_bzero(raw.data(), raw.size());
        err_out = "Password must be single-line, at least " +
                  std::to_string(tinexus::settings_ui::kMinPasswordLength) +
                  " characters, and must not equal the username";
        return false;
    }
    payload_out = raw + "\n";
    ::explicit_bzero(raw.data(), raw.size());
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (::geteuid() != 0) {
        std::cerr << "tinexus-user-admin must run as root (via sudo or pkexec)\n";
        return 1;
    }
    if (argc < 2) {
        std::cerr << "Usage: tinexus-user-admin <create|passwd> ...\n";
        return 2;
    }

    const std::string mode = argv[1];
    std::string username;
    std::string gecos;
    std::string groups = "audio,video,input,render,seat,netdev";

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--username" && i + 1 < argc) {
            username = argv[++i];
        } else if (arg == "--gecos" && i + 1 < argc) {
            gecos = argv[++i];
        } else if (arg == "--groups" && i + 1 < argc) {
            groups = argv[++i];
        }
    }

    if (!is_valid_username(username)) {
        std::cerr << "Invalid username\n";
        return 2;
    }

    std::string chpasswd_line;
    std::string err_msg;
    if (!read_chpasswd_stdin(username, chpasswd_line, err_msg)) {
        std::cerr << err_msg << "\n";
        return 2;
    }

    int final_rc = 0;
    if (mode == "create") {
        if (!is_valid_groups_csv(groups)) {
            ::explicit_bzero(chpasswd_line.data(), chpasswd_line.size());
            std::cerr << "Invalid supplementary group list\n";
            return 2;
        }
        if (gecos.empty()) gecos = username;

        std::string add_err;
        const int add_rc = run_exec("/usr/sbin/useradd",
                                    {"/usr/sbin/useradd", "-m", "-s", "/bin/bash",
                                     "-G", groups, "-c", gecos, username},
                                    nullptr, nullptr, &add_err);
        if (add_rc != 0) {
            ::explicit_bzero(chpasswd_line.data(), chpasswd_line.size());
            std::cerr << (add_err.empty() ? "useradd failed" : add_err) << "\n";
            return 1;
        }

        std::string pw_err;
        const int pw_rc = run_exec("/usr/sbin/chpasswd",
                                   {"/usr/sbin/chpasswd"},
                                   &chpasswd_line, nullptr, &pw_err);
        std::string status_diag;
        if (pw_rc != 0 || !verify_passwd_status_p(username, status_diag)) {
            run_exec("/usr/sbin/userdel", {"/usr/sbin/userdel", "-r", username}, nullptr, nullptr, nullptr);
            if (!pw_err.empty()) {
                std::cerr << pw_err << "\n";
            } else if (!status_diag.empty()) {
                std::cerr << status_diag << "\n";
            } else {
                std::cerr << "chpasswd failed\n";
            }
            final_rc = 1;
        }
    } else if (mode == "passwd") {
        struct passwd pwd{};
        struct passwd* res = nullptr;
        char buf[4096]{};
        if (::getpwnam_r(username.c_str(), &pwd, buf, sizeof(buf), &res) != 0 || !res ||
            res->pw_uid < 1000 || res->pw_uid >= 60000) {
            ::explicit_bzero(chpasswd_line.data(), chpasswd_line.size());
            std::cerr << "Target account is missing or outside interactive UID range\n";
            return 1;
        }

        std::string pw_err;
        const int pw_rc = run_exec("/usr/sbin/chpasswd",
                                   {"/usr/sbin/chpasswd"},
                                   &chpasswd_line, nullptr, &pw_err);
        std::string status_diag;
        if (pw_rc != 0 || !verify_passwd_status_p(username, status_diag)) {
            if (!pw_err.empty()) {
                std::cerr << pw_err << "\n";
            } else if (!status_diag.empty()) {
                std::cerr << status_diag << "\n";
            } else {
                std::cerr << "chpasswd failed\n";
            }
            final_rc = 1;
        }
    } else {
        std::cerr << "Unknown mode: " << mode << "\n";
        final_rc = 2;
    }

    ::explicit_bzero(chpasswd_line.data(), chpasswd_line.size());
    return final_rc;
}
