// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LockBridge.hpp — Qt6 Bridge for tinexus-lock
//   • PAM authentication (existing)
//   • D-Bus subscriber for live wallpaper sync (io.tinexus.shell.Wallpaper)
// ============================================================================
#pragma once

#include "AttemptLimiter.hpp"
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QDateTime>
#include <QtCore/QVariantList>
#include <memory>

class QLocalSocket;

namespace tinexus::lock {

class GreetdClient;

class LockBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString currentTime   READ currentTime   NOTIFY timeChanged)
    Q_PROPERTY(QString currentDate   READ currentDate   NOTIFY timeChanged)
    Q_PROPERTY(QString username      READ username      NOTIFY activeUserChanged)
    Q_PROPERTY(bool   isAuthenticating READ isAuthenticating NOTIFY authStateChanged)
    Q_PROPERTY(bool   authFailed     READ authFailed    NOTIFY authFailedChanged)
    // Live wallpaper path — updated instantly via io.tinexus.shell.Wallpaper.WallpaperChanged
    Q_PROPERTY(QString wallpaperPath READ wallpaperPath NOTIFY wallpaperPathChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool compositorBlurActive READ compositorBlurActive NOTIFY compositorBlurActiveChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(QString actionError READ actionError NOTIFY actionErrorChanged)
    Q_PROPERTY(bool switchUserMode READ switchUserMode WRITE setSwitchUserMode NOTIFY switchUserModeChanged)
    Q_PROPERTY(QVariantList localUsers READ localUsers NOTIFY localUsersChanged)
    Q_PROPERTY(bool isGreeterMode READ isGreeterMode CONSTANT)
    Q_PROPERTY(QString promptMessage READ promptMessage NOTIFY promptMessageChanged)
    Q_PROPERTY(bool promptIsVisible READ promptIsVisible NOTIFY promptMessageChanged)
    Q_PROPERTY(int remainingLockoutSeconds READ remainingLockoutSeconds NOTIFY remainingLockoutSecondsChanged)
    Q_PROPERTY(bool capsLockOn READ capsLockOn NOTIFY lockKeyStateChanged)
    Q_PROPERTY(bool numLockOn READ numLockOn NOTIFY lockKeyStateChanged)
    Q_PROPERTY(bool hasNumpad READ hasNumpad NOTIFY lockKeyStateChanged)

public:
    explicit LockBridge(QObject* parent = nullptr);
    ~LockBridge() override;

    QString currentTime()   const { return m_currentTime; }
    QString currentDate()   const { return m_currentDate; }
    QString username()      const { return m_username; }
    bool    isAuthenticating() const { return m_isAuthenticating; }
    bool    authFailed()    const { return m_authFailed; }
    QString wallpaperPath() const { return m_wallpaperPath; }
    bool    darkMode()      const { return m_darkMode; }
    bool    compositorBlurActive() const { return m_compositorBlurActive; }
    QString accentColor()   const { return m_accentColor; }
    int     accentIndex()   const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    QString actionError()   const { return m_actionError; }
    bool    switchUserMode() const { return m_switchUserMode; }
    QVariantList localUsers() const { return m_localUsers; }
    bool    isGreeterMode() const { return m_greeterMode; }
    QString promptMessage() const { return m_promptMessage; }
    bool    promptIsVisible() const { return m_promptIsVisible; }
    int     remainingLockoutSeconds() const { return m_remainingLockoutSeconds; }
    bool    capsLockOn()    const { return m_capsLockOn; }
    bool    numLockOn()     const { return m_numLockOn; }
    bool    hasNumpad()     const { return m_hasNumpad; }
    void    setSwitchUserMode(bool enabled);

    Q_INVOKABLE void authenticate(const QString& password);
    Q_INVOKABLE void resetAuthFailed();
    Q_INVOKABLE bool jellyFrameTraceEnabled() const;
    Q_INVOKABLE void switchUser();
    Q_INVOKABLE void switchToGreeter();
    Q_INVOKABLE void logOut();
    Q_INVOKABLE void selectLocalUser(const QString& username);
    Q_INVOKABLE void cancelSwitchUser();
    Q_INVOKABLE void reboot();
    Q_INVOKABLE void powerOff();

    static bool sendCompositorUnlockRequest(const QString& sockPath,
                                            int timeoutMs = 1000,
                                            QString* errOut = nullptr);
    void reportUnlockDenied(const QString& reason);

signals:
    void activeUserChanged();
    void timeChanged();
    void authStateChanged();
    void authFailedChanged();
    void unlockSuccess();
    void unlockApproved();
    // Emitted when io.tinexus.shell.Wallpaper broadcasts a new wallpaper via D-Bus
    void wallpaperPathChanged();
    void appearanceChanged();
    void compositorBlurActiveChanged();
    void actionErrorChanged();
    void switchUserModeChanged();
    void localUsersChanged();
    void promptMessageChanged();
    void remainingLockoutSecondsChanged();
    void lockKeyStateChanged();

public slots:
    // Slot connected to io.tinexus.shell.Wallpaper.WallpaperChanged via D-Bus
    void onWallpaperChanged(const QString& path, uchar mode = 0, bool isDynamic = false);
    void onWallpaperPathReceived(const QString& path);
    void reloadAppearance();

private slots:
    void updateClock();
    void refreshLockoutCountdown();
    void onGreetdAuthMessage(int authMessageType, const QString& prompt);
    void onGreetdAuthSucceeded();
    void onGreetdSessionStarted();
    void onGreetdError(const QString& errorType, const QString& description);

private:
    bool verifyPam(const std::string& targetUser, const std::string& password, QString* infraErrorOut = nullptr);
    void loadLocalUsers();
    void setupDBus();
    void refreshCompositorBlurState();
    void connectLockKeySocket();
    void wipePendingSecret();

    QString m_currentTime;
    QString m_currentDate;
    bool    m_clock24h{false};
    QString m_sessionUser;
    QString m_username;
    QString m_wallpaperPath;          // live path
    QVariantList m_localUsers;
    bool    m_greeterMode{false};
    std::unique_ptr<GreetdClient> m_greetd;
    QString m_pendingGreetdSecret;
    bool    m_hasPendingGreetdSecret{false};
    bool    m_awaitingGreetdPrompt{false};
    QString m_promptMessage;
    bool    m_promptIsVisible{false};
    bool    m_switchUserMode{false};
    bool    m_isAuthenticating{false};
    bool    m_authFailed{false};
    AttemptLimiter m_attemptLimiter;
    int     m_remainingLockoutSeconds{0};
    QTimer  m_lockoutTimer;
    QTimer  m_clockTimer;
    bool    m_darkMode{true};
    bool    m_compositorBlurActive{false};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QString m_actionError;
    bool    m_capsLockOn{false};
    bool    m_numLockOn{true};
    bool    m_hasNumpad{true};
    ::QLocalSocket* m_lockKeySock{nullptr};
    QByteArray m_lockKeyBuf;
    QTimer  m_lockKeyRetryTimer;
};

} // namespace tinexus::lock
