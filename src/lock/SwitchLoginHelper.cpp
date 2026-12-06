// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// SwitchLoginHelper.cpp — Minimal Privileged Cross-UID PAM Check Helper
// Pure C++20 (zero Qt, zero /bin/sh, zero systemd-run/VT/chvt). Owned root:root mode 04755.
// Session lifecycle and VT switching are delegated cleanly to greetd + systemd-logind.
// ============================================================================
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <pwd.h>
#include <security/pam_appl.h>
#include <string>
#include <unistd.h>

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

    if (mode != "check") {
        std::cerr << "Unsupported mode '" << mode << "': session switching uses greetd + systemd-logind\n";
        return 2;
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
    return 0;
}
