// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// GreetdClient.cpp — QLocalSocket Client for greetd Native JSON-IPC Protocol
// ============================================================================
#include "GreetdClient.h"
#include <common/logger.hpp>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>

#include <cstdint>
#include <cstring>
#include <strings.h>

namespace tinexus::lock {

namespace {
constexpr quint32 kMaxGreetdPacketBytes = 1024u * 1024u;
} // namespace

GreetdClient::GreetdClient(QObject* parent)
    : QObject(parent)
    , m_socket(new QLocalSocket(this))
{
    connect(m_socket, &QLocalSocket::readyRead, this, &GreetdClient::onReadyRead);
    connect(m_socket, &QLocalSocket::connected, this, &GreetdClient::connectedChanged);
    connect(m_socket, &QLocalSocket::disconnected, this, &GreetdClient::onDisconnected);
    connect(m_socket, &QLocalSocket::errorOccurred, this, &GreetdClient::onSocketError);
}

GreetdClient::~GreetdClient() {
    if (m_inSession && isConnected()) {
        cancelSession();
    }
}

QString GreetdClient::socketPath() {
    return qEnvironmentVariable("GREETD_SOCK").trimmed();
}

bool GreetdClient::isAvailable() {
    return !socketPath().isEmpty();
}

bool GreetdClient::isConnected() const {
    return m_socket && m_socket->state() == QLocalSocket::ConnectedState;
}

bool GreetdClient::connectToDaemon(int timeoutMs) {
    const QString sock = socketPath();
    if (sock.isEmpty()) {
        return false;
    }
    if (isConnected()) {
        return true;
    }
    m_readBuffer.clear();
    m_pendingOp = PendingOp::None;
    m_socket->abort();
    m_socket->connectToServer(sock);
    if (!m_socket->waitForConnected(timeoutMs)) {
        tinexus::log::error("[greetd] Failed to connect to GREETD_SOCK '{}': {}",
                            sock.toStdString(), m_socket->errorString().toStdString());
        return false;
    }
    return true;
}

void GreetdClient::disconnectFromDaemon() {
    m_pendingOp = PendingOp::None;
    m_inSession = false;
    m_readBuffer.clear();
    if (m_socket && m_socket->state() != QLocalSocket::UnconnectedState) {
        m_socket->disconnectFromServer();
    }
}

bool GreetdClient::createSession(const QString& username) {
    if (m_inSession || m_pendingOp != PendingOp::None) {
        m_pendingOp = PendingOp::None;
        m_inSession = false;
        m_readBuffer.clear();
        if (m_socket) {
            m_socket->abort();
        }
    }
    if (!connectToDaemon()) {
        emit greetdError(QStringLiteral("error"),
                         QStringLiteral("Unable to connect to greetd control socket"));
        return false;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("create_session"));
    obj.insert(QStringLiteral("username"), username);
    m_inSession = true;
    return sendJsonRequest(obj, PendingOp::CreateSession, false);
}

bool GreetdClient::postAuthMessageResponse(const QString& response, bool nullResponse) {
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("post_auth_message_response"));
    if (nullResponse) {
        obj.insert(QStringLiteral("response"), QJsonValue::Null);
    } else {
        obj.insert(QStringLiteral("response"), response);
    }
    return sendJsonRequest(obj, PendingOp::PostAuthResponse, !nullResponse);
}

bool GreetdClient::startSession(const QStringList& cmd, const QStringList& env) {
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("start_session"));

    QJsonArray cmdArr;
    for (const QString& arg : cmd) {
        cmdArr.append(arg);
    }
    obj.insert(QStringLiteral("cmd"), cmdArr);

    QJsonArray envArr;
    for (const QString& entry : env) {
        envArr.append(entry);
    }
    obj.insert(QStringLiteral("env"), envArr);

    return sendJsonRequest(obj, PendingOp::StartSession, false);
}

bool GreetdClient::cancelSession() {
    if (!m_inSession || !isConnected()) {
        m_inSession = false;
        if (m_pendingOp == PendingOp::CancelSession) {
            m_pendingOp = PendingOp::None;
        }
        return true;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("cancel_session"));
    m_inSession = false;
    return sendJsonRequest(obj, PendingOp::CancelSession, false);
}

