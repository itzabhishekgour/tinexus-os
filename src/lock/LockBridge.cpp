// ============================================================================
// LockBridge.cpp — Qt6 Bridge for tinexus-lock
//   • PAM authentication (existing)
//   • D-Bus subscriber for live wallpaper sync (io.tinexus.shell.Wallpaper)
// ============================================================================
#include "LockBridge.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/logger.hpp>
#include <common/DBusNames.hpp>

#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>

#include <algorithm>
#include <cstdlib>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#include <string>

#if TINEXUS_LOCK_HAS_PAM
#include <security/pam_appl.h>

namespace {
struct PamData { const char* password; };

int pam_conversation(int num_msg, const struct pam_message** msg,
                     struct pam_response** resp, void* appdata_ptr) {
    auto* data = static_cast<PamData*>(appdata_ptr);
    *resp = static_cast<struct pam_response*>(
        calloc(static_cast<size_t>(num_msg), sizeof(struct pam_response)));
    if (!*resp) return PAM_BUF_ERR;
    for (int i = 0; i < num_msg; ++i) {
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF ||
            msg[i]->msg_style == PAM_PROMPT_ECHO_ON) {
            (*resp)[i].resp = strdup(data->password);
        }
    }
    return PAM_SUCCESS;
}
} // namespace
#endif

namespace tinexus::lock {

LockBridge::LockBridge(QObject* parent)
    : QObject(parent)
{
    if (struct passwd* pw = ::getpwuid(::getuid()); pw && pw->pw_name && pw->pw_name[0] != '\0') {
        m_sessionUser = QString::fromUtf8(pw->pw_name);
    } else {
        const char* u = getenv("USER");
        if (!u) u = getenv("LOGNAME");
        m_sessionUser = u ? QString::fromUtf8(u) : QStringLiteral("tinexus");
    }
    m_username = m_sessionUser;
    loadLocalUsers();

    updateClock();
    connect(&m_clockTimer, &QTimer::timeout, this, &LockBridge::updateClock);
    m_clockTimer.start(1000);

    reloadAppearance();

    // Subscribe to D-Bus io.tinexus.shell.Wallpaper for instantaneous wallpaper updates
    setupDBus();
}

void LockBridge::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    const QString newTime = now.toString(QStringLiteral("h:mm AP"));
    const QString newDate = now.toString(QStringLiteral("dddd, MMMM d"));

    if (newTime != m_currentTime || newDate != m_currentDate) {
        m_currentTime = newTime;
        m_currentDate = newDate;
        emit timeChanged();
    }
}

