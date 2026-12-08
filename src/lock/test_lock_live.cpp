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
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <thread>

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
    TINEXUS_CHECK(bridge.remainingLockoutSeconds() == 0);
    bridge.authenticate(QStringLiteral("test_password_1234"));
    TINEXUS_CHECK(bridge.authFailed());
    TINEXUS_CHECK(!unknownUnlockFired);
    std::cout << "  -> PASS: Lock mode blocks cross-user selection and rejects invalid credentials (" << bridge.localUsers().size() << " accounts listed)." << std::endl;

    // 5b. In-process rate-limit verification after 3rd consecutive failure
    std::cout << "\n[TEST 5b] Verifying In-Process Rate Limiter on 3rd Failure..." << std::endl;
    TINEXUS_CHECK(bridge.remainingLockoutSeconds() == 2);
    TINEXUS_CHECK(bridge.actionError().contains(QStringLiteral("Try again in 2 s")));
    QElapsedTimer blockedTimer;
    blockedTimer.start();
    bridge.authenticate(QStringLiteral("blocked_attempt_no_pam"));
    TINEXUS_CHECK(blockedTimer.elapsed() < 500);
    TINEXUS_CHECK(!bridge.isAuthenticating());
    TINEXUS_CHECK(bridge.remainingLockoutSeconds() > 0 && bridge.remainingLockoutSeconds() <= 2);
    TINEXUS_CHECK(bridge.actionError().contains(QStringLiteral("Try again in")));
    std::cout << "  -> PASS: Blocked attempt rejected immediately without invoking PAM (" << blockedTimer.elapsed() << " ms)." << std::endl;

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
    TINEXUS_CHECK(greeterBridge.remainingLockoutSeconds() == 0);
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

    // 7. LockBridge::sendCompositorUnlockRequest handshake verification (missing / ok / denied / timeout)
    std::cout << "\n[TEST 7] Verifying lock-ctl.sock Unlock Handshake..." << std::endl;
    {
        const QString missingSock = QStringLiteral("/tmp/tinexus-test-lock-missing.sock");
        ::unlink(missingSock.toUtf8().constData());
        QString err;
        TINEXUS_CHECK(!tinexus::lock::LockBridge::sendCompositorUnlockRequest(missingSock, 150, &err));
        TINEXUS_CHECK(!err.isEmpty());

        const QString ctlSock = QStringLiteral("/tmp/tinexus-test-lock-ctl.sock");
        auto runSingleMock = [&](const char* reply, int delayMs, std::string& gotCmd) -> bool {
            ::unlink(ctlSock.toUtf8().constData());
            int sfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            if (sfd < 0) return false;
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, ctlSock.toUtf8().constData(), sizeof(addr.sun_path) - 1);
            if (::bind(sfd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 ||
                ::listen(sfd, 1) != 0) {
                ::close(sfd);
                return false;
            }
            std::thread srv([sfd, reply, delayMs, &gotCmd]() {
                int cfd = ::accept(sfd, nullptr, nullptr);
                if (cfd >= 0) {
                    char buf[64]{};
                    ssize_t n = ::read(cfd, buf, sizeof(buf) - 1);
                    if (n > 0) gotCmd.assign(buf, static_cast<size_t>(n));
                    if (delayMs > 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
                    }
                    if (reply) {
                        ssize_t ignored = ::write(cfd, reply, std::strlen(reply));
                        (void)ignored;
                    }
                    ::close(cfd);
                }
                ::close(sfd);
            });
            err.clear();
            const bool res = tinexus::lock::LockBridge::sendCompositorUnlockRequest(ctlSock, 200, &err);
            srv.join();
            ::unlink(ctlSock.toUtf8().constData());
            return res;
        };

        std::string gotCmd;
        TINEXUS_CHECK(runSingleMock("ok\n", 0, gotCmd));
        TINEXUS_CHECK(gotCmd == "unlock\n");

        gotCmd.clear();
        TINEXUS_CHECK(!runSingleMock("denied\n", 0, gotCmd));
        TINEXUS_CHECK(gotCmd == "unlock\n");
        TINEXUS_CHECK(!err.isEmpty());

        gotCmd.clear();
        TINEXUS_CHECK(!runSingleMock("ok\n", 350, gotCmd));
    }
    std::cout << "  -> PASS: lock-ctl.sock handshake verified (missing, ok, denied, timeout)." << std::endl;

    std::cout << "\n>>> ALL LOCK UNIT & PAM CONTRACT VERIFICATIONS PASSED! <<<" << std::endl;
    return 0;
}
