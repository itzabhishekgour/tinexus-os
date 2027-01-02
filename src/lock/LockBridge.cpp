// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LockBridge.cpp — Qt6 Bridge for tinexus-lock
//   • PAM authentication (existing)
//   • D-Bus subscriber for live wallpaper sync (io.tinexus.shell.Wallpaper)
// ============================================================================
#include "LockBridge.hpp"
#include "GreetdClient.h"
#include <common/AppearanceUtils.hpp>
#include <common/RuntimePaths.hpp>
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
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtNetwork/QLocalSocket>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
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

static int64_t steadyNowMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

namespace tinexus::lock {

LockBridge::LockBridge(QObject* parent)
    : QObject(parent)
{
    m_greeterMode = GreetdClient::isAvailable();
    if (m_greeterMode) {
        m_greetd = std::make_unique<GreetdClient>(this);
        connect(m_greetd.get(), &GreetdClient::authMessageRequested,
                this, &LockBridge::onGreetdAuthMessage);
        connect(m_greetd.get(), &GreetdClient::authSucceeded,
                this, &LockBridge::onGreetdAuthSucceeded);
        connect(m_greetd.get(), &GreetdClient::sessionStarted,
                this, &LockBridge::onGreetdSessionStarted);
        connect(m_greetd.get(), &GreetdClient::greetdError,
                this, &LockBridge::onGreetdError);
        m_greetd->connectToDaemon(1000);

        m_sessionUser.clear();
        loadLocalUsers();
        QString defaultUser = QStringLiteral("tinexus");
        bool hasDefault = false;
        for (const QVariant& v : m_localUsers) {
            const QString u = v.toMap().value(QStringLiteral("username")).toString();
            if (u == defaultUser) {
                hasDefault = true;
                break;
            }
        }
        if (!hasDefault && !m_localUsers.isEmpty()) {
            defaultUser = m_localUsers.first().toMap().value(QStringLiteral("username")).toString();
        }
        m_username = defaultUser;
    } else {
        if (struct passwd* pw = ::getpwuid(::getuid()); pw && pw->pw_name && pw->pw_name[0] != '\0') {
            m_sessionUser = QString::fromUtf8(pw->pw_name);
        } else {
            const char* u = getenv("USER");
            if (!u) u = getenv("LOGNAME");
            m_sessionUser = u ? QString::fromUtf8(u) : QStringLiteral("tinexus");
        }
        m_username = m_sessionUser;
        loadLocalUsers();
    }

    updateClock();
    connect(&m_clockTimer, &QTimer::timeout, this, &LockBridge::updateClock);
    m_clockTimer.start(1000);
    connect(&m_lockoutTimer, &QTimer::timeout, this, &LockBridge::refreshLockoutCountdown);

    reloadAppearance();
    QTimer::singleShot(500, this, &LockBridge::refreshCompositorBlurState);
    QTimer::singleShot(2000, this, &LockBridge::refreshCompositorBlurState);

    m_lockKeyRetryTimer.setSingleShot(true);
    m_lockKeyRetryTimer.setInterval(1000);
    connect(&m_lockKeyRetryTimer, &QTimer::timeout, this, &LockBridge::connectLockKeySocket);
    if (!m_greeterMode) {
        m_attemptLimiter.configure_persistence(
            AttemptLimiter::default_state_path(),
            AttemptLimiter::read_boot_id());
        const int64_t nowMs = steadyNowMs();
        if (m_attemptLimiter.load_state(nowMs) && m_attemptLimiter.is_blocked(nowMs)) {
            m_lockoutTimer.start(250);
            refreshLockoutCountdown();
        }
        connectLockKeySocket();
    }

    // Subscribe to D-Bus io.tinexus.shell.Wallpaper for instantaneous wallpaper updates
    setupDBus();
}

LockBridge::~LockBridge() {
    wipePendingSecret();
}

void LockBridge::wipePendingSecret() {
    if (!m_pendingGreetdSecret.isEmpty()) {
        ::explicit_bzero(m_pendingGreetdSecret.data(),
                         static_cast<size_t>(m_pendingGreetdSecret.size()) * sizeof(QChar));
        m_pendingGreetdSecret.clear();
    }
    m_hasPendingGreetdSecret = false;
}

void LockBridge::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    const QString newTime = now.toString(m_clock24h ? QStringLiteral("HH:mm") : QStringLiteral("h:mm AP"));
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

