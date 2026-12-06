// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// GreetdClient.h — QLocalSocket Client for greetd Native JSON-IPC Protocol
// Connects to $GREETD_SOCK using 4-byte native-endian uint32 length prefix.
// ============================================================================
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtNetwork/QLocalSocket>

namespace tinexus::lock {

class GreetdClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)

public:
    enum class AuthMessageType {
        Visible = 0,
        Secret  = 1,
        Info    = 2,
        Error   = 3
    };
    Q_ENUM(AuthMessageType)

    explicit GreetdClient(QObject* parent = nullptr);
    ~GreetdClient() override;

    static QString socketPath();
    static bool isAvailable();

    bool isConnected() const;

    Q_INVOKABLE bool connectToDaemon(int timeoutMs = 2000);
    Q_INVOKABLE void disconnectFromDaemon();

    Q_INVOKABLE bool createSession(const QString& username);
    Q_INVOKABLE bool postAuthMessageResponse(const QString& response, bool nullResponse = false);
    Q_INVOKABLE bool startSession(const QStringList& cmd, const QStringList& env = {});
    Q_INVOKABLE bool cancelSession();

signals:
    void connectedChanged();
    void authMessageRequested(int authMessageType, const QString& prompt);
    void authSucceeded();
    void sessionStarted();
    void sessionCancelled();
    void greetdError(const QString& errorType, const QString& description);

private slots:
    void onReadyRead();
    void onDisconnected();
    void onSocketError(QLocalSocket::LocalSocketError socketError);

private:
    enum class PendingOp {
        None,
        CreateSession,
        PostAuthResponse,
        StartSession,
        CancelSession
    };

    bool sendJsonRequest(const QJsonObject& obj, PendingOp op, bool sensitive = false);
    void handleResponseObject(const QJsonObject& obj);

    QLocalSocket* m_socket{nullptr};
    QByteArray m_readBuffer;
    PendingOp m_pendingOp{PendingOp::None};
    bool m_inSession{false};
};

} // namespace tinexus::lock