bool LockBridge::verifyPam(const std::string& targetUser,
                           const std::string& password,
                           QString* infraErrorOut) {
    if (infraErrorOut) infraErrorOut->clear();
#if TINEXUS_LOCK_HAS_PAM
    const char* user = !targetUser.empty() ? targetUser.c_str() : "tinexus";

    struct passwd pwd{};
    struct passwd* pwdResult = nullptr;
    char pwBuf[4096]{};
    if (::getpwnam_r(user, &pwd, pwBuf, sizeof(pwBuf), &pwdResult) != 0 || !pwdResult) {
        tinexus::log::warn("[lock] Unknown local user '{}' in PAM lookup", user);
        if (infraErrorOut) *infraErrorOut = QStringLiteral("Account '%1' does not exist").arg(QString::fromUtf8(user));
        return false;
    }
    const std::string shell = pwdResult->pw_shell ? std::string(pwdResult->pw_shell) : std::string();
    const bool nonLoginShell =
        (shell.size() >= 8 && shell.compare(shell.size() - 8, 8, "/nologin") == 0) ||
        (shell.size() >= 6 && shell.compare(shell.size() - 6, 6, "/false") == 0);
    if ((pwdResult->pw_uid < 1000 && pwdResult->pw_uid != ::getuid()) || nonLoginShell) {
        tinexus::log::warn("[lock] User '{}' (uid={}) is not eligible for interactive lock unlock",
                           user, static_cast<unsigned>(pwdResult->pw_uid));
        if (infraErrorOut) *infraErrorOut = QStringLiteral("Account '%1' is not eligible for interactive login").arg(QString::fromUtf8(user));
        return false;
    }

    // Cross-UID verification: Debian/Ubuntu /sbin/unix_chkpwd refuses getuid() != target_uid
    // unless caller is root. Delegate strictly to privileged root-PAM helper tinexus-switch-login.
    if (::geteuid() != 0 && pwdResult->pw_uid != ::getuid()) {
        const QString helperPath = QStringLiteral("/usr/bin/tinexus-switch-login");
        struct stat st{};
        if (!QFileInfo::exists(helperPath) || ::stat("/usr/bin/tinexus-switch-login", &st) != 0) {
            const QString msg = QStringLiteral("Cross-user authentication helper missing (/usr/bin/tinexus-switch-login)");
            tinexus::log::error("[lock] {}", msg.toStdString());
            if (infraErrorOut) *infraErrorOut = msg;
            return false;
        }
        if (st.st_uid != 0 || (st.st_mode & S_ISUID) == 0) {
            const QString msg = QStringLiteral("Cross-user helper lacks root setuid permissions");
            tinexus::log::error("[lock] {}", msg.toStdString());
            if (infraErrorOut) *infraErrorOut = msg;
            return false;
        }

        QProcess helper;
        helper.start(helperPath,
                     {QStringLiteral("--mode"), QStringLiteral("check"),
                      QStringLiteral("--username"), QString::fromUtf8(user)});
        if (!helper.waitForStarted(2000)) {
            const QString msg = QStringLiteral("Failed to launch cross-user authentication helper");
            tinexus::log::error("[lock] {}", msg.toStdString());
            if (infraErrorOut) *infraErrorOut = msg;
            return false;
        }

        QByteArray pwBytes = QByteArray(password.data(), static_cast<qsizetype>(password.size()));
        pwBytes.append('\n');
        helper.write(pwBytes);
        helper.closeWriteChannel();
        if (!pwBytes.isEmpty()) {
            ::explicit_bzero(pwBytes.data(), static_cast<size_t>(pwBytes.size()));
            pwBytes.clear();
        }

        if (!helper.waitForFinished(8000) || helper.exitStatus() != QProcess::NormalExit) {
            const QString msg = QStringLiteral("Cross-user authentication helper crashed or timed out");
            tinexus::log::error("[lock] {}", msg.toStdString());
            if (infraErrorOut) *infraErrorOut = msg;
            return false;
        }

        const int exitCode = helper.exitCode();
        const QString hErr = QString::fromUtf8(helper.readAllStandardError()).trimmed();
        if (exitCode == 0) {
            tinexus::log::info("[lock] Cross-user PAM authentication result for '{}': SUCCESS", user);
            return true;
        }
        if (!hErr.isEmpty()) {
            tinexus::log::warn("[lock] Cross-user PAM helper failed for '{}' (rc={}): {}",
                               user, exitCode, hErr.toStdString());
        }
        if (infraErrorOut && (exitCode != 1 || hErr.contains(QStringLiteral("root privileges"), Qt::CaseInsensitive))) {
            *infraErrorOut = hErr.isEmpty()
                ? QStringLiteral("Cross-user helper error (exit code %1)").arg(exitCode)
                : hErr;
        }
        tinexus::log::info("[lock] Cross-user PAM authentication result for '{}': FAIL", user);
        return false;
    }

    PamData data{password.c_str()};
    struct pam_conv conv{pam_conversation, &data};
    pam_handle_t* pamh = nullptr;

    // Try service "tinexus-lock" first, fallback to "login"
    int ret = pam_start("tinexus-lock", user, &conv, &pamh);
    if (ret != PAM_SUCCESS) {
        if (pamh) {
            pam_end(pamh, ret);
            pamh = nullptr;
        }
        ret = pam_start("login", user, &conv, &pamh);
    }
    if (ret != PAM_SUCCESS) {
        const char* errStr = pamh ? pam_strerror(pamh, ret) : "unknown";
        tinexus::log::error("[lock] pam_start failed for '{}': {}", user, errStr);
        if (infraErrorOut) *infraErrorOut = QStringLiteral("PAM initialization failed: %1").arg(QString::fromUtf8(errStr));
        if (pamh) pam_end(pamh, ret);
        return false;
    }
    ret = pam_authenticate(pamh, 0);
    if (ret == PAM_SUCCESS) {
        int acct_ret = pam_acct_mgmt(pamh, 0);
        if (acct_ret != PAM_SUCCESS) {
            const char* errStr = pam_strerror(pamh, acct_ret);
            tinexus::log::warn("[lock] pam_acct_mgmt failed for user '{}': {}", user, errStr);
            if (infraErrorOut) *infraErrorOut = QString::fromUtf8(errStr);
            ret = acct_ret;
        }
    } else {
        const char* errStr = pam_strerror(pamh, ret);
        tinexus::log::warn("[lock] pam_authenticate failed for user '{}': {} (callerUid={}, targetUid={})",
                           user, errStr,
                           static_cast<unsigned>(::getuid()), static_cast<unsigned>(pwdResult->pw_uid));
        if (infraErrorOut && ret != PAM_AUTH_ERR && ret != PAM_MAXTRIES) {
            *infraErrorOut = QStringLiteral("PAM error: %1").arg(QString::fromUtf8(errStr));
        }
    }
    pam_end(pamh, ret);
    tinexus::log::info("[lock] PAM authentication result for user '{}': {}", user, ret == PAM_SUCCESS ? "SUCCESS" : "FAIL");
    return ret == PAM_SUCCESS;
#else
    (void)password;
    tinexus::log::error("[lock] Built without PAM — authentication unavailable");
    if (infraErrorOut) *infraErrorOut = QStringLiteral("Authentication unavailable (built without PAM)");
    return false;
#endif
}