    // Lock screen mode only verifies the owning session UID directly (no setuid helper);
    // switching accounts delegates to the Display Manager greeter on its VT.
    if (::geteuid() != 0 && pwdResult->pw_uid != ::getuid()) {
        tinexus::log::warn("[lock] Cross-user unlock rejected for '{}' (uid={}, caller uid={}); use Display Manager greeter",
                           user, static_cast<unsigned>(pwdResult->pw_uid), static_cast<unsigned>(::getuid()));
        if (infraErrorOut) {
            *infraErrorOut = QStringLiteral("Cross-user authentication requires switching via the login greeter");
        }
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

struct LogindSeat0Sessions {
    QString targetUserSessionId;
    QString greeterSessionId;
    QString otherUserSessionId;
};

LogindSeat0Sessions query_seat0_sessions(const QString& targetUser, const QString& curSessionId) {
    LogindSeat0Sessions out;
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (!login1.isValid()) {
        return out;
    }
    QDBusMessage listRep = login1.call(QStringLiteral("ListSessions"));
    if (listRep.type() != QDBusMessage::ReplyMessage || listRep.arguments().isEmpty()) {
        return out;
    }

    const QDBusArgument arg = listRep.arguments().at(0).value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        QString sid, user, seat, path;
        uint uid = 0;
        arg.beginStructure();
        arg >> sid >> uid >> user >> seat >> path;
        arg.endStructure();
        if (sid.isEmpty() || seat != QLatin1String("seat0")) {
            continue;
        }

        QString sessClass;
        QString sessState;
        if (!path.isEmpty()) {
            QDBusInterface sProps(QStringLiteral("org.freedesktop.login1"),
                                  path,
                                  QStringLiteral("org.freedesktop.DBus.Properties"),
                                  QDBusConnection::systemBus());
            const QDBusMessage stRep = sProps.call(QStringLiteral("Get"),
                                                   QStringLiteral("org.freedesktop.login1.Session"),
                                                   QStringLiteral("State"));
            if (stRep.type() == QDBusMessage::ReplyMessage && !stRep.arguments().isEmpty()) {
                sessState = stRep.arguments().at(0).value<QDBusVariant>().variant().toString();
            }
            const QDBusMessage clRep = sProps.call(QStringLiteral("Get"),
                                                   QStringLiteral("org.freedesktop.login1.Session"),
                                                   QStringLiteral("Class"));
            if (clRep.type() == QDBusMessage::ReplyMessage && !clRep.arguments().isEmpty()) {
                sessClass = clRep.arguments().at(0).value<QDBusVariant>().variant().toString();
            }
        }
        if (sessState == QLatin1String("closing")) {
            continue;
        }
        if (sessClass == QLatin1String("greeter")) {
            if (out.greeterSessionId.isEmpty()) {
                out.greeterSessionId = sid;
            }
            continue;
        }
        if (sid != curSessionId) {
            if (out.otherUserSessionId.isEmpty()) {
                out.otherUserSessionId = sid;
            }
            if (!targetUser.isEmpty() && user == targetUser && out.targetUserSessionId.isEmpty()) {
                out.targetUserSessionId = sid;
            }
        }
    }
    arg.endArray();
    return out;
}

bool activate_logind_session(const QString& sid) {
    if (sid.isEmpty()) {
        return false;
    }
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        const QDBusMessage actRep = login1.call(QStringLiteral("ActivateSession"), sid);
        if (actRep.type() != QDBusMessage::ErrorMessage) {
            return true;
        }
        tinexus::log::warn("[lock] ActivateSession({}) D-Bus failed: {}",
                           sid.toStdString(), actRep.errorMessage().toStdString());
    }
    if (QFileInfo::exists(QStringLiteral("/usr/bin/loginctl")) &&
        QProcess::startDetached(QStringLiteral("/usr/bin/loginctl"), {QStringLiteral("activate"), sid})) {
        return true;
    }
    return false;
}

