// ============================================================================
// SwitchLoginHelper.cpp — Privileged Root PAM Verification & VT Session Launcher
// Pure C++20 (zero Qt, zero /bin/sh). Owned root:root mode 04755.
// Enables cross-user verification when tinexus-lock runs unprivileged,
// bypassing /sbin/unix_chkpwd's UID == target_uid restriction WITHOUT bypassing PAM.
// ============================================================================
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <iostream>
#include <linux/vt.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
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

bool read_password_stdin(std::string& pw_out) {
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
    pw_out.assign(buf, used);
    ::explicit_bzero(buf, sizeof(buf));
    while (!pw_out.empty() && (pw_out.back() == '\n' || pw_out.back() == '\r')) {
        pw_out.pop_back();
    }
    return true;
}

struct PamConvState {
    const char* password;
};

int switch_pam_conv(int num_msg, const struct pam_message** msg,
                    struct pam_response** resp, void* appdata_ptr) {
    auto* state = static_cast<PamConvState*>(appdata_ptr);
    *resp = static_cast<struct pam_response*>(
        calloc(static_cast<size_t>(num_msg), sizeof(struct pam_response)));
    if (!*resp) return PAM_BUF_ERR;
    for (int i = 0; i < num_msg; ++i) {
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF ||
            msg[i]->msg_style == PAM_PROMPT_ECHO_ON) {
            (*resp)[i].resp = strdup(state->password ? state->password : "");
        }
    }
    return PAM_SUCCESS;
}

bool authenticate_root_pam(const std::string& target_user,
                           const std::string& password,
                           std::string& err_out,
                           bool* is_infra_err = nullptr) {
    PamConvState state{password.c_str()};
    struct pam_conv conv{switch_pam_conv, &state};
    pam_handle_t* pamh = nullptr;

    int ret = pam_start("tinexus-lock", target_user.c_str(), &conv, &pamh);
    if (ret != PAM_SUCCESS) {
        if (pamh) {
            pam_end(pamh, ret);
            pamh = nullptr;
        }
        ret = pam_start("login", target_user.c_str(), &conv, &pamh);
    }
    if (ret != PAM_SUCCESS) {
        if (is_infra_err) *is_infra_err = true;
        err_out = pamh ? pam_strerror(pamh, ret) : "pam_start failed";
        if (pamh) pam_end(pamh, ret);
        return false;
    }

    ret = pam_authenticate(pamh, 0);
    if (ret == PAM_SUCCESS) {
        int acct_ret = pam_acct_mgmt(pamh, 0);
        if (acct_ret != PAM_SUCCESS) {
            if (is_infra_err) *is_infra_err = (acct_ret == PAM_SERVICE_ERR || acct_ret == PAM_SYSTEM_ERR);
            err_out = pam_strerror(pamh, acct_ret);
            pam_end(pamh, acct_ret);
            return false;
        }
    } else {
        if (is_infra_err) {
            *is_infra_err = (ret == PAM_SERVICE_ERR || ret == PAM_SYSTEM_ERR || ret == PAM_AUTHINFO_UNAVAIL);
        }
        err_out = pam_strerror(pamh, ret);
    }
    pam_end(pamh, ret);
    return ret == PAM_SUCCESS;
}

