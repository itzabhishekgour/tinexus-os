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
    Q_PROPERTY(bool isCommandPrompt READ isCommandPrompt NOTIFY stateChanged)
    Q_PROPERTY(bool appVerified READ appVerified NOTIFY stateChanged)
    Q_PROPERTY(bool commandMissing READ commandMissing NOTIFY stateChanged)
    Q_PROPERTY(bool canSubmit READ canSubmit NOTIFY stateChanged)
    Q_PROPERTY(bool detailsExpanded READ detailsExpanded WRITE setDetailsExpanded NOTIFY detailsExpandedChanged)
    Q_PROPERTY(QString actionId READ actionId NOTIFY stateChanged)
    Q_PROPERTY(QString headerTitle READ headerTitle NOTIFY stateChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString detailText READ detailText NOTIFY stateChanged)
    Q_PROPERTY(QString appName READ appName NOTIFY stateChanged)
    Q_PROPERTY(QString appStatusText READ appStatusText NOTIFY stateChanged)
    Q_PROPERTY(QString appIconName READ appIconName NOTIFY stateChanged)
    Q_PROPERTY(QString categoryIcon READ categoryIcon NOTIFY stateChanged)
    Q_PROPERTY(QString categoryTint READ categoryTint NOTIFY stateChanged)
    Q_PROPERTY(QString commandText READ commandText NOTIFY stateChanged)
    Q_PROPERTY(QStringList commandArgs READ commandArgs NOTIFY stateChanged)
    Q_PROPERTY(QString commandFailReason READ commandFailReason NOTIFY stateChanged)
    Q_PROPERTY(QString targetUserText READ targetUserText NOTIFY stateChanged)
    Q_PROPERTY(QString programText READ programText NOTIFY stateChanged)
    Q_PROPERTY(QString targetPackageText READ targetPackageText NOTIFY stateChanged)
    Q_PROPERTY(QString callerPidText READ callerPidText NOTIFY stateChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY stateChanged)
    Q_PROPERTY(QString userInitial READ userInitial NOTIFY stateChanged)
    Q_PROPERTY(QString allowButtonText READ allowButtonText NOTIFY stateChanged)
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
    bool isCommandPrompt() const { return m_isCommandPrompt; }
    bool appVerified() const { return m_appVerified; }
    bool commandMissing() const { return m_commandMissing; }
    bool canSubmit() const { return !m_busy && (!m_isCommandPrompt || !m_commandMissing || m_detailsExpanded); }
    bool detailsExpanded() const { return m_detailsExpanded; }
    void setDetailsExpanded(bool expanded);

    QString actionId() const { return m_actionId; }
    QString headerTitle() const { return m_headerTitle; }
    QString subtitle() const { return m_subtitle; }
    QString message() const { return m_message; }
    QString detailText() const { return m_detailText; }
    QString appName() const { return m_appName; }
    QString appStatusText() const { return m_appStatusText; }
    QString appIconName() const { return m_appIconName; }
    QString categoryIcon() const { return m_categoryIcon; }
    QString categoryTint() const { return m_categoryTint; }
    QString commandText() const { return m_commandText; }
    QStringList commandArgs() const { return m_commandArgs; }
    QString commandFailReason() const { return m_commandFailReason; }
    QString targetUserText() const { return m_targetUserText; }
    QString programText() const { return m_programText; }
    QString targetPackageText() const { return m_targetPackageText; }
    QString callerPidText() const { return m_callerPidText; }
    QString userName() const { return m_userName; }
    QString userInitial() const { return m_userInitial; }
    QString allowButtonText() const { return m_allowButtonText; }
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
    void toggleDetails();
    void reloadAppearance();

Q_SIGNALS:
    void activeChanged();
    void stateChanged();
    void detailsExpandedChanged();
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
    bool m_isCommandPrompt{false};
    bool m_appVerified{false};
    bool m_commandMissing{false};
    bool m_detailsExpanded{false};
    int m_authAttempts{0};

    QString m_actionId;
    QString m_headerTitle{QStringLiteral("Authentication required")};
    QString m_subtitle;
    QString m_message;
    QString m_detailText;
    QString m_appName;
    QString m_appStatusText{QStringLiteral("not identified")};
    QString m_appIconName;
    QString m_categoryIcon{QStringLiteral("polkit-shield-lock")};
    QString m_categoryTint{QStringLiteral("accent")};
    QString m_commandText;
    QStringList m_commandArgs;
    QString m_commandFailReason;
    QString m_targetUserText;
    QString m_programText;
    QString m_targetPackageText;
    QString m_callerPidText;
    QString m_userName;
    QString m_userInitial{QStringLiteral("U")};
    QString m_allowButtonText{QStringLiteral("Allow")};
    QString m_promptLabel{QStringLiteral("Password")};
    QString m_errorMessage;
    bool    m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#FFFFFF")};
};

} // namespace tinexus::polkit