bool switch_to_display_manager_greeter() {
    QString seatPath = qEnvironmentVariable("XDG_SEAT_PATH").trimmed();
    if (seatPath.isEmpty()) {
        seatPath = QStringLiteral("/org/freedesktop/DisplayManager/Seat0");
    }
    QDBusInterface dmSeat(QStringLiteral("org.freedesktop.DisplayManager"),
                          seatPath,
                          QStringLiteral("org.freedesktop.DisplayManager.Seat"),
                          QDBusConnection::systemBus());
    if (!dmSeat.isValid()) {
        return false;
    }
    const QDBusMessage rep = dmSeat.call(QStringLiteral("SwitchToGreeter"));
    if (rep.type() == QDBusMessage::ErrorMessage) {
        tinexus::log::warn("[lock] SwitchToGreeter({}) failed: {}",
                           seatPath.toStdString(), rep.errorMessage().toStdString());
        return false;
    }
    return true;
}
} // namespace

void LockBridge::refreshLockoutCountdown() {
    if (m_greeterMode) {
        if (m_lockoutTimer.isActive()) m_lockoutTimer.stop();
        if (m_remainingLockoutSeconds != 0) {
            m_remainingLockoutSeconds = 0;
            emit remainingLockoutSecondsChanged();
        }
        return;
    }

    const int rem = m_attemptLimiter.remaining_seconds(steadyNowMs());
    if (rem <= 0) {
        if (m_lockoutTimer.isActive()) {
            m_lockoutTimer.stop();
        }
        const bool wasBlocked = (m_remainingLockoutSeconds != 0);
        if (wasBlocked) {
            m_remainingLockoutSeconds = 0;
            emit remainingLockoutSecondsChanged();
        }
        if (wasBlocked && !m_actionError.isEmpty()) {
            m_actionError.clear();
            emit actionErrorChanged();
        }
        if (wasBlocked && m_authFailed) {
            m_authFailed = false;
            emit authFailedChanged();
        }
        return;
    }

    const QString msg = QStringLiteral("Too many failed attempts. Try again in %1 s.").arg(rem);
    const bool secChanged = (m_remainingLockoutSeconds != rem);
    const bool msgChanged = (m_actionError != msg);
    m_remainingLockoutSeconds = rem;
    m_actionError = msg;
    if (secChanged) emit remainingLockoutSecondsChanged();
    if (msgChanged) emit actionErrorChanged();
}

void LockBridge::authenticate(const QString& password) {
    if (m_isAuthenticating) return;

    if (!m_greeterMode) {
        const int64_t nowMs = steadyNowMs();
        if (!m_attemptLimiter.can_attempt(nowMs)) {
            if (!m_lockoutTimer.isActive()) {
                m_lockoutTimer.start(250);
            }
            refreshLockoutCountdown();
            return;
        }
    }

    m_isAuthenticating = true;
    m_actionError.clear();
    m_authFailed = false;
    emit actionErrorChanged();
    emit authFailedChanged();
    emit authStateChanged();

    if (m_greeterMode && m_greetd) {
        if (m_awaitingGreetdPrompt) {
            m_awaitingGreetdPrompt = false;
            if (!m_promptMessage.isEmpty() || m_promptIsVisible) {
                m_promptMessage.clear();
                m_promptIsVisible = false;
                emit promptMessageChanged();
            }
            if (!m_greetd->postAuthMessageResponse(password, false)) {
                m_isAuthenticating = false;
                emit authStateChanged();
            }
            return;
        }

        m_greetd->cancelSession();
        wipePendingSecret();
        m_pendingGreetdSecret = password;
        m_hasPendingGreetdSecret = true;
        if (!m_greetd->createSession(m_username)) {
            wipePendingSecret();
            m_isAuthenticating = false;
            emit authStateChanged();
        }
        return;
    }

    std::string pass = password.toStdString();
    const std::string authUser = m_username.toStdString();
    QString pamInfraErr;
    bool success = verifyPam(authUser, pass, &pamInfraErr);
    if (!pass.empty()) {
        ::explicit_bzero(pass.data(), pass.size());
    }

    m_isAuthenticating = false;
    emit authStateChanged();

    if (success) {
        m_attemptLimiter.record_success();
        if (m_lockoutTimer.isActive()) {
            m_lockoutTimer.stop();
        }
        if (m_remainingLockoutSeconds != 0) {
            m_remainingLockoutSeconds = 0;
            emit remainingLockoutSecondsChanged();
        }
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
        const int64_t delayMs = m_attemptLimiter.record_failure(steadyNowMs());
        m_authFailed = true;
        if (delayMs > 0) {
            m_lockoutTimer.start(250);
            refreshLockoutCountdown();
        } else {
            m_actionError.clear();
            emit actionErrorChanged();
        }
        emit authFailedChanged();
    }
}

