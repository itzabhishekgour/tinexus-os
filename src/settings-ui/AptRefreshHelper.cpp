// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AptRefreshHelper.cpp — Zero-argument root helper to refresh APT indexes.
// Invoked via pkexec under polkit action io.tinexus.updates.refresh.
// ============================================================================
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

int main(int argc, char* /*argv*/[]) {
    if (argc != 1) {
        std::cerr << "tinexus-apt-refresh accepts no arguments\n";
        return 2;
    }
    if (::geteuid() != 0) {
        std::cerr << "tinexus-apt-refresh must run as root (via pkexec)\n";
        return 1;
    }

    // Detach stdin to /dev/null so apt-get can never block waiting for input.
    const int devnull = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (devnull >= 0) {
        ::dup2(devnull, STDIN_FILENO);
        if (devnull > STDERR_FILENO) ::close(devnull);
    }

    char prog[] = "/usr/bin/apt-get";
    char opt_flag[] = "-o";
    char opt_val[] = "APT::Color=0";
    char cmd[] = "update";
    char quiet[] = "-q";
    char* const exec_argv[] = {prog, opt_flag, opt_val, cmd, quiet, nullptr};

    char env_path[] = "PATH=/usr/sbin:/usr/bin:/sbin:/bin";
    char env_fe[] = "DEBIAN_FRONTEND=noninteractive";
    char env_lc[] = "LC_ALL=C.UTF-8";
    char* const exec_env[] = {env_path, env_fe, env_lc, nullptr};

    ::execve(prog, exec_argv, exec_env);
    std::cerr << "Failed to execute /usr/bin/apt-get\n";
    return 127;
}
