// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitAgentBridge.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/logger.hpp>
#include <polkitqt1-subject.h>
#include <QtCore/QCoreApplication>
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
    PolkitQt1::Identity chosen = identities.first();
    for (const auto& id : identities) {
        const QString idStr = id.toString();
        struct passwd* pw = ::getpwuid(myUid);
        if (pw && idStr == QStringLiteral("unix-user:%1").arg(QString::fromUtf8(pw->pw_name))) {
            chosen = id;
            break;
        }
    }

    QString displayUser = chosen.toString();
    if (displayUser.startsWith(QStringLiteral("unix-user:"))) {
        displayUser = displayUser.mid(10);
    }

    QString detailSummary = details.lookup(QStringLiteral("command_line"));
    if (detailSummary.isEmpty()) {
        detailSummary = details.lookup(QStringLiteral("program"));
    }
    if (detailSummary.isEmpty()) {
        detailSummary = actionId;
    }

    m_identity = chosen;
    m_cookie = cookie;
    m_result = result;
    m_actionId = actionId;
    m_message = message.isEmpty()
        ? QStringLiteral("Authentication is required to perform a privileged system action.")
        : message;
    m_detailText = detailSummary;
    m_userName = displayUser;
    m_promptLabel = QStringLiteral("Password");
    m_errorMessage.clear();
    m_echoInput = false;
    m_cancelled = false;
    m_busy = false;
    m_authAttempts = 0;
    m_active = true;

    setWindowInteractive(true);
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
            m_errorMessage = QStringLiteral("Incorrect password. Please try again.");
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
    if (!m_active || !m_session || m_busy) return;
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
    setWindowInteractive(false);
    emit clearPasswordInput();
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
