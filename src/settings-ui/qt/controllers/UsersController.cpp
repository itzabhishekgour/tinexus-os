// SPDX-License-Identifier: GPL-2.0-or-later
#include "UsersController.hpp"
#include "settings/PasswordPolicy.hpp"
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <pwd.h>
#include <unistd.h>
#include <cstring>
#include <thread>
#if TINEXUS_SETTINGS_HAS_PAM
#include <security/pam_appl.h>
#endif

namespace tinexus::settings_ui {

namespace {
bool isValidUnixUsername(const QString& u) {
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    return re.match(u).hasMatch();
}

bool passwdContainsUsername(const std::string& username) {
    std::ifstream pf("/etc/passwd");
    if (!pf.is_open()) return false;
    std::string line;
    const std::string prefix = username + ":";
    while (std::getline(pf, line)) {
        if (line.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

bool userInSudoGroup(const std::string& username) {
    std::ifstream gf("/etc/group");
    if (!gf.is_open()) return false;
    std::string line;
    while (std::getline(gf, line)) {
        if (!line.starts_with("sudo:")) continue;
        auto lastColon = line.rfind(':');
        if (lastColon == std::string::npos) continue;
        std::stringstream ms(line.substr(lastColon + 1));
        std::string tok;
        while (std::getline(ms, tok, ',')) {
            if (tok == username) return true;
        }
    }
    return false;
}

QString initialsFromName(const QString& name) {
    QStringList parts = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        return (parts[0].left(1) + parts[1].left(1)).toUpper();
    }
    return name.left(2).toUpper();
}

bool runPrivileged(const QStringList& cmdArgs, const QByteArray& stdinData, QString& errOut, int timeoutMs = 5000) {
    // Try passwordless sudo -n first (live ISO / NOPASSWD), then pkexec (Polkit GUI prompt on installed disks)
    QProcess p;
    QStringList sudoArgs{QStringLiteral("-n")};
    sudoArgs.append(cmdArgs);
    p.start(QStringLiteral("/usr/bin/sudo"), sudoArgs);
    if (p.waitForStarted(2000)) {
        if (!stdinData.isEmpty()) {
            p.write(stdinData);
        }
        p.closeWriteChannel();
        if (p.waitForFinished(timeoutMs) &&
            p.exitStatus() == QProcess::NormalExit &&
            p.exitCode() == 0) {
            return true;
        }
    }
    errOut = QString::fromUtf8(p.readAllStandardError()).trimmed();

    if (std::filesystem::exists("/usr/bin/pkexec")) {
        QProcess pk;
        pk.start(QStringLiteral("/usr/bin/pkexec"), cmdArgs);
        if (pk.waitForStarted(2000)) {
            if (!stdinData.isEmpty()) {
                pk.write(stdinData);
            }
            pk.closeWriteChannel();
            if (pk.waitForFinished(30000) &&
                pk.exitStatus() == QProcess::NormalExit &&
                pk.exitCode() == 0) {
                errOut.clear();
                return true;
            }
        }
        const QString pkErr = QString::fromUtf8(pk.readAllStandardError()).trimmed();
        if (!pkErr.isEmpty()) errOut = pkErr;
    }
    return false;
}

QString resolveValidUserGroups(bool isAdmin) {
    std::ifstream gf("/etc/group");
    QStringList existing;
    std::string line;
    QStringList desired = {
        QStringLiteral("audio"),
        QStringLiteral("video"),
        QStringLiteral("input"),
        QStringLiteral("render"),
        QStringLiteral("seat"),
        QStringLiteral("plugdev"),
        QStringLiteral("netdev")
    };
    if (isAdmin) {
        desired.prepend(QStringLiteral("sudo"));
    }
    if (gf.is_open()) {
        std::vector<std::string> present;
        while (std::getline(gf, line)) {
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
                present.push_back(line.substr(0, colon));
            }
        }
        for (const QString& g : desired) {
            const std::string gs = g.toStdString();
            for (const auto& p : present) {
                if (p == gs) {
                    existing.append(g);
                    break;
                }
            }
        }
    }
    if (existing.isEmpty()) {
        return isAdmin ? QStringLiteral("sudo,audio,video") : QStringLiteral("audio,video");
    }
    return existing.join(QLatin1Char(','));
}

#if TINEXUS_SETTINGS_HAS_PAM
struct PamAuthState {
    const char* password;
};

int users_pam_conversation(int num_msg, const struct pam_message** msg,
                           struct pam_response** resp, void* appdata_ptr) {
    auto* state = static_cast<PamAuthState*>(appdata_ptr);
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

bool verify_user_pam(const std::string& username, const std::string& password) {
    if (username.empty()) return false;
    PamAuthState data{password.c_str()};
    struct pam_conv conv{users_pam_conversation, &data};
    pam_handle_t* pamh = nullptr;

    int ret = pam_start("tinexus-lock", username.c_str(), &conv, &pamh);
    if (ret != PAM_SUCCESS) {
        if (pamh) {
            pam_end(pamh, ret);
            pamh = nullptr;
        }
        ret = pam_start("login", username.c_str(), &conv, &pamh);
    }
    if (ret != PAM_SUCCESS) {
        if (pamh) pam_end(pamh, ret);
        return false;
    }

    ret = pam_authenticate(pamh, 0);
    if (ret == PAM_SUCCESS) {
        ret = pam_acct_mgmt(pamh, 0);
    }
    pam_end(pamh, ret);
    return ret == PAM_SUCCESS;
}
#endif
} // namespace

UsersController::UsersController(QObject* parent)
    : QObject(parent)
{
    refreshUsers();
}

void UsersController::refreshUsers() {
    m_users.clear();
    const uid_t curUid = ::getuid();
    if (struct passwd* cur = ::getpwuid(curUid)) {
        m_currentUser = QString::fromLatin1(cur->pw_name);
    }

    bool sawCurrent = false;
    std::ifstream pf("/etc/passwd");
    if (pf.is_open()) {
        std::string line;
        while (std::getline(pf, line)) {
            std::vector<std::string> fields;
            std::stringstream ss(line);
            std::string f;
            while (std::getline(ss, f, ':')) fields.push_back(f);
            if (fields.size() < 7) continue;
            int uid = -1;
            try { uid = std::stoi(fields[2]); } catch (...) { continue; }
            const QString uname = QString::fromStdString(fields[0]);
            const bool isCurrent = (uname == m_currentUser);
            if ((uid < 1000 || uid >= 60000) && !isCurrent) continue;

            QString gecos = QString::fromStdString(fields[4]).section(QLatin1Char(','), 0, 0).trimmed();
            if (gecos.isEmpty()) gecos = uname;
            if (isCurrent) sawCurrent = true;

            QVariantMap u;
            u[QStringLiteral("username")] = uname;
            u[QStringLiteral("realName")] = gecos;
            u[QStringLiteral("uid")] = uid;
            u[QStringLiteral("isAdmin")] = (uid == 0) || userInSudoGroup(fields[0]);
            u[QStringLiteral("isCurrent")] = isCurrent;
            u[QStringLiteral("initials")] = initialsFromName(gecos);
            m_users.append(u);
        }
    }
    (void)sawCurrent;
    emit usersChanged();
}

void UsersController::createUser(const QString& username, const QString& fullName, const QString& password, bool isAdmin) {
    const QString uname = username.trimmed().toLower();
    if (!isValidUnixUsername(uname)) {
        emit toastRequested(QStringLiteral("Invalid username (use lowercase letters, digits, '-' or '_')"), true);
        return;
    }
    if (passwdContainsUsername(uname.toStdString())) {
        emit toastRequested(QStringLiteral("Account '@%1' already exists").arg(uname), true);
        return;
    }
    if (password.size() < tinexus::settings_ui::kMinPasswordLength ||
        password == uname ||
        password.contains(QLatin1Char('\n')) ||
        password.contains(QLatin1Char('\r')) ||
        password.contains(QLatin1Char('\0'))) {
        emit toastRequested(
            QStringLiteral("Password must be at least %1 characters, single-line, and not match the username")
                .arg(tinexus::settings_ui::kMinPasswordLength),
            true);
        return;
    }

    QString safeReal = fullName.trimmed().isEmpty() ? uname : fullName.trimmed();
    safeReal.remove(QLatin1Char(':'));
    safeReal.remove(QLatin1Char(','));
    safeReal.remove(QLatin1Char('\n'));
    safeReal.remove(QLatin1Char('\r'));

    QPointer<UsersController> self(this);
    std::thread([self, uname, safeReal, password, isAdmin]() {
        const QString groups = resolveValidUserGroups(isAdmin);
        QByteArray pwPayload = (uname + QLatin1Char(':') + password + QLatin1Char('\n')).toUtf8();
        QString err;
        bool okCreated = false;

        if (std::filesystem::exists("/usr/bin/tinexus-user-admin")) {
            // Single atomic privileged helper invocation (single Polkit prompt on installed disks)
            okCreated = runPrivileged(
                {QStringLiteral("/usr/bin/tinexus-user-admin"),
                 QStringLiteral("create"),
                 QStringLiteral("--username"), uname,
                 QStringLiteral("--gecos"), safeReal,
                 QStringLiteral("--groups"), groups},
                pwPayload, err, 15000);
        } else {
            bool okAdd = runPrivileged(
                {QStringLiteral("/usr/sbin/useradd"), QStringLiteral("-m"),
                 QStringLiteral("-s"), QStringLiteral("/bin/bash"),
                 QStringLiteral("-G"), groups,
                 QStringLiteral("-c"), safeReal, uname},
                {}, err, 5000);
            if (okAdd) {
                QString pwErr;
                const bool okPw = runPrivileged({QStringLiteral("/usr/sbin/chpasswd")}, pwPayload, pwErr, 5000);
                if (!okPw) {
                    QString rbErr;
                    runPrivileged({QStringLiteral("/usr/sbin/userdel"), QStringLiteral("-r"), uname}, {}, rbErr, 5000);
                    err = pwErr.isEmpty() ? QStringLiteral("Failed to set password for '%1'").arg(uname) : pwErr;
                } else {
                    okCreated = true;
                }
            }
        }

        if (!pwPayload.isEmpty()) {
            ::explicit_bzero(pwPayload.data(), static_cast<size_t>(pwPayload.size()));
            pwPayload.clear();
        }

        if (self) {
            QMetaObject::invokeMethod(self, [self, uname, okCreated, err]() {
                if (!self) return;
                self->refreshUsers();
                const QString failMsg = err.isEmpty()
                    ? QStringLiteral("Failed to create account '%1'").arg(uname)
                    : err;
                emit self->toastRequested(okCreated ? QStringLiteral("Account '%1' created").arg(uname) : failMsg,
                                          !okCreated);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void UsersController::changePassword(const QString& username,
                                     const QString& currentPassword,
                                     const QString& newPassword) {
    const QString uname = username.trimmed();
    if (!isValidUnixUsername(uname) ||
        newPassword.size() < tinexus::settings_ui::kMinPasswordLength ||
        newPassword == uname ||
        newPassword.contains(QLatin1Char('\n')) ||
        newPassword.contains(QLatin1Char('\r')) ||
        newPassword.contains(QLatin1Char('\0'))) {
        emit toastRequested(
            QStringLiteral("New password must be at least %1 characters and not match the username")
                .arg(tinexus::settings_ui::kMinPasswordLength),
            true);
        return;
    }

    const bool selfChange = (uname == m_currentUser);
    QPointer<UsersController> self(this);
    std::thread([self, uname, selfChange, currentPassword, newPassword]() {
#if TINEXUS_SETTINGS_HAS_PAM
        // Unprivileged UID 1000 can only invoke /sbin/unix_chkpwd for its own UID.
        // Changing another user's password is authorized by Polkit / sudo via runPrivileged().
        if (selfChange) {
            std::string curPass = currentPassword.toStdString();
            const bool verified = verify_user_pam(uname.toStdString(), curPass);
            if (!curPass.empty()) {
                ::explicit_bzero(curPass.data(), curPass.size());
            }
            if (!verified) {
                if (self) {
                    QMetaObject::invokeMethod(self, [self]() {
                        if (!self) return;
                        emit self->toastRequested(QStringLiteral("Current password verification failed"), true);
                    }, Qt::QueuedConnection);
                }
                return;
            }
        }
#else
        (void)selfChange;
        (void)currentPassword;
#endif
        QByteArray pwPayload = (uname + QLatin1Char(':') + newPassword + QLatin1Char('\n')).toUtf8();
        QString err;
        bool ok = false;
        if (std::filesystem::exists("/usr/bin/tinexus-user-admin")) {
            ok = runPrivileged(
                {QStringLiteral("/usr/bin/tinexus-user-admin"),
                 QStringLiteral("passwd"),
                 QStringLiteral("--username"), uname},
                pwPayload, err, 15000);
        } else {
            ok = runPrivileged(
                {QStringLiteral("/usr/sbin/chpasswd")},
                pwPayload, err, 5000);
        }
        if (!pwPayload.isEmpty()) {
            ::explicit_bzero(pwPayload.data(), static_cast<size_t>(pwPayload.size()));
            pwPayload.clear();
        }
        if (self) {
            QMetaObject::invokeMethod(self, [self, uname, ok, err]() {
                if (!self) return;
                const QString failMsg = err.isEmpty()
                    ? QStringLiteral("Failed to update password")
                    : QStringLiteral("Password update failed: %1").arg(err);
                emit self->toastRequested(ok ? QStringLiteral("Updated password for '%1'").arg(uname)
                                             : failMsg, !ok);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void UsersController::setUserAdmin(const QString& username, bool isAdmin) {
    const QString uname = username.trimmed();
    if (!isValidUnixUsername(uname) || uname == QLatin1String("root")) return;
    if (uname == m_currentUser && !isAdmin) {
        emit toastRequested(QStringLiteral("Cannot revoke administrator access for the signed-in account"), true);
        return;
    }

    QPointer<UsersController> self(this);
    std::thread([self, uname, isAdmin]() {
        QString err;
        bool ok = false;
        if (isAdmin) {
            ok = runPrivileged(
                {QStringLiteral("/usr/sbin/usermod"), QStringLiteral("-aG"), QStringLiteral("sudo"), uname},
                {}, err, 6000);
        } else {
            ok = runPrivileged(
                {QStringLiteral("/usr/bin/gpasswd"), QStringLiteral("-d"), uname, QStringLiteral("sudo")},
                {}, err, 6000);
        }
        if (self) {
            QMetaObject::invokeMethod(self, [self, uname, isAdmin, ok, err]() {
                if (!self) return;
                self->refreshUsers();
                const QString failMsg = err.isEmpty()
                    ? QStringLiteral("Failed to update role for '@%1'").arg(uname)
                    : err;
                emit self->toastRequested(
                    ok ? QStringLiteral("@%1 is now %2").arg(uname, isAdmin ? QStringLiteral("Administrator") : QStringLiteral("Standard User"))
                       : failMsg,
                    !ok);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void UsersController::setUserFullName(const QString& username, const QString& fullName) {
    const QString uname = username.trimmed();
    if (!isValidUnixUsername(uname)) return;
    QString safeName = fullName.trimmed();
    safeName.remove(QLatin1Char(':'));
    safeName.remove(QLatin1Char(','));
    safeName.remove(QLatin1Char('\n'));
    safeName.remove(QLatin1Char('\r'));
    if (safeName.isEmpty()) {
        emit toastRequested(QStringLiteral("Display name cannot be empty"), true);
        return;
    }

    QPointer<UsersController> self(this);
    std::thread([self, uname, safeName]() {
        QString err;
        const bool ok = runPrivileged(
            {QStringLiteral("/usr/sbin/usermod"), QStringLiteral("-c"), safeName, uname},
            {}, err, 6000);
        if (self) {
            QMetaObject::invokeMethod(self, [self, uname, safeName, ok, err]() {
                if (!self) return;
                self->refreshUsers();
                if (ok && uname == self->m_currentUser) {
                    emit self->userProfileUpdated();
                }
                const QString failMsg = err.isEmpty()
                    ? QStringLiteral("Failed to update display name for '@%1'").arg(uname)
                    : err;
                emit self->toastRequested(ok ? QStringLiteral("Updated display name") : failMsg, !ok);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void UsersController::deleteUser(const QString& username) {
    const QString uname = username.trimmed();
    if (!isValidUnixUsername(uname) || uname == m_currentUser || uname == QLatin1String("root")) {
        emit toastRequested(QStringLiteral("Cannot delete the currently signed-in account"), true);
        return;
    }

    QPointer<UsersController> self(this);
    std::thread([self, uname]() {
        QString err;
        const bool ok = runPrivileged(
            {QStringLiteral("/usr/sbin/userdel"), QStringLiteral("-r"), uname},
            {}, err, 8000);
        if (self) {
            QMetaObject::invokeMethod(self, [self, uname, ok, err]() {
                if (!self) return;
                self->refreshUsers();
                const QString failMsg = err.isEmpty()
                    ? QStringLiteral("Failed to remove account '@%1'").arg(uname)
                    : err;
                emit self->toastRequested(ok ? QStringLiteral("Removed account '@%1'").arg(uname)
                                             : failMsg, !ok);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

} // namespace tinexus::settings_ui
