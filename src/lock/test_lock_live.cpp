// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_lock_live.cpp — Live PAM Authentication & State Tests for tinexus-lock
// ============================================================================
#include "LockBridge.hpp"
#include "GreetdClient.h"
#include <QtGui/QGuiApplication>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <cstring>
#include <iostream>

#define TINEXUS_CHECK(cond)                                                       \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::cerr << "FAIL [" << __FILE__ << ":" << __LINE__ << "]: "         \
                      << #cond << std::endl;                                      \
            return 1;                                                             \
        }                                                                         \
    } while (false)

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("test-lock-live"));

    std::cout << "=== Tinexus Lock Screen PAM & State Verification Suite ===" << std::endl;

    tinexus::lock::LockBridge bridge;

    // 1. User and Clock properties
    std::cout << "\n[TEST 1] Verifying User & Clock Metadata..." << std::endl;
    std::cout << "  Current user: '" << bridge.username().toStdString() << "'" << std::endl;
    std::cout << "  Current time: '" << bridge.currentTime().toStdString() << "'" << std::endl;
    std::cout << "  Current date: '" << bridge.currentDate().toStdString() << "'" << std::endl;
    TINEXUS_CHECK(!bridge.username().isEmpty());
    TINEXUS_CHECK(!bridge.currentTime().isEmpty());
    TINEXUS_CHECK(!bridge.currentDate().isEmpty());
    std::cout << "  -> PASS: User and Clock metadata verified." << std::endl;

    // 2. Real PAM Authentication with Wrong Password
    std::cout << "\n[TEST 2] Verifying Real PAM Rejection of Wrong Password..." << std::endl;
    TINEXUS_CHECK(!bridge.authFailed());
    TINEXUS_CHECK(!bridge.isAuthenticating());

    bool authStateFired = false;
    bool authFailedFired = false;
    bool unlockSuccessFired = false;

    QObject::connect(&bridge, &tinexus::lock::LockBridge::authStateChanged, [&]() {
        authStateFired = true;
    });
    QObject::connect(&bridge, &tinexus::lock::LockBridge::authFailedChanged, [&]() {
        authFailedFired = true;
    });
    QObject::connect(&bridge, &tinexus::lock::LockBridge::unlockSuccess, [&]() {
        unlockSuccessFired = true;
    });

    std::cout << "  Calling bridge.authenticate(\"invalid_test_password_9999\")..." << std::endl;
    bridge.authenticate(QStringLiteral("invalid_test_password_9999"));

    std::cout << "  Result: authFailed = " << (bridge.authFailed() ? "TRUE" : "FALSE")
              << ", isAuthenticating = " << (bridge.isAuthenticating() ? "TRUE" : "FALSE")
              << ", unlockSuccessFired = " << (unlockSuccessFired ? "TRUE" : "FALSE") << std::endl;

    TINEXUS_CHECK(bridge.authFailed());
    TINEXUS_CHECK(!bridge.isAuthenticating());
    TINEXUS_CHECK(authStateFired);
    TINEXUS_CHECK(authFailedFired);
    TINEXUS_CHECK(!unlockSuccessFired);
    std::cout << "  -> PASS: Real PAM rejected incorrect credentials without bypassing!" << std::endl;

    // 3. Reset failed state
    std::cout << "\n[TEST 3] Verifying Auth Reset Functionality..." << std::endl;
    bridge.resetAuthFailed();
    TINEXUS_CHECK(!bridge.authFailed());
    std::cout << "  -> PASS: ResetAuthFailed verified." << std::endl;

    // 4. Empty password must be rejected when user has a non-empty shadow password
    std::cout << "\n[TEST 4] Verifying Real PAM Rejection of Empty Password..." << std::endl;
    bool emptyUnlockFired = false;
    QObject::connect(&bridge, &tinexus::lock::LockBridge::unlockSuccess, [&]() {
        emptyUnlockFired = true;
    });
    bridge.authenticate(QStringLiteral(""));
    TINEXUS_CHECK(bridge.authFailed());
    TINEXUS_CHECK(!emptyUnlockFired);
    std::cout << "  -> PASS: Real PAM rejected empty password for password-protected account!" << std::endl;

    // 5. Lock-mode Switch User delegates to greeter (never opens inline cross-user prompt) & unknown-account select guard
    std::cout << "\n[TEST 5] Verifying Lock Mode Disallows Cross-User Selection..." << std::endl;
    TINEXUS_CHECK(!bridge.switchUserMode());
    TINEXUS_CHECK(!bridge.localUsers().isEmpty());
    const QString initialUser = bridge.username();
    bridge.switchUser();
    TINEXUS_CHECK(!bridge.switchUserMode());

    bool unknownUnlockFired = false;
    QObject::connect(&bridge, &tinexus::lock::LockBridge::unlockSuccess, [&]() {
        unknownUnlockFired = true;
    });
    bridge.selectLocalUser(QStringLiteral("nonexistent_test_user_999"));
    TINEXUS_CHECK(bridge.username() == initialUser);
    bridge.authenticate(QStringLiteral("test_password_1234"));
    TINEXUS_CHECK(bridge.authFailed());
    TINEXUS_CHECK(!unknownUnlockFired);
    std::cout << "  -> PASS: Lock mode blocks cross-user selection and rejects invalid credentials (" << bridge.localUsers().size() << " accounts listed)." << std::endl;

    // 6. Greetd IPC Client native 4-byte length-prefixed JSON protocol check
    std::cout << "\n[TEST 6] Verifying GreetdClient 4-byte Length-Prefixed IPC Protocol..." << std::endl;
    const QString mockSock = QStringLiteral("/tmp/tinexus-test-greetd.sock");
    QLocalServer::removeServer(mockSock);
    QLocalServer server;
    if (!server.listen(mockSock)) {
        std::cerr << "FAIL: QLocalServer::listen failed: " << server.errorString().toStdString() << std::endl;
        return 1;
    }
    qputenv("GREETD_SOCK", mockSock.toUtf8());

    int step = 0;
    QStringList seenTypes;
    QObject::connect(&server, &QLocalServer::newConnection, [&]() {
        QLocalSocket* srvSock = server.nextPendingConnection();
        auto* buf = new QByteArray();
        QObject::connect(srvSock, &QLocalSocket::readyRead, [srvSock, buf, &step, &seenTypes]() {
            buf->append(srvSock->readAll());
            while (buf->size() >= 4) {
                quint32 len = 0;
                std::memcpy(&len, buf->constData(), 4);
                if (buf->size() < static_cast<qsizetype>(4 + len)) break;
                const QJsonObject req = QJsonDocument::fromJson(buf->mid(4, static_cast<qsizetype>(len))).object();
                buf->remove(0, static_cast<qsizetype>(4 + len));
                const QString reqType = req.value(QStringLiteral("type")).toString();
                seenTypes << reqType;

                QJsonObject resp;
                if (reqType == QLatin1String("create_session")) {
                    resp.insert(QStringLiteral("type"), QStringLiteral("auth_message"));
                    resp.insert(QStringLiteral("auth_message_type"), QStringLiteral("secret"));
                    resp.insert(QStringLiteral("auth_message"), QStringLiteral("Password:"));
                    step = 1;
                } else if (reqType == QLatin1String("post_auth_message_response")) {
                    const QString secret = req.value(QStringLiteral("response")).toString();
                    if (secret == QLatin1String("badpass")) {
                        resp.insert(QStringLiteral("type"), QStringLiteral("error"));
                        resp.insert(QStringLiteral("error_type"), QStringLiteral("auth_error"));
                        resp.insert(QStringLiteral("description"), QStringLiteral("Authentication failure"));
                    } else {
                        resp.insert(QStringLiteral("type"), QStringLiteral("success"));
                    }
                    step++;
                } else if (reqType == QLatin1String("start_session") ||
                           reqType == QLatin1String("cancel_session")) {
                    resp.insert(QStringLiteral("type"), QStringLiteral("success"));
                    step++;
                }
                const QByteArray jb = QJsonDocument(resp).toJson(QJsonDocument::Compact);
                const quint32 rlen = static_cast<quint32>(jb.size());
                QByteArray pkt(static_cast<qsizetype>(4 + jb.size()), '\0');
                std::memcpy(pkt.data(), &rlen, 4);
                std::memcpy(pkt.data() + 4, jb.constData(), static_cast<size_t>(jb.size()));
                srvSock->write(pkt);
                srvSock->flush();
            }
        });
    });

    tinexus::lock::LockBridge greeterBridge;
    TINEXUS_CHECK(greeterBridge.isGreeterMode());
    bool greeterUnlocked = false;
    QObject::connect(&greeterBridge, &tinexus::lock::LockBridge::unlockSuccess, [&]() {
        greeterUnlocked = true;
    });
    greeterBridge.selectLocalUser(QStringLiteral("tinexus"));
    greeterBridge.authenticate(QStringLiteral("badpass"));

    QElapsedTimer t;
    t.start();
    while (!greeterBridge.authFailed() && t.elapsed() < 2000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    TINEXUS_CHECK(greeterBridge.authFailed());
    TINEXUS_CHECK(!greeterUnlocked);

    seenTypes.clear();
    greeterBridge.authenticate(QStringLiteral("livepass"));
    t.restart();
    while (!greeterUnlocked && t.elapsed() < 2000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    TINEXUS_CHECK(greeterUnlocked);
    TINEXUS_CHECK((seenTypes == QStringList{
        QStringLiteral("create_session"),
        QStringLiteral("post_auth_message_response"),
        QStringLiteral("start_session")
    }));
    qunsetenv("GREETD_SOCK");
    server.close();
    QLocalServer::removeServer(mockSock);
    std::cout << "  -> PASS: GreetdClient auth_error + protocol flow verified (" << seenTypes.join(QStringLiteral(" -> ")).toStdString() << ")." << std::endl;

    std::cout << "\n>>> ALL LOCK UNIT & PAM CONTRACT VERIFICATIONS PASSED! <<<" << std::endl;
    return 0;
}