void LockBridge::authenticate(const QString& password) {
    if (m_isAuthenticating) return;

    m_isAuthenticating = true;
    m_actionError.clear();
    emit actionErrorChanged();
    emit authStateChanged();

    std::string pass = password.toStdString();
    const std::string authUser = m_username.toStdString();
    QString pamInfraErr;
    bool success = verifyPam(authUser, pass, &pamInfraErr);

    if (success && m_username != m_sessionUser) {
        m_isAuthenticating = false;
        emit authStateChanged();

        m_authFailed = false;
        m_actionError.clear();
        emit authFailedChanged();
        emit actionErrorChanged();

        // 1. If another active seat0 logind session already exists for target user, switch to it
        QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                              QStringLiteral("/org/freedesktop/login1"),
                              QStringLiteral("org.freedesktop.login1.Manager"),
                              QDBusConnection::systemBus());
        if (login1.isValid()) {
            QDBusMessage listRep = login1.call(QStringLiteral("ListSessions"));
            if (listRep.type() == QDBusMessage::ReplyMessage && !listRep.arguments().isEmpty()) {
                const QDBusArgument arg = listRep.arguments().at(0).value<QDBusArgument>();
                arg.beginArray();
                while (!arg.atEnd()) {
                    QString sid, user, seat, path;
                    uint uid = 0;
                    arg.beginStructure();
                    arg >> sid >> uid >> user >> seat >> path;
                    arg.endStructure();
                    if (user == m_username && seat == QStringLiteral("seat0") && !sid.isEmpty()) {
                        QDBusMessage actRep = login1.call(QStringLiteral("ActivateSession"), sid);
                        if (actRep.type() != QDBusMessage::ErrorMessage) {
                            arg.endArray();
                            if (!pass.empty()) ::explicit_bzero(pass.data(), pass.size());
                            return;
                        }
                    }
                }
                arg.endArray();
            }
        }

        // 2. Otherwise start a new privileged VT session for target user cleanly
        bool switched = false;
        QString switchErr;
        if (QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-switch-login"))) {
            QProcess switcher;
            switcher.start(QStringLiteral("/usr/bin/tinexus-switch-login"),
                           {QStringLiteral("--mode"), QStringLiteral("switch"),
                            QStringLiteral("--username"), m_username});
            if (switcher.waitForStarted(2000)) {
                QByteArray pwBytes = QByteArray(pass.data(), static_cast<qsizetype>(pass.size()));
                pwBytes.append('\n');
                switcher.write(pwBytes);
                switcher.closeWriteChannel();
                if (!pwBytes.isEmpty()) {
                    ::explicit_bzero(pwBytes.data(), static_cast<size_t>(pwBytes.size()));
                    pwBytes.clear();
                }
                if (switcher.waitForFinished(10000) &&
                    switcher.exitStatus() == QProcess::NormalExit &&
                    switcher.exitCode() == 0) {
                    switched = true;
                } else {
                    switchErr = QString::fromUtf8(switcher.readAllStandardError()).trimmed();
                }
            }
        }

        if (!pass.empty()) {
            ::explicit_bzero(pass.data(), pass.size());
        }

        if (!switched) {
            m_actionError = switchErr.isEmpty()
                ? QStringLiteral("Authenticated '%1', but no secondary VT session manager is available").arg(m_username)
                : switchErr;
            emit actionErrorChanged();
        }
        return;
    }

    if (!pass.empty()) {
        ::explicit_bzero(pass.data(), pass.size());
    }

    m_isAuthenticating = false;
    emit authStateChanged();

    if (success) {
        m_authFailed = false;
        m_actionError.clear();
        emit authFailedChanged();
        emit actionErrorChanged();
        emit unlockSuccess();
    } else if (!pamInfraErr.isEmpty()) {
        m_authFailed = false;
        m_actionError = pamInfraErr;
        emit authFailedChanged();
        emit actionErrorChanged();
    } else {
        m_actionError.clear();
        m_authFailed = true;
        emit actionErrorChanged();
        emit authFailedChanged();
    }
}

