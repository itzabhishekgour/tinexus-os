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

#include <cstdlib>
#include <pwd.h>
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
        m_username = QString::fromUtf8(pw->pw_name);
    } else {
        const char* u = getenv("USER");
        if (!u) u = getenv("LOGNAME");
        m_username = u ? QString::fromUtf8(u) : QStringLiteral("tinexus");
    }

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

bool LockBridge::verifyPam(const std::string& password) {
#if TINEXUS_LOCK_HAS_PAM
    const char* user = nullptr;
    if (struct passwd* pw = ::getpwuid(::getuid()); pw && pw->pw_name && pw->pw_name[0] != '\0') {
        user = pw->pw_name;
    }
    if (!user) user = getenv("USER");
    if (!user) user = getenv("LOGNAME");
    if (!user) user = "tinexus";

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
        tinexus::log::error("[lock] pam_start failed: {}", pamh ? pam_strerror(pamh, ret) : "unknown");
        if (pamh) pam_end(pamh, ret);
        return false;
    }
    ret = pam_authenticate(pamh, 0);
    if (ret == PAM_SUCCESS) {
        int acct_ret = pam_acct_mgmt(pamh, 0);
        if (acct_ret != PAM_SUCCESS) {
            tinexus::log::warn("[lock] pam_acct_mgmt failed for user '{}': {}", user, pam_strerror(pamh, acct_ret));
            ret = acct_ret;
        }
    }
    pam_end(pamh, ret);
    tinexus::log::info("[lock] PAM authentication result for user '{}': {}", user, ret == PAM_SUCCESS ? "SUCCESS" : "FAIL");
    return ret == PAM_SUCCESS;
#else
    (void)password;
    tinexus::log::error("[lock] Built without PAM — authentication unavailable");
    return false;
#endif
}

void LockBridge::authenticate(const QString& password) {
    if (m_isAuthenticating) return;

    m_isAuthenticating = true;
    emit authStateChanged();

    std::string pass = password.toStdString();
    bool success = verifyPam(pass);
    if (!pass.empty()) {
        ::explicit_bzero(pass.data(), pass.size());
    }

    m_isAuthenticating = false;
    emit authStateChanged();

    if (success) {
        m_authFailed = false;
        emit authFailedChanged();
        emit unlockSuccess();
    } else {
        m_authFailed = true;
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

    // 2. If another active session exists on seat0, activate it via logind / loginctl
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
                    QDBusMessage actRep = login1.call(QStringLiteral("ActivateSession"), sid);
                    if (actRep.type() != QDBusMessage::ErrorMessage) {
                        return;
                    }
                    if (QFileInfo::exists(QStringLiteral("/usr/bin/loginctl")) &&
                        QProcess::startDetached(QStringLiteral("/usr/bin/loginctl"), {QStringLiteral("activate"), sid})) {
                        return;
                    }
                }
            }
            arg.endArray();
        }
    }

    // 3. Terminate the current session cleanly so logind / session target restarts login cleanly
    if (!curSessionId.isEmpty()) {
        if (login1.isValid()) {
            QDBusMessage termRep = login1.call(QStringLiteral("TerminateSession"), curSessionId);
            if (termRep.type() != QDBusMessage::ErrorMessage) {
                return;
            }
        }
        if (QFileInfo::exists(QStringLiteral("/usr/bin/loginctl")) &&
            QProcess::startDetached(QStringLiteral("/usr/bin/loginctl"),
                                    {QStringLiteral("terminate-session"), curSessionId})) {
            return;
        }
    }

    m_actionError = QStringLiteral("No display greeter or switchable session available");
    emit actionErrorChanged();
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
