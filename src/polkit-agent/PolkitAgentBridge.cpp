// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitAgentBridge.hpp"
#include "PolkitCallerVerifier.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/logger.hpp>
#include <polkitqt1-subject.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QMap>
#include <QtDBus/QDBusConnection>
#include <QtQuick/QQuickWindow>
#include <systemd/sd-login.h>
#include <pwd.h>
#include <unistd.h>
#include <cstdlib>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

namespace tinexus::polkit {

TinexusPolkitListener::TinexusPolkitListener(PolkitAgentBridge* bridge, QObject* parent)
    : PolkitQt1::Agent::Listener(parent)
    , m_bridge(bridge) {}

void TinexusPolkitListener::initiateAuthentication(const QString& actionId,
                                                   const QString& message,
                                                   const QString& iconName,
                                                   const PolkitQt1::Details& details,
                                                   const QString& cookie,
                                                   const PolkitQt1::Identity::List& identities,
                                                   PolkitQt1::Agent::AsyncResult* result) {
    if (m_bridge) {
        m_bridge->handleInitiate(actionId, message, iconName, details, cookie, identities, result);
    } else if (result) {
        result->setError(QStringLiteral("Polkit agent unavailable"));
        result->setCompleted();
    }
}

bool TinexusPolkitListener::initiateAuthenticationFinish() {
    return m_bridge ? m_bridge->handleInitiateFinish() : true;
}

void TinexusPolkitListener::cancelAuthentication() {
    if (m_bridge) {
        m_bridge->handleCancelFromDaemon();
    }
}

PolkitAgentBridge::PolkitAgentBridge(QObject* parent)
    : QObject(parent) {
    m_listener = new TinexusPolkitListener(this, this);
    m_regTimer.setInterval(500);
    connect(&m_regTimer, &QTimer::timeout, this, &PolkitAgentBridge::tryRegister);
    reloadAppearance();
    if (auto bus = QDBusConnection::sessionBus(); bus.isConnected()) {
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
    }
}

PolkitAgentBridge::~PolkitAgentBridge() {
    m_regTimer.stop();
    if (m_session) {
        m_session->cancel();
        m_session->deleteLater();
        m_session = nullptr;
    }
}

void PolkitAgentBridge::setWindow(QQuickWindow* win) {
    m_window = win;
    setWindowInteractive(false);
}

void PolkitAgentBridge::setDetailsExpanded(bool expanded) {
    if (m_detailsExpanded != expanded) {
        m_detailsExpanded = expanded;
        emit detailsExpandedChanged();
        emit stateChanged();
    }
}

void PolkitAgentBridge::toggleDetails() {
    setDetailsExpanded(!m_detailsExpanded);
}

void PolkitAgentBridge::startRegistration() {
    m_regAttempts = 0;
    tryRegister();
    if (!m_registered) {
        m_regTimer.start();
    }
}

void PolkitAgentBridge::tryRegister() {
    if (m_registered || !m_listener) {
        m_regTimer.stop();
        return;
    }

    const QString objPath = QStringLiteral("/io/tinexus/PolicyKit1/AuthenticationAgent");
    bool ok = false;

    // 1. Prefer session associated with current process (standard logind PAM session)
    PolkitQt1::UnixSessionSubject procSession(static_cast<qint64>(::getpid()));
    if (!procSession.sessionId().isEmpty()) {
        ok = m_listener->registerListener(procSession, objPath);
        if (ok) {
            tinexus::log::info("[PolkitAgent] Registered native Wayland agent on logind session '{}'",
                               procSession.sessionId().toStdString());
        }
    }

    // 2. Fallback: active session belonging to this UID
    if (!ok) {
        char** sessions = nullptr;
        int n = ::sd_uid_get_sessions(::getuid(), 1, &sessions);
        if (n > 0 && sessions && sessions[0]) {
            PolkitQt1::UnixSessionSubject uidSession(QString::fromUtf8(sessions[0]));
            ok = m_listener->registerListener(uidSession, objPath);
            if (ok) {
                tinexus::log::info("[PolkitAgent] Registered native Wayland agent on UID session '{}'",
                                   sessions[0]);
            }
        }
        if (sessions) {
            for (int i = 0; sessions[i]; ++i) {
                ::free(sessions[i]);
            }
            ::free(sessions);
        }
    }

    // 3. Fallback: unix-process subject
    if (!ok) {
        PolkitQt1::UnixProcessSubject procSubj(static_cast<qint64>(::getpid()));
        ok = m_listener->registerListener(procSubj, objPath);
        if (ok) {
            tinexus::log::info("[PolkitAgent] Registered native Wayland agent for PID {}",
                               static_cast<long>(::getpid()));
        }
    }

    if (ok) {
        m_registered = true;
        m_regTimer.stop();
        return;
    }

    ++m_regAttempts;
    if (m_regAttempts >= 24) {
        m_regTimer.stop();
        tinexus::log::error("[PolkitAgent] Failed to register Polkit AuthenticationAgent after {} attempts.",
                            m_regAttempts);
    } else if (m_regAttempts == 1 || m_regAttempts % 6 == 0) {
        tinexus::log::warn("[PolkitAgent] Waiting for polkitd to register AuthenticationAgent (attempt {}/24)...",
                           m_regAttempts);
    }
}

void PolkitAgentBridge::handleInitiate(const QString& actionId,
                                       const QString& message,
                                       const QString& /*iconName*/,
                                       const PolkitQt1::Details& details,
                                       const QString& cookie,
                                       const PolkitQt1::Identity::List& identities,
                                       PolkitQt1::Agent::AsyncResult* result) {
    if (m_active) {
        finishPrompt(true, QStringLiteral("Superseded by another authentication request"));
    }

    if (identities.isEmpty() || !result) {
        if (result) {
            result->setError(QStringLiteral("No valid authentication identity"));
            result->setCompleted();
        }
        return;
    }

    const uid_t myUid = ::getuid();
    QString myUserName;
    QString myGecos;
    {
        // Use getpwuid_r and copy into owned QStrings: PolkitQt1::Identity::toString()
        // calls getpwuid() internally and overwrites glibc's static passwd buffer.
        struct passwd pwd{};
        struct passwd* res = nullptr;
        char buf[4096]{};
        if (::getpwuid_r(myUid, &pwd, buf, sizeof(buf), &res) == 0 && res) {
            myUserName = QString::fromUtf8(res->pw_name);
            if (res->pw_gecos && res->pw_gecos[0] != '\0') {
                myGecos = QString::fromUtf8(res->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
            }
        }
    }

    QStringList identityStrings;
    identityStrings.reserve(identities.size());
    for (const auto& id : identities) {
        identityStrings.push_back(id.toString());
    }
    const qsizetype chosenIdx = choosePolkitIdentityIndex(identityStrings, myUserName, myUid);
    const PolkitQt1::Identity chosen = (chosenIdx >= 0) ? identities[chosenIdx] : identities.first();

    QString displayUser = (chosenIdx >= 0) ? identityStrings[chosenIdx] : chosen.toString();
    if (displayUser.startsWith(QStringLiteral("unix-user:"))) {
        displayUser = displayUser.mid(10);
    }
    if (!myUserName.isEmpty() &&
        (displayUser == myUserName || displayUser == QString::number(myUid)) &&
        !myGecos.isEmpty()) {
        displayUser = myGecos;
    } else if (!displayUser.isEmpty()) {
        displayUser[0] = displayUser[0].toUpper();
    }

    // Log ONLY action ID, detail key names, and subject/caller PIDs.
    // Never log passwords, cookies, or arbitrary detail values.
    const QStringList detailKeys = details.keys();
    const QString subjectPidStr = details.lookup(QStringLiteral("polkit.subject-pid"));
    const QString callerPidStr = details.lookup(QStringLiteral("polkit.caller-pid"));

    bool pidOk = false;
    const qint64 subjectPid = subjectPidStr.toLongLong(&pidOk);
    const CallerInfo caller = verifyCallerPid(pidOk ? subjectPid : 0);

    bool callerPidOk = false;
    const qint64 callerPid = callerPidStr.toLongLong(&callerPidOk);
    PkexecCmdlineInfo pkexecCmd;
    const PkexecCmdlineInfo* pkexecPtr = nullptr;
    if (actionId == QStringLiteral("org.freedesktop.policykit.exec") && callerPidOk) {
        pkexecCmd = readPkexecCmdline(callerPid);
        pkexecPtr = &pkexecCmd;
    }

    tinexus::log::info(
        "[PolkitAgent] initiate action='{}' detail_keys=[{}] subject_pid='{}' caller_pid='{}' verified={} cmd_valid={} reason='{}'",
        actionId.toStdString(),
        detailKeys.join(QStringLiteral(",")).toStdString(),
        subjectPidStr.toStdString(),
        callerPidStr.toStdString(),
        caller.isVerifiedApp() ? "true" : "false",
        pkexecCmd.valid ? "true" : "false",
        caller.rejectReason.toStdString());

    QMap<QString, QString> detailValues;
    for (const char* key : {"command_line", "program", "package", "package_name"}) {
        const QString qk = QString::fromLatin1(key);
        const QString v = details.lookup(qk);
        if (!v.isEmpty()) {
            detailValues.insert(qk, v);
        }
    }

    const ActionDisplay display = buildActionDisplay(actionId, message, detailValues, caller, pkexecPtr);

    m_identity = chosen;
    m_cookie = cookie;
    m_result = result;
    m_actionId = actionId;
    m_headerTitle = display.headerTitle;
    m_subtitle = display.subtitle;
    m_message = message.isEmpty() ? display.subtitle : message;
    m_detailText = display.commandText.isEmpty() ? actionId : display.commandText;
    m_isCommandPrompt = display.isCommandPrompt;
    m_appVerified = caller.isVerifiedApp();
    m_appName = caller.isVerifiedApp() ? caller.appName : QString();
    m_appStatusText = display.appStatusText;
    m_appIconName = caller.isVerifiedApp() ? caller.appIcon : QString();
    m_categoryIcon = display.categoryIcon;
    m_categoryTint = display.categoryTint;
    m_commandText = display.commandText;
    m_commandArgs = display.commandArgs;
    m_commandFailReason = display.commandFailReason;
    m_targetUserText = display.targetUserText;
    m_commandMissing = display.commandMissing;
    m_programText = display.programText;
    m_targetPackageText = display.targetPackageText;
    m_callerPidText = pidOk ? subjectPidStr : QString();
    m_userName = displayUser;
    m_userInitial = displayUser.isEmpty() ? QStringLiteral("U") : displayUser.left(1).toUpper();
    m_allowButtonText = display.allowButtonText;
    m_promptLabel = QStringLiteral("Password");
    m_errorMessage.clear();
    m_echoInput = false;
    m_cancelled = false;
    m_busy = false;
    m_authAttempts = 0;
    // Keep Details CLOSED when command cannot be read so Run stays disabled until user opens Details.
    m_detailsExpanded = false;
    m_active = true;

    setWindowInteractive(true);
    emit detailsExpandedChanged();
    emit stateChanged();
    emit activeChanged();
    emit clearPasswordInput();

    startSession();
}

void PolkitAgentBridge::startSession() {
    if (m_session) {
        m_session->disconnect(this);
        m_session->deleteLater();
        m_session = nullptr;
    }

    m_session = new PolkitQt1::Agent::Session(m_identity, m_cookie, m_result, this);

    connect(m_session, &PolkitQt1::Agent::Session::request, this,
            [this](const QString& request, bool echo) {
        QString cleaned = request.trimmed();
        if (cleaned.endsWith(QLatin1Char(':'))) {
            cleaned.chop(1);
        }
        m_promptLabel = cleaned.isEmpty() ? QStringLiteral("Password") : cleaned;
        m_echoInput = echo;
        m_busy = false;
        emit stateChanged();
        emit clearPasswordInput();
        setWindowInteractive(true);
    });

    connect(m_session, &PolkitQt1::Agent::Session::showError, this,
            [this](const QString& text) {
        m_errorMessage = text.trimmed();
        setDetailsExpanded(true);
        emit stateChanged();
    });

    connect(m_session, &PolkitQt1::Agent::Session::showInfo, this,
            [this](const QString& text) {
        if (m_errorMessage.isEmpty()) {
            m_errorMessage = text.trimmed();
            emit stateChanged();
        }
    });

    connect(m_session, &PolkitQt1::Agent::Session::completed, this,
            [this](bool gainedAuthorization) {
        if (m_cancelled) {
            finishPrompt(true, QStringLiteral("Authentication cancelled"));
            return;
        }
        if (gainedAuthorization) {
            tinexus::log::info("[PolkitAgent] Authorization granted for '{}'", m_actionId.toStdString());
            finishPrompt(true);
            return;
        }

        ++m_authAttempts;
        if (m_authAttempts < 3) {
            m_busy = false;
            m_errorMessage = QStringLiteral("Wrong password. Try again.");
            setDetailsExpanded(true);
            emit stateChanged();
            emit clearPasswordInput();
            emit authFailedShake();
            startSession();
        } else {
            tinexus::log::warn("[PolkitAgent] Authorization failed after {} attempts for '{}'",
                               m_authAttempts, m_actionId.toStdString());
            finishPrompt(true, QStringLiteral("Authentication failed"));
        }
    });

    m_session->initiate();
}

bool PolkitAgentBridge::handleInitiateFinish() {
    return true;
}

void PolkitAgentBridge::handleCancelFromDaemon() {
    tinexus::log::info("[PolkitAgent] Authentication cancelled by polkit daemon.");
    m_cancelled = true;
    finishPrompt(true, QStringLiteral("Authentication cancelled"));
}

void PolkitAgentBridge::submitPassword(const QString& password) {
    if (!m_active || !m_session || !canSubmit()) return;
    m_busy = true;
    m_errorMessage.clear();
    emit stateChanged();
    m_session->setResponse(password);
}

void PolkitAgentBridge::cancelPrompt() {
    if (!m_active) return;
    tinexus::log::info("[PolkitAgent] Authentication cancelled by user.");
    m_cancelled = true;
    if (m_session) {
        m_session->cancel();
    } else {
        finishPrompt(true, QStringLiteral("Authentication cancelled"));
    }
}

void PolkitAgentBridge::finishPrompt(bool completeResult, const QString& errorText) {
    if (m_session) {
        m_session->disconnect(this);
        m_session->deleteLater();
        m_session = nullptr;
    }

    if (completeResult && m_result) {
        if (!errorText.isEmpty()) {
            m_result->setError(errorText);
        }
        m_result->setCompleted();
        m_result = nullptr;
    }

    m_active = false;
    m_busy = false;
    m_errorMessage.clear();
    m_detailsExpanded = false;
    setWindowInteractive(false);
    emit clearPasswordInput();
    emit detailsExpandedChanged();
    emit stateChanged();
    emit activeChanged();
}

void PolkitAgentBridge::setWindowInteractive(bool interactive) {
    if (!m_window) return;
    if (interactive) {
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        if (auto* ls = LayerShellQt::Window::get(m_window)) {
            ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
        }
#endif
        if (!m_window->isVisible()) {
            m_window->show();
        }
        m_window->raise();
        m_window->requestActivate();
        m_window->requestUpdate();
    } else {
        m_window->hide();
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        if (auto* ls = LayerShellQt::Window::get(m_window)) {
            ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        }
#endif
    }
}

void PolkitAgentBridge::reloadAppearance() {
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
}

} // namespace tinexus::polkit