int run_exec_wait(const char* prog, const std::vector<std::string>& args) {
    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        std::vector<char*> ptrs;
        ptrs.reserve(args.size() + 1);
        for (const auto& s : args) {
            ptrs.push_back(const_cast<char*>(s.c_str()));
        }
        ptrs.push_back(nullptr);
        ::execv(prog, ptrs.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int allocate_free_vt() {
    int tty_fd = ::open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty_fd < 0) return -1;
    int vtnr = -1;
    if (::ioctl(tty_fd, VT_OPENQRY, &vtnr) != 0 || vtnr < 2 || vtnr > 12) {
        vtnr = -1;
    }
    ::close(tty_fd);
    return vtnr;
}

bool launch_user_vt_session(const struct passwd* pw, std::string& err_out) {
    const std::string uname = pw->pw_name;
    const std::string home = pw->pw_dir && pw->pw_dir[0] ? pw->pw_dir : ("/home/" + uname);
    const std::string run_dir = "/run/user/" + std::to_string(pw->pw_uid);

    if (::access("/usr/bin/dm-tool", X_OK) == 0) {
        if (run_exec_wait("/usr/bin/dm-tool", {"/usr/bin/dm-tool", "switch-to-user", uname}) == 0) {
            return true;
        }
    }

    const int vtnr = allocate_free_vt();
    if (vtnr < 2) {
        err_out = "No free virtual terminal available for secondary graphical session";
        return false;
    }

    ::mkdir("/run/user", 0755);
    ::mkdir(run_dir.c_str(), 0700);
    if (::chown(run_dir.c_str(), pw->pw_uid, pw->pw_gid) != 0) {
        err_out = "chown failed on runtime dir " + run_dir;
        return false;
    }
    ::chmod(run_dir.c_str(), 0700);

    if (::access("/usr/bin/systemd-run", X_OK) != 0) {
        err_out = "systemd-run unavailable to launch secondary seat0 user session";
        return false;
    }

    const std::string unit_comp = "tinexus-switch-comp-" + std::to_string(pw->pw_uid) + "-tty" + std::to_string(vtnr);
    const std::string unit_serv = "tinexus-switch-serv-" + std::to_string(pw->pw_uid) + "-tty" + std::to_string(vtnr);
    const std::string tty_path = "/dev/tty" + std::to_string(vtnr);

    // Stop stale transient units with same name if any
    run_exec_wait("/bin/systemctl", {"/bin/systemctl", "stop", unit_serv + ".service"});
    run_exec_wait("/bin/systemctl", {"/bin/systemctl", "stop", unit_comp + ".service"});

    const int comp_rc = run_exec_wait("/usr/bin/systemd-run", {
        "/usr/bin/systemd-run",
        "--unit=" + unit_comp,
        "--uid=" + std::to_string(pw->pw_uid),
        "--gid=" + std::to_string(pw->pw_gid),
        "--property=SupplementaryGroups=video input render seat audio",
        "--property=PAMName=tinexus-session",
        "--property=TTYPath=" + tty_path,
        "--setenv=USER=" + uname,
        "--setenv=LOGNAME=" + uname,
        "--setenv=HOME=" + home,
        "--setenv=XDG_RUNTIME_DIR=" + run_dir,
        "--setenv=XDG_VTNR=" + std::to_string(vtnr),
        "--setenv=XDG_SEAT=seat0",
        "--setenv=XDG_SESSION_TYPE=wayland",
        "--setenv=XDG_CURRENT_DESKTOP=Tinexus:wlroots",
        "--setenv=LIBSEAT_BACKEND=seatd",
        "--setenv=SEATD_SOCK=/run/seatd.sock",
        "/usr/bin/tinexus-comp"
    });
    if (comp_rc != 0) {
        err_out = "Failed to launch secondary compositor session on " + tty_path;
        return false;
    }

    // Activate target VT so compositor acquires DRM master and renders LockWindow/Session cleanly
    if (::access("/usr/bin/chvt", X_OK) == 0) {
        run_exec_wait("/usr/bin/chvt", {"/usr/bin/chvt", std::to_string(vtnr)});
    } else if (::access("/bin/chvt", X_OK) == 0) {
        run_exec_wait("/bin/chvt", {"/bin/chvt", std::to_string(vtnr)});
    }

    // Wait briefly for target user's Wayland socket before starting tinexus-serviced
    const std::string wl_sock = run_dir + "/wayland-0";
    for (int i = 0; i < 40; ++i) {
        if (::access(wl_sock.c_str(), F_OK) == 0) break;
        ::usleep(50000);
    }

    run_exec_wait("/usr/bin/systemd-run", {
        "/usr/bin/systemd-run",
        "--unit=" + unit_serv,
        "--uid=" + std::to_string(pw->pw_uid),
        "--gid=" + std::to_string(pw->pw_gid),
        "--property=SupplementaryGroups=audio video input render seat netdev",
        "--property=PAMName=tinexus-session",
        "--setenv=USER=" + uname,
        "--setenv=LOGNAME=" + uname,
        "--setenv=HOME=" + home,
        "--setenv=XDG_RUNTIME_DIR=" + run_dir,
        "--setenv=WAYLAND_DISPLAY=wayland-0",
        "--setenv=XDG_VTNR=" + std::to_string(vtnr),
        "--setenv=XDG_SEAT=seat0",
        "--setenv=XDG_SESSION_TYPE=wayland",
        "--setenv=XDG_CURRENT_DESKTOP=Tinexus:wlroots",
        "/usr/bin/tinexus-serviced"
    });
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    ::clearenv();
    ::setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);

    if (::geteuid() != 0) {
        std::cerr << "tinexus-switch-login requires root privileges (missing setuid bit)\n";
        return 4;
    }
    if (::setresuid(0, 0, 0) != 0) {
        std::cerr << "setresuid failed\n";
        return 4;
    }

    std::string mode = "check";
    std::string target_user;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--mode" && i + 1 < argc) {
            mode = argv[++i];
        } else if (arg == "--username" && i + 1 < argc) {
            target_user = argv[++i];
        }
    }

    if (!is_valid_username(target_user)) {
        std::cerr << "Invalid target username\n";
        return 2;
    }

    struct passwd pwd{};
    struct passwd* res = nullptr;
    char pw_buf[4096]{};
    if (::getpwnam_r(target_user.c_str(), &pwd, pw_buf, sizeof(pw_buf), &res) != 0 || !res) {
        std::cerr << "Unknown target account\n";
        return 1;
    }
    const std::string shell = res->pw_shell ? std::string(res->pw_shell) : std::string();
    const bool non_login_shell =
        (shell.size() >= 8 && shell.compare(shell.size() - 8, 8, "/nologin") == 0) ||
        (shell.size() >= 6 && shell.compare(shell.size() - 6, 6, "/false") == 0);
    if (res->pw_uid < 1000 || res->pw_uid >= 60000 || non_login_shell) {
        std::cerr << "Target account is not an interactive local user\n";
        return 1;
    }

    std::string password;
    read_password_stdin(password);

    std::string pam_err;
    bool pam_infra_err = false;
    const bool auth_ok = authenticate_root_pam(target_user, password, pam_err, &pam_infra_err);
    if (!password.empty()) {
        ::explicit_bzero(password.data(), password.size());
        password.clear();
    }

    if (!auth_ok) {
        std::cerr << (pam_err.empty() ? "PAM authentication failed" : pam_err) << "\n";
        return pam_infra_err ? 3 : 1;
    }

    if (mode == "check") {
        return 0;
    }
    if (mode == "switch") {
        std::string launch_err;
        if (!launch_user_vt_session(res, launch_err)) {
            std::cerr << launch_err << "\n";
            return 3;
        }
        return 0;
    }

    std::cerr << "Invalid mode: " << mode << "\n";
    return 2;
}
