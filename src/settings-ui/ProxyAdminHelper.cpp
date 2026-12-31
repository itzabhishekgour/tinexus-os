// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ProxyAdminHelper.cpp — Atomic Pure-C++20 Root Proxy Configuration Helper
// Invoked by Settings via pkexec (zero Qt, zero /bin/sh, strict validation).
// ============================================================================
#include "settings-ui/ProxyConfig.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

int run_exec_capture(const char* prog, const std::vector<std::string>& args, std::string* stdout_out) {
    int out_pipe[2]{-1, -1};
    if (stdout_out && ::pipe(out_pipe) != 0) return -1;

    pid_t pid = ::fork();
    if (pid < 0) {
        if (out_pipe[0] >= 0) { ::close(out_pipe[0]); ::close(out_pipe[1]); }
        return -1;
    }

    if (pid == 0) {
        if (stdout_out) {
            ::dup2(out_pipe[1], STDOUT_FILENO);
            ::close(out_pipe[0]);
            ::close(out_pipe[1]);
        } else {
            int devnull = ::open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                ::dup2(devnull, STDOUT_FILENO);
                if (devnull > 2) ::close(devnull);
            }
        }
        int devnull_err = ::open("/dev/null", O_WRONLY);
        if (devnull_err >= 0) {
            ::dup2(devnull_err, STDERR_FILENO);
            if (devnull_err > 2) ::close(devnull_err);
        }
        int devnull_in = ::open("/dev/null", O_RDONLY);
        if (devnull_in >= 0) {
            ::dup2(devnull_in, STDIN_FILENO);
            if (devnull_in > 2) ::close(devnull_in);
        }

        std::vector<char*> argv_ptrs;
        argv_ptrs.reserve(args.size() + 1);
        for (const auto& s : args) argv_ptrs.push_back(const_cast<char*>(s.c_str()));
        argv_ptrs.push_back(nullptr);
        ::execv(prog, argv_ptrs.data());
        ::_exit(127);
    }

    if (stdout_out) {
        ::close(out_pipe[1]);
        stdout_out->clear();
        char buf[512];
        for (;;) {
            ssize_t n = ::read(out_pipe[0], buf, sizeof(buf));
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (n == 0) break;
            stdout_out->append(buf, static_cast<size_t>(n));
        }
        ::close(out_pipe[0]);
    }

    int st = 0;
    while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

void handle_packagekit_restart() {
    auto is_active = []() -> bool {
        if (::access("/usr/bin/systemctl", X_OK) != 0) return false;
        return run_exec_capture("/usr/bin/systemctl",
                                {"systemctl", "is-active", "--quiet", "packagekit.service"},
                                nullptr) == 0;
    };
    auto tx_state = []() -> int {
        if (::access("/usr/bin/busctl", X_OK) != 0) return -1;
        std::string out;
        const int rc = run_exec_capture("/usr/bin/busctl", {
            "busctl", "--system", "--json=short", "call",
            "org.freedesktop.PackageKit",
            "/org/freedesktop/PackageKit",
            "org.freedesktop.PackageKit",
            "GetTransactionList"
        }, &out);
        if (rc != 0) return -1;
        return tinexus::proxy::parse_packagekit_tx_list_json(out);
    };
    auto do_restart = []() -> bool {
        return run_exec_capture("/usr/bin/systemctl",
                                {"systemctl", "restart", "packagekit.service"},
                                nullptr) == 0;
    };
    auto do_sleep = [](int ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    };

    const auto outcome = tinexus::proxy::maybe_restart_packagekit(
        is_active, tx_state, do_restart, do_sleep, 2, 1000);
    if (outcome == tinexus::proxy::PackageKitRestartOutcome::DeferredBusy) {
        std::cout << "PACKAGEKIT_DEFERRED=1: PackageKit is running a transaction; proxy changes will take effect after it finishes.\n";
    } else if (outcome == tinexus::proxy::PackageKitRestartOutcome::RestartFailed) {
        std::cout << "PACKAGEKIT_DEFERRED=1: Could not restart PackageKit; proxy changes will take effect after restart.\n";
    } else if (outcome == tinexus::proxy::PackageKitRestartOutcome::Restarted) {
        std::cout << "PACKAGEKIT_RESTARTED=1\n";
    } else {
        std::cout << "PACKAGEKIT_NOT_RUNNING=1\n";
    }
}

void print_usage() {
    std::cerr << "Usage:\n"
              << "  tinexus-proxy-admin off\n"
              << "  tinexus-proxy-admin manual [--http-host H --http-port P] [--https-host H --https-port P] [--bypass a,b,c]\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (::geteuid() != 0) {
        std::cerr << "tinexus-proxy-admin must be run as root via pkexec.\n";
        return 1;
    }
    if (argc < 2) {
        print_usage();
        return 2;
    }

    const std::string mode(argv[1]);
    tinexus::proxy::ManagedPaths paths;

    if (mode == "off") {
        if (argc != 2) {
            print_usage();
            return 2;
        }
        const auto res = tinexus::proxy::apply_off_to_paths(paths);
        if (!res.ok) {
            std::cerr << res.error << "\n";
            return 1;
        }
        handle_packagekit_restart();
        std::cout << "OK\n";
        return 0;
    }

    if (mode == "manual") {
        std::string http_host, http_port, https_host, https_port, bypass;
        for (int i = 2; i < argc; ++i) {
            const std::string arg(argv[i]);
            if (i + 1 >= argc) {
                std::cerr << "Missing value for option: " << arg << "\n";
                return 2;
            }
            const std::string val(argv[++i]);
            if (arg == "--http-host") http_host = val;
            else if (arg == "--http-port") http_port = val;
            else if (arg == "--https-host") https_host = val;
            else if (arg == "--https-port") https_port = val;
            else if (arg == "--bypass") bypass = val;
            else {
                std::cerr << "Unknown option: " << arg << "\n";
                return 2;
            }
        }

        const auto v = tinexus::proxy::validate_manual_inputs(
            http_host, http_port, https_host, https_port, bypass);
        if (!v.ok) {
            std::cerr << v.error << "\n";
            return 2;
        }
        const auto res = tinexus::proxy::apply_manual_to_paths(v.config, paths);
        if (!res.ok) {
            std::cerr << res.error << "\n";
            return 1;
        }
        handle_packagekit_restart();
        std::cout << "OK\n";
        return 0;
    }

    print_usage();
    return 2;
}