void LockBridge::resetAuthFailed() {
    if (m_authFailed) {
        m_authFailed = false;
        emit authFailedChanged();
    }
}

namespace {
bool invoke_logind_power(const QString& methodName, const QString& systemctlAction) {
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage reply = login1.call(methodName, true);
        if (reply.type() != QDBusMessage::ErrorMessage) {
            return true;
        }
        tinexus::log::warn("[lock] logind {} failed: {}",
                           methodName.toStdString(), reply.errorMessage().toStdString());
    }
    if (QFileInfo::exists(QStringLiteral("/bin/systemctl")) &&
        QProcess::startDetached(QStringLiteral("/bin/systemctl"), {systemctlAction})) {
        return true;
    }
    if (QProcess::startDetached(QStringLiteral("systemctl"), {systemctlAction})) {
        return true;
    }
    return QProcess::startDetached(QStringLiteral("sudo"),
                                   {QStringLiteral("-n"), QStringLiteral("/bin/systemctl"), systemctlAction});
}

QString resolve_current_session_id() {
    QString sid = qEnvironmentVariable("XDG_SESSION_ID").trimmed();
    if (!sid.isEmpty()) {
        return sid;
    }
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage reply = login1.call(QStringLiteral("GetSessionByPID"), static_cast<uint>(::getpid()));
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QString objPath = reply.arguments().at(0).value<QDBusObjectPath>().path();
            if (!objPath.isEmpty()) {
                QDBusInterface sessProps(QStringLiteral("org.freedesktop.login1"),
                                         objPath,
                                         QStringLiteral("org.freedesktop.DBus.Properties"),
                                         QDBusConnection::systemBus());
                QDBusMessage idRep = sessProps.call(QStringLiteral("Get"),
                                                    QStringLiteral("org.freedesktop.login1.Session"),
                                                    QStringLiteral("Id"));
                if (idRep.type() == QDBusMessage::ReplyMessage && !idRep.arguments().isEmpty()) {
                    sid = idRep.arguments().at(0).value<QDBusVariant>().variant().toString().trimmed();
                }
            }
        }
    }
    return sid;
}
} // namespace