void LockBridge::onGreetdAuthMessage(int authMessageType, const QString& prompt) {
    if (!m_greetd) return;
    const auto msgType = static_cast<GreetdClient::AuthMessageType>(authMessageType);

    if ((msgType == GreetdClient::AuthMessageType::Secret ||
         msgType == GreetdClient::AuthMessageType::Visible) &&
        m_hasPendingGreetdSecret) {
        const QString secretCopy = m_pendingGreetdSecret;
        wipePendingSecret();
        if (!m_greetd->postAuthMessageResponse(secretCopy, false)) {
            m_isAuthenticating = false;
            emit authStateChanged();
        }
        return;
    }

    if (msgType == GreetdClient::AuthMessageType::Info) {
        m_promptMessage = prompt;
        m_promptIsVisible = false;
        emit promptMessageChanged();
        m_greetd->postAuthMessageResponse(QString(), true);
        return;
    }
    if (msgType == GreetdClient::AuthMessageType::Error) {
        m_actionError = prompt;
        emit actionErrorChanged();
        m_greetd->postAuthMessageResponse(QString(), true);
        return;
    }

    // Secondary/interactive prompt requested
    m_isAuthenticating = false;
    m_awaitingGreetdPrompt = true;
    m_promptMessage = prompt;
    m_promptIsVisible = (msgType == GreetdClient::AuthMessageType::Visible);
    emit promptMessageChanged();
    emit authStateChanged();
}

void LockBridge::onGreetdAuthSucceeded() {
    wipePendingSecret();
    m_awaitingGreetdPrompt = false;
    if (!m_promptMessage.isEmpty() || m_promptIsVisible) {
        m_promptMessage.clear();
        m_promptIsVisible = false;
        emit promptMessageChanged();
    }
    if (!m_greetd) return;

    const QStringList cmd = {QStringLiteral("/usr/bin/tinexus-session-start")};
    const QStringList env = {
        QStringLiteral("TINEXUS_GREETD_AUTHENTICATED=1"),
        QStringLiteral("XDG_CURRENT_DESKTOP=Tinexus:wlroots"),
        QStringLiteral("XDG_SESSION_TYPE=wayland")
    };
    if (!m_greetd->startSession(cmd, env)) {
        m_isAuthenticating = false;
        emit authStateChanged();
    }
}

void LockBridge::onGreetdSessionStarted() {
    wipePendingSecret();
    m_isAuthenticating = false;
    m_authFailed = false;
    m_actionError.clear();
    emit authStateChanged();
    emit authFailedChanged();
    emit actionErrorChanged();
    emit unlockSuccess();
}

void LockBridge::onGreetdError(const QString& errorType, const QString& description) {
    wipePendingSecret();
    m_awaitingGreetdPrompt = false;
    if (!m_promptMessage.isEmpty() || m_promptIsVisible) {
        m_promptMessage.clear();
        m_promptIsVisible = false;
        emit promptMessageChanged();
    }
    m_isAuthenticating = false;
    emit authStateChanged();

    if (errorType == QLatin1String("auth_error")) {
        m_actionError.clear();
        m_authFailed = true;
        emit actionErrorChanged();
        emit authFailedChanged();
    } else {
        m_authFailed = false;
        m_actionError = description.isEmpty() ? QStringLiteral("Authentication error") : description;
        emit authFailedChanged();
        emit actionErrorChanged();
    }
}

void LockBridge::resetAuthFailed() {
    if (m_authFailed) {
        m_authFailed = false;
        emit authFailedChanged();
    }
}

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
    if (!m_greeterMode) {
        return;
    }
    const QString trimmed = username.trimmed();
    if (!trimmed.isEmpty() && m_username != trimmed) {
        m_username = trimmed;
        emit activeUserChanged();
    }
    if (m_greeterMode && m_greetd) {
        m_greetd->cancelSession();
        wipePendingSecret();
        m_awaitingGreetdPrompt = false;
        if (!m_promptMessage.isEmpty() || m_promptIsVisible) {
            m_promptMessage.clear();
            m_promptIsVisible = false;
            emit promptMessageChanged();
        }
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

    if (!m_greeterMode) {
        switchToGreeter();
        return;
    }

    loadLocalUsers();
    setSwitchUserMode(true);
}

