// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <polkitqt1-agent-listener.h>
#include <polkitqt1-agent-session.h>
#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>

class QQuickWindow;

namespace tinexus::polkit {

class PolkitAgentBridge;

class TinexusPolkitListener : public PolkitQt1::Agent::Listener {
    Q_OBJECT
public:
    explicit TinexusPolkitListener(PolkitAgentBridge* bridge, QObject* parent = nullptr);
    ~TinexusPolkitListener() override = default;

public Q_SLOTS:
    void initiateAuthentication(const QString& actionId,
                                const QString& message,
                                const QString& iconName,
                                const PolkitQt1::Details& details,
                                const QString& cookie,
                                const PolkitQt1::Identity::List& identities,
                                PolkitQt1::Agent::AsyncResult* result) override;
    bool initiateAuthenticationFinish() override;
    void cancelAuthentication() override;

private:
    PolkitAgentBridge* m_bridge{nullptr};
};

class PolkitAgentBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool echoInput READ echoInput NOTIFY stateChanged)
    Q_PROPERTY(QString actionId READ actionId NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString detailText READ detailText NOTIFY stateChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY stateChanged)
    Q_PROPERTY(QString promptLabel READ promptLabel NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)

public:
    explicit PolkitAgentBridge(QObject* parent = nullptr);
    ~PolkitAgentBridge() override;

    void setWindow(QQuickWindow* win);
    void startRegistration();

    bool active() const { return m_active; }
    bool busy() const { return m_busy; }
    bool echoInput() const { return m_echoInput; }
    QString actionId() const { return m_actionId; }
    QString message() const { return m_message; }
    QString detailText() const { return m_detailText; }
    QString userName() const { return m_userName; }
    QString promptLabel() const { return m_promptLabel; }
    QString errorMessage() const { return m_errorMessage; }
    bool darkMode() const { return m_darkMode; }
    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }

    void handleInitiate(const QString& actionId,
                        const QString& message,
                        const QString& iconName,
                        const PolkitQt1::Details& details,
                        const QString& cookie,
                        const PolkitQt1::Identity::List& identities,
                        PolkitQt1::Agent::AsyncResult* result);
    bool handleInitiateFinish();
    void handleCancelFromDaemon();

public Q_SLOTS:
    void submitPassword(const QString& password);
    void cancelPrompt();
    void reloadAppearance();

Q_SIGNALS:
    void activeChanged();
    void stateChanged();
    void authFailedShake();
    void clearPasswordInput();
    void appearanceChanged();

private:
    void tryRegister();
    void startSession();
    void finishPrompt(bool completeResult, const QString& errorText = QString());
    void setWindowInteractive(bool interactive);

    TinexusPolkitListener* m_listener{nullptr};
    QPointer<QQuickWindow> m_window;
    QPointer<PolkitQt1::Agent::Session> m_session;
    PolkitQt1::Agent::AsyncResult* m_result{nullptr};
    PolkitQt1::Identity m_identity;
    QString m_cookie;

    QTimer m_regTimer;
    int m_regAttempts{0};
    bool m_registered{false};

    bool m_active{false};
    bool m_busy{false};
    bool m_echoInput{false};
    bool m_cancelled{false};
    int m_authAttempts{0};

    QString m_actionId;
    QString m_message;
    QString m_detailText;
    QString m_userName;
    QString m_promptLabel{QStringLiteral("Password")};
    QString m_errorMessage;
    bool    m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
};

} // namespace tinexus::polkit