void LockBridge::loadLocalUsers() {
    QVariantList users;
    bool seenCurrent = false;

    ::setpwent();
    while (struct passwd* pw = ::getpwent()) {
        if (!pw->pw_name || pw->pw_name[0] == '\0') continue;
        const QString uname = QString::fromUtf8(pw->pw_name);
        const bool isCurrent = (uname == m_sessionUser);
        const QString shell = pw->pw_shell ? QString::fromUtf8(pw->pw_shell) : QString();
        const bool nonLoginShell = shell.endsWith(QStringLiteral("/nologin")) ||
                                   shell.endsWith(QStringLiteral("/false"));
        if (!isCurrent) {
            if (pw->pw_uid < 1000 || uname == QStringLiteral("nobody") || nonLoginShell) {
                continue;
            }
        } else {
            seenCurrent = true;
        }
        QString disp = pw->pw_gecos ? QString::fromUtf8(pw->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed() : QString();
        if (disp.isEmpty()) {
            disp = uname;
        }
        QVariantMap row;
        row[QStringLiteral("username")] = uname;
        row[QStringLiteral("displayName")] = disp;
        row[QStringLiteral("uid")] = static_cast<uint>(pw->pw_uid);
        row[QStringLiteral("isCurrent")] = isCurrent;
        users.append(row);
    }
    ::endpwent();

    if (!seenCurrent && !m_sessionUser.isEmpty()) {
        QVariantMap curRow;
        curRow[QStringLiteral("username")] = m_sessionUser;
        curRow[QStringLiteral("displayName")] = m_sessionUser;
        curRow[QStringLiteral("uid")] = static_cast<uint>(::getuid());
        curRow[QStringLiteral("isCurrent")] = true;
        users.prepend(curRow);
    }

    std::sort(users.begin(), users.end(), [](const QVariant& a, const QVariant& b) {
        const auto ma = a.toMap();
        const auto mb = b.toMap();
        const bool ca = ma.value(QStringLiteral("isCurrent")).toBool();
        const bool cb = mb.value(QStringLiteral("isCurrent")).toBool();
        if (ca != cb) return ca;
        return ma.value(QStringLiteral("username")).toString().compare(
                   mb.value(QStringLiteral("username")).toString(), Qt::CaseInsensitive) < 0;
    });

    if (m_localUsers != users) {
        m_localUsers = users;
        emit localUsersChanged();
    }
}

void LockBridge::setSwitchUserMode(bool enabled) {
    if (m_switchUserMode != enabled) {
        m_switchUserMode = enabled;
        emit switchUserModeChanged();
    }
}

void LockBridge::selectLocalUser(const QString& username) {
    const QString trimmed = username.trimmed();
    if (!trimmed.isEmpty() && m_username != trimmed) {
        m_username = trimmed;
        emit activeUserChanged();
    }
    m_authFailed = false;
    m_actionError.clear();
    emit authFailedChanged();
    emit actionErrorChanged();
    setSwitchUserMode(false);
}

void LockBridge::cancelSwitchUser() {
    setSwitchUserMode(false);
}

void LockBridge::switchUser() {
    tinexus::log::info("[lock] Switch User requested from lock screen");
    m_actionError.clear();
    emit actionErrorChanged();

    // 1. LightDM / display-manager greeter switch if installed
    if (QFileInfo::exists(QStringLiteral("/usr/bin/dm-tool")) &&
        QProcess::startDetached(QStringLiteral("/usr/bin/dm-tool"), {QStringLiteral("switch-to-greeter")})) {
        return;
    }

    const QString curSessionId = resolve_current_session_id();

    // 2. If another active (non-closing) session exists on seat0, switch to it via logind / loginctl
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage listRep = login1.call(QStringLiteral("ListSessions"));
        if (listRep.type() == QDBusMessage::ReplyMessage && !listRep.arguments().isEmpty()) {
            const QDBusArgument arg = listRep.arguments().at(0).value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                QString sid, user, seat, path;
                uint uid = 0;
                arg.beginStructure();
                arg >> sid >> uid >> user >> seat >> path;
                arg.endStructure();
                if (!sid.isEmpty() && sid != curSessionId && seat == QStringLiteral("seat0")) {
                    bool isClosing = false;
                    if (!path.isEmpty()) {
                        QDBusInterface sProps(QStringLiteral("org.freedesktop.login1"),
                                              path,
                                              QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QDBusConnection::systemBus());
                        QDBusMessage stRep = sProps.call(QStringLiteral("Get"),
                                                         QStringLiteral("org.freedesktop.login1.Session"),
                                                         QStringLiteral("State"));
                        if (stRep.type() == QDBusMessage::ReplyMessage && !stRep.arguments().isEmpty()) {
                            const QString st = stRep.arguments().at(0).value<QDBusVariant>().variant().toString();
                            if (st == QStringLiteral("closing")) {
                                isClosing = true;
                            }
                        }
                    }
                    if (isClosing) continue;
                    QDBusMessage actRep = login1.call(QStringLiteral("ActivateSession"), sid);
                    if (actRep.type() != QDBusMessage::ErrorMessage) {
                        arg.endArray();
                        return;
                    }
                    if (QFileInfo::exists(QStringLiteral("/usr/bin/loginctl")) &&
                        QProcess::startDetached(QStringLiteral("/usr/bin/loginctl"), {QStringLiteral("activate"), sid})) {
                        arg.endArray();
                        return;
                    }
                }
            }
            arg.endArray();
        }
    }

    // 3. No external greeter/session active: open crash-free inline Account Switcher inside LockWindow
    // (Never terminate the active compositor session!)
    loadLocalUsers();
    setSwitchUserMode(true);
}