bool GreetdClient::sendJsonRequest(const QJsonObject& obj, PendingOp op, bool sensitive) {
    if (!isConnected()) {
        emit greetdError(QStringLiteral("error"), QStringLiteral("greetd socket is not connected"));
        return false;
    }

    QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    const quint32 len = static_cast<quint32>(json.size());

    QByteArray packet;
    packet.resize(static_cast<qsizetype>(sizeof(quint32)) + json.size());
    std::memcpy(packet.data(), &len, sizeof(quint32));
    std::memcpy(packet.data() + sizeof(quint32), json.constData(), static_cast<size_t>(json.size()));

    m_pendingOp = op;
    const qint64 written = m_socket->write(packet);
    m_socket->flush();

    if (sensitive) {
        if (!json.isEmpty()) ::explicit_bzero(json.data(), static_cast<size_t>(json.size()));
        if (!packet.isEmpty()) ::explicit_bzero(packet.data(), static_cast<size_t>(packet.size()));
    }

    if (written != packet.size()) {
        m_pendingOp = PendingOp::None;
        emit greetdError(QStringLiteral("error"), QStringLiteral("Failed to write request to greetd"));
        return false;
    }
    return true;
}

void GreetdClient::onReadyRead() {
    if (!m_socket) return;
    m_readBuffer.append(m_socket->readAll());

    while (m_readBuffer.size() >= static_cast<qsizetype>(sizeof(quint32))) {
        quint32 msgLen = 0;
        std::memcpy(&msgLen, m_readBuffer.constData(), sizeof(quint32));
        if (msgLen == 0 || msgLen > kMaxGreetdPacketBytes) {
            tinexus::log::error("[greetd] Invalid greetd IPC frame length: {}", msgLen);
            m_readBuffer.clear();
            m_pendingOp = PendingOp::None;
            m_socket->abort();
            emit greetdError(QStringLiteral("error"), QStringLiteral("Invalid greetd IPC response length"));
            return;
        }
        const qsizetype totalLen = static_cast<qsizetype>(sizeof(quint32)) + static_cast<qsizetype>(msgLen);
        if (m_readBuffer.size() < totalLen) {
            break;
        }

        const QByteArray payload = m_readBuffer.mid(static_cast<qsizetype>(sizeof(quint32)),
                                                  static_cast<qsizetype>(msgLen));
        m_readBuffer.remove(0, totalLen);

        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            tinexus::log::error("[greetd] Failed to parse greetd JSON response: {}",
                                parseErr.errorString().toStdString());
            emit greetdError(QStringLiteral("error"), QStringLiteral("Malformed JSON from greetd"));
            continue;
        }
        handleResponseObject(doc.object());
    }
}

void GreetdClient::handleResponseObject(const QJsonObject& obj) {
    const QString type = obj.value(QStringLiteral("type")).toString();
    const PendingOp op = m_pendingOp;

    if (type == QStringLiteral("auth_message")) {
        const QString msgTypeStr = obj.value(QStringLiteral("auth_message_type")).toString();
        const QString prompt = obj.value(QStringLiteral("auth_message")).toString();
        AuthMessageType msgType = AuthMessageType::Secret;
        if (msgTypeStr == QStringLiteral("visible")) {
            msgType = AuthMessageType::Visible;
        } else if (msgTypeStr == QStringLiteral("secret")) {
            msgType = AuthMessageType::Secret;
        } else if (msgTypeStr == QStringLiteral("info")) {
            msgType = AuthMessageType::Info;
        } else if (msgTypeStr == QStringLiteral("error")) {
            msgType = AuthMessageType::Error;
        }
        m_pendingOp = PendingOp::None;
        emit authMessageRequested(static_cast<int>(msgType), prompt);
        return;
    }

    if (type == QStringLiteral("success")) {
        m_pendingOp = PendingOp::None;
        if (op == PendingOp::StartSession) {
            m_inSession = false;
            emit sessionStarted();
        } else if (op == PendingOp::CancelSession) {
            m_inSession = false;
            emit sessionCancelled();
        } else {
            emit authSucceeded();
        }
        return;
    }

    if (type == QStringLiteral("error")) {
        const QString errType = obj.value(QStringLiteral("error_type")).toString(QStringLiteral("error"));
        const QString desc = obj.value(QStringLiteral("description")).toString();
        m_pendingOp = PendingOp::None;
        m_inSession = false;
        emit greetdError(errType, desc);
        return;
    }

    tinexus::log::warn("[greetd] Unknown greetd response type '{}'", type.toStdString());
}

void GreetdClient::onDisconnected() {
    m_pendingOp = PendingOp::None;
    m_inSession = false;
    emit connectedChanged();
}

void GreetdClient::onSocketError(QLocalSocket::LocalSocketError socketError) {
    if (socketError == QLocalSocket::PeerClosedError) {
        return;
    }
    const QString err = m_socket ? m_socket->errorString() : QStringLiteral("Socket error");
    tinexus::log::warn("[greetd] Socket error ({}): {}", static_cast<int>(socketError), err.toStdString());
}

} // namespace tinexus::lock