void LockBridge::switchToGreeter() {
    tinexus::log::info("[lock] Direct SwitchToGreeter requested");
    m_actionError.clear();
    emit actionErrorChanged();

    const LogindSeat0Sessions snap = query_seat0_sessions(QString(), resolve_current_session_id());
    if (activate_logind_session(snap.greeterSessionId)) {
        setSwitchUserMode(false);
        return;
    }
    if (switch_to_display_manager_greeter()) {
        setSwitchUserMode(false);
        return;
    }
    m_actionError = QStringLiteral("Unable to reach Display Manager greeter");
    emit actionErrorChanged();
}

void LockBridge::logOut() {
    tinexus::log::info("[lock] Log Out requested from lock screen");
    m_actionError.clear();
    emit actionErrorChanged();
    if (!QProcess::startDetached(QStringLiteral("/usr/bin/tinexus-session"),
                                 {QStringLiteral("logout")})) {
        const QString sid = resolve_current_session_id();
        if (sid.isEmpty() || !QProcess::startDetached(QStringLiteral("/usr/bin/loginctl"),
                                                      {QStringLiteral("terminate-session"), sid})) {
            m_actionError = QStringLiteral("Unable to terminate session cleanly");
            emit actionErrorChanged();
        }
    }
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
        const std::string runtimeFile = tinexus::common::RuntimePaths::get_runtime_dir() + "/current_wallpaper";
        struct stat st {};
        if (::lstat(runtimeFile.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid()) {
            QFile f(QString::fromStdString(runtimeFile));
            if (f.exists() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString p = QString::fromUtf8(f.readLine()).trimmed();
                if (!p.isEmpty() && QFileInfo::exists(p)) {
                    m_wallpaperPath = p;
                    log::info("[lock] Initial wallpaper from runtime file: '{}'", p.toStdString());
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

void LockBridge::refreshCompositorBlurState() {
    bool nextBlur = false;
    const std::string blurPath = tinexus::common::RuntimePaths::get_compositor_blur_state_path();
    QFile blurFile(QString::fromStdString(blurPath));
    if (blurFile.open(QIODevice::ReadOnly)) {
        const QByteArray val = blurFile.readAll().trimmed();
        nextBlur = (val == "1");
    }
    if (m_compositorBlurActive != nextBlur) {
        m_compositorBlurActive = nextBlur;
        emit compositorBlurActiveChanged();
    }
}

bool LockBridge::jellyFrameTraceEnabled() const {
    return qEnvironmentVariableIntValue("TINEXUS_JELLY_FRAME_TRACE") == 1;
}

void LockBridge::reloadAppearance() {
    refreshCompositorBlurState();
    bool nextClock24h = m_clock24h;
    {
        const char* xdg = std::getenv("XDG_CONFIG_HOME");
        const char* home = std::getenv("HOME");
        const std::string cfg = (xdg && *xdg)
            ? (std::string(xdg) + "/tinexus/settings.toml")
            : (std::string(home && *home ? home : "/root") + "/.config/tinexus/settings.toml");
        std::ifstream in(cfg);
        std::string line;
        while (in.is_open() && std::getline(in, line)) {
            if (line.rfind("clock_24h", 0) == 0) {
                auto eq = line.find('=');
                if (eq != std::string::npos) {
                    nextClock24h = (line.find("true", eq + 1) != std::string::npos ||
                                    line.find("1", eq + 1) != std::string::npos);
                }
            }
        }
    }
    if (m_clock24h != nextClock24h) {
        m_clock24h = nextClock24h;
        updateClock();
    }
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

bool LockBridge::sendCompositorUnlockRequest(const QString& sockPath,
                                             int timeoutMs,
                                             QString* errOut) {
    if (errOut) errOut->clear();
    if (sockPath.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("Compositor lock-ctl socket path is empty");
        return false;
    }

    QLocalSocket sock;
    QElapsedTimer timer;
    timer.start();
    sock.connectToServer(sockPath);
    if (!sock.waitForConnected(qMax(1, timeoutMs))) {
        if (errOut) {
            *errOut = QStringLiteral("Unable to contact compositor lock-ctl socket: %1")
                          .arg(sock.errorString());
        }
        return false;
    }

    const QByteArray payload = QByteArrayLiteral("unlock\n");
    if (sock.write(payload) != payload.size()) {
        if (errOut) *errOut = QStringLiteral("Failed to write unlock request to compositor");
        return false;
    }
    const int writeRem = qMax(50, timeoutMs - static_cast<int>(timer.elapsed()));
    if (sock.bytesToWrite() > 0 && !sock.waitForBytesWritten(writeRem)) {
        if (errOut) *errOut = QStringLiteral("Timed out sending unlock request to compositor");
        return false;
    }

    QByteArray response;
    while (response.indexOf('\n') < 0) {
        const int remaining = timeoutMs - static_cast<int>(timer.elapsed());
        if (remaining <= 0) {
            break;
        }
        if (sock.bytesAvailable() <= 0 && !sock.waitForReadyRead(remaining)) {
            break;
        }
        response.append(sock.readAll());
        if (response.size() > 128) {
            break;
        }
    }

    const qsizetype nlIdx = response.indexOf('\n');
    const QByteArray firstLine = (nlIdx >= 0) ? response.left(nlIdx).trimmed() : response.trimmed();
    if (nlIdx >= 0 && firstLine == QByteArrayLiteral("ok")) {
        return true;
    }

    if (errOut) {
        *errOut = firstLine.isEmpty()
            ? QStringLiteral("Timed out waiting for compositor unlock confirmation")
            : QStringLiteral("Compositor rejected unlock: %1").arg(QString::fromUtf8(firstLine));
    }
    return false;
}

void LockBridge::connectLockKeySocket() {
    if (m_greeterMode) return;
    const QString sockPath = QString::fromStdString(
        tinexus::common::RuntimePaths::get_runtime_dir() + "/lock-ctl.sock");
    if (!m_lockKeySock) {
        m_lockKeySock = new QLocalSocket(this);
        connect(m_lockKeySock, &QLocalSocket::connected, this, [this]() {
            m_lockKeyBuf.clear();
            m_lockKeySock->write("subscribe_keys\n");
            m_lockKeySock->flush();
        });
        connect(m_lockKeySock, &QLocalSocket::readyRead, this, [this]() {
            m_lockKeyBuf.append(m_lockKeySock->readAll());
            for (;;) {
                const qsizetype nl = m_lockKeyBuf.indexOf('\n');
                if (nl < 0) break;
                const QByteArray line = m_lockKeyBuf.left(nl).trimmed();
                m_lockKeyBuf.remove(0, nl + 1);
                if (line.startsWith("keys ")) {
                    const QList<QByteArray> parts = line.split(' ');
                    if (parts.size() >= 4) {
                        const bool nextCaps = (parts[1] == "1");
                        const bool nextNum  = (parts[2] == "1");
                        const bool nextNp   = (parts[3] == "1");
                        if (nextCaps != m_capsLockOn || nextNum != m_numLockOn || nextNp != m_hasNumpad) {
                            m_capsLockOn = nextCaps;
                            m_numLockOn = nextNum;
                            m_hasNumpad = nextNp;
                            emit lockKeyStateChanged();
                        }
                    }
                }
            }
        });
        connect(m_lockKeySock, &QLocalSocket::disconnected, this, [this]() {
            if (!m_lockKeyRetryTimer.isActive()) m_lockKeyRetryTimer.start();
        });
        connect(m_lockKeySock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
            if (!m_lockKeyRetryTimer.isActive()) m_lockKeyRetryTimer.start();
        });
    }
    if (m_lockKeySock->state() == QLocalSocket::UnconnectedState) {
        m_lockKeySock->connectToServer(sockPath);
    }
}

void LockBridge::reportUnlockDenied(const QString& reason) {
    m_isAuthenticating = false;
    m_authFailed = false;
    m_actionError = reason.isEmpty()
        ? QStringLiteral("Compositor unlock confirmation failed; session remains locked.")
        : reason;
    emit authStateChanged();
    emit authFailedChanged();
    emit actionErrorChanged();
}

} // namespace tinexus::lock

#include "moc_LockBridge.cpp"