void LockBridge::reboot() {
    tinexus::log::info("[lock] Reboot requested from lock screen");
    m_actionError.clear();
    emit actionErrorChanged();
    if (!invoke_logind_power(QStringLiteral("Reboot"), QStringLiteral("reboot"))) {
        m_actionError = QStringLiteral("Unable to trigger system reboot");
        emit actionErrorChanged();
    }
}

void LockBridge::powerOff() {
    tinexus::log::info("[lock] Shut Down requested from lock screen");
    m_actionError.clear();
    emit actionErrorChanged();
    if (!invoke_logind_power(QStringLiteral("PowerOff"), QStringLiteral("poweroff"))) {
        m_actionError = QStringLiteral("Unable to trigger system power off");
        emit actionErrorChanged();
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// D-Bus Live Wallpaper Sync (io.tinexus.shell.Wallpaper)
// ─────────────────────────────────────────────────────────────────────────────

void LockBridge::setupDBus() {
    // 1. Initial wallpaper check from runtime files if not already resolved from appearance settings
    if (m_wallpaperPath.isEmpty()) {
        const QString runtimeFiles[] = {
            QStringLiteral("/run/user/%1/tinexus/current_wallpaper").arg(::getuid()),
            QStringLiteral("/tmp/current_wallpaper")
        };
        for (const auto& rf : runtimeFiles) {
            QFile f(rf);
            if (f.exists() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString p = QString::fromUtf8(f.readLine()).trimmed();
                if (!p.isEmpty() && QFileInfo::exists(p)) {
                    m_wallpaperPath = p;
                    log::info("[lock] Initial wallpaper from runtime file: '{}'", p.toStdString());
                    break;
                }
            }
        }
    }

    // 2. Connect to Wallpaper signal WallpaperChanged (instant D-Bus subscription)
    bool ok = QDBusConnection::sessionBus().connect(
        tinexus::common::dbus::qservice::Wallpaper(),
        tinexus::common::dbus::qpath::Wallpaper(),
        tinexus::common::dbus::qinterface::Wallpaper(),
        QStringLiteral("WallpaperChanged"),
        this,
        SLOT(onWallpaperChanged(QString, uchar, bool))
    );

    // Also wildcard subscription across any service path
    QDBusConnection::sessionBus().connect(
        QString(),
        QString(),
        tinexus::common::dbus::qinterface::Wallpaper(),
        QStringLiteral("WallpaperChanged"),
        this,
        SLOT(onWallpaperChanged(QString, uchar, bool))
    );

    // Also connect to legacy Wallpaper interface for backward compatibility
    QDBusConnection::sessionBus().connect(
        QString(),
        QString(),
        tinexus::common::dbus::qinterface::legacy::Wallpaper(),
        QStringLiteral("WallpaperChanged"),
        this,
        SLOT(onWallpaperChanged(QString, uchar, bool))
    );

    QDBusConnection::sessionBus().connect(
        QString(),
        tinexus::common::dbus::qpath::Settings(),
        tinexus::common::dbus::qinterface::Settings(),
        QStringLiteral("ThemeChanged"),
        this,
        SLOT(reloadAppearance())
    );
    QDBusConnection::sessionBus().connect(
        QString(),
        tinexus::common::dbus::qpath::Settings(),
        tinexus::common::dbus::qinterface::Settings(),
        QStringLiteral("ConfigChanged"),
        this,
        SLOT(reloadAppearance())
    );
    QDBusConnection::sessionBus().connect(
        QString(),
        tinexus::common::dbus::qpath::legacy::Settings(),
        tinexus::common::dbus::qinterface::legacy::Settings(),
        QStringLiteral("ThemeChanged"),
        this,
        SLOT(reloadAppearance())
    );

    log::info("[lock] D-Bus WallpaperChanged subscription registered (connected={})", ok);

    // 3. Query GetStatus asynchronously if wallpaper path not yet known
    if (QDBusConnection::sessionBus().isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            tinexus::common::dbus::qservice::Wallpaper(),
            tinexus::common::dbus::qpath::Wallpaper(),
            tinexus::common::dbus::qinterface::Wallpaper(),
            QStringLiteral("GetStatus")
        );
        QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(msg);
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
            w->deleteLater();
            QDBusPendingReply<QString, uchar, bool, ushort, ushort, uint> reply = *w;
            if (!reply.isError()) {
                QString path = reply.argumentAt<0>();
                if (!path.isEmpty() && m_wallpaperPath.isEmpty()) {
                    onWallpaperChanged(path, 0, false);
                }
            }
        });
    }
}

void LockBridge::onWallpaperChanged(const QString& path, uchar mode, bool isDynamic) {
    Q_UNUSED(mode);
    Q_UNUSED(isDynamic);
    onWallpaperPathReceived(path);
}

void LockBridge::onWallpaperPathReceived(const QString& path) {
    if (path.isEmpty() || path == m_wallpaperPath) return;
    m_wallpaperPath = path;
    emit wallpaperPathChanged();
    log::info("[lock] Wallpaper path updated via D-Bus to '{}'", path.toStdString());
}

void LockBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    if (m_darkMode != st.dark_mode || m_accentColor != nextAccent ||
        m_accentIndex != st.accent_index || m_accentBtnText != nextBtnText) {
        m_darkMode = st.dark_mode;
        m_accentColor = nextAccent;
        m_accentIndex = st.accent_index;
        m_accentBtnText = nextBtnText;
        emit appearanceChanged();
    }
    if (!st.wallpaper_path.empty()) {
        const QString resolvedWall = QString::fromStdString(st.wallpaper_path);
        if (QFileInfo::exists(resolvedWall)) {
            onWallpaperPathReceived(resolvedWall);
        }
    }
}

} // namespace tinexus::lock

#include "moc_LockBridge.cpp"
