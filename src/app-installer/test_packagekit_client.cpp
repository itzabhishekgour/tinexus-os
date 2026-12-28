// SPDX-License-Identifier: GPL-2.0-or-later
#include "PackageKitClient.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <cassert>
#include <iostream>

using namespace tinexus::app_installer;

class MockPkTx : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PackageKit.Transaction")
public:
    explicit MockPkTx(QDBusConnection bus, QString path, QObject* parent = nullptr)
        : QObject(parent), m_bus(bus), m_path(std::move(path)) {}

    QStringList hintsReceived;
    QStringList callOrder;
    QString mode{"ok"}; // "ok" | "cancel" | "auth_fail"

public slots:
    void SetHints(const QStringList& hints) {
        hintsReceived = hints;
        callOrder.append(QStringLiteral("SetHints"));
    }

    void InstallFiles(qulonglong /*flags*/, const QStringList& /*paths*/) {
        callOrder.append(QStringLiteral("InstallFiles"));
        QTimer::singleShot(10, this, [this]() {
            if (mode == QLatin1String("cancel")) {
                emit ErrorCode(17u, QStringLiteral("Transaction cancelled by user"));
                emit Finished(3u, 5u);
            } else if (mode == QLatin1String("auth_fail")) {
                emit ErrorCode(48u, QStringLiteral("Failed to obtain authentication."));
                emit Finished(2u, 5u);
            } else {
                emit Finished(1u, 5u);
            }
        });
    }

    void Resolve(qulonglong /*filter*/, const QStringList& pkgs) {
        callOrder.append(QStringLiteral("Resolve"));
        const QString pkg = pkgs.isEmpty() ? QStringLiteral("demo") : pkgs.first();
        QTimer::singleShot(10, this, [this, pkg]() {
            emit Package(1u, pkg + QStringLiteral(";1.0;amd64;installed"), QStringLiteral("Demo"));
            emit Finished(1u, 2u);
        });
    }

    void RemovePackages(qulonglong /*flags*/, const QStringList& /*ids*/, bool /*allowDeps*/, bool /*autoremove*/) {
        callOrder.append(QStringLiteral("RemovePackages"));
        QTimer::singleShot(10, this, [this]() {
            if (mode == QLatin1String("auth_fail")) {
                emit ErrorCode(48u, QStringLiteral("uid 1000 failed to obtain auth"));
                emit Finished(2u, 5u);
            } else {
                emit Finished(1u, 5u);
            }
        });
    }

    void Cancel() {}

signals:
    void ItemProgress(const QString& itemId, uint status, uint percentage);
    void Package(uint info, const QString& packageId, const QString& summary);
    void ErrorCode(uint code, const QString& details);
    void Finished(uint exitCode, uint runtimeMs);

private:
    QDBusConnection m_bus;
    QString m_path;
};

class MockPkDaemon : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PackageKit")
public:
    explicit MockPkDaemon(QDBusConnection bus, QObject* parent = nullptr)
        : QObject(parent), m_bus(bus) {}

    QList<MockPkTx*> txs;
    QString nextMode{"ok"};

public slots:
    QDBusObjectPath CreateTransaction() {
        const QString path = QStringLiteral("/tx/%1").arg(++m_seq);
        auto* tx = new MockPkTx(m_bus, path, this);
        tx->mode = nextMode;
        const bool reg = m_bus.registerObject(path, tx, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
        assert(reg);
        txs.append(tx);
        return QDBusObjectPath(path);
    }

private:
    QDBusConnection m_bus;
    int m_seq{0};
};

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    // 1. Direct message formatter tests
    {
        bool cancelled = false;
        const QString m1 = PackageKitClient::formatErrorMessage(17u, 3u, QString(), cancelled);
        assert(cancelled);
        assert(m1.contains(QLatin1String("cancelled"), Qt::CaseInsensitive));

        const QString m2 = PackageKitClient::formatErrorMessage(48u, 2u, QStringLiteral("uid 1000 failed to obtain auth"), cancelled);
        assert(!cancelled);
        assert(m2.contains(QLatin1String("password"), Qt::CaseInsensitive));

        const QString m3 = PackageKitClient::formatErrorMessage(0u, 2u, QStringLiteral("polkit request dismissed"), cancelled);
        assert(cancelled);
        assert(m3.contains(QLatin1String("cancelled"), Qt::CaseInsensitive));
    }

    // 2. Private session D-Bus mock verifying SetHints(["interactive=true"]) ordering
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        std::cerr << "FAIL: Run under dbus-run-session\n";
        return 1;
    }
    assert(bus.registerService(QStringLiteral("org.freedesktop.PackageKit")));
    MockPkDaemon daemon(bus);
    assert(bus.registerObject(QStringLiteral("/org/freedesktop/PackageKit"), &daemon, QDBusConnection::ExportAllSlots));

    PackageKitClient client;
    client.setBusConnection(bus);

    auto runWait = [&](auto fn) {
        QEventLoop loop;
        bool called = false;
        bool outOk = false;
        bool outCancelled = false;
        QString outErr;
        fn([&](bool ok, bool cancelled, const QString& err) {
            called = true;
            outOk = ok;
            outCancelled = cancelled;
            outErr = err;
            loop.quit();
        });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        if (!called) loop.exec();
        assert(called);
        return std::tuple{outOk, outCancelled, outErr};
    };

    // Case A: InstallFiles sends SetHints(["interactive=true"]) BEFORE InstallFiles
    daemon.nextMode = QStringLiteral("ok");
    auto [okA, canA, errA] = runWait([&](auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), {}, done);
    });
    assert(okA && !canA && errA.isEmpty());
    assert(daemon.txs.size() == 1);
    assert(daemon.txs.last()->callOrder == QStringList({QStringLiteral("SetHints"), QStringLiteral("InstallFiles")}));
    assert(daemon.txs.last()->hintsReceived.contains(QStringLiteral("interactive=true")));

    // Case B: Cancelled auth returns clear message
    daemon.nextMode = QStringLiteral("cancel");
    auto [okB, canB, errB] = runWait([&](auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), {}, done);
    });
    assert(!okB && canB);
    assert(errB.contains(QLatin1String("cancelled"), Qt::CaseInsensitive));

    // Case C: Wrong password / auth failure returns clear password message
    daemon.nextMode = QStringLiteral("auth_fail");
    auto [okC, canC, errC] = runWait([&](auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), {}, done);
    });
    assert(!okC && !canC);
    assert(errC.contains(QLatin1String("password"), Qt::CaseInsensitive));

    // Case D: RemovePackages resolves bare name AND sends SetHints(["interactive=true"]) BEFORE RemovePackages
    daemon.nextMode = QStringLiteral("ok");
    auto [okD, canD, errD] = runWait([&](auto done) {
        client.removePackage(QStringLiteral("demo-pkg"), {}, done);
    });
    assert(okD && !canD && errD.isEmpty());
    assert(daemon.txs.size() == 5);
    assert(daemon.txs[3]->callOrder == QStringList({QStringLiteral("Resolve")}));
    assert(daemon.txs[4]->callOrder == QStringList({QStringLiteral("SetHints"), QStringLiteral("RemovePackages")}));
    assert(daemon.txs[4]->hintsReceived.contains(QStringLiteral("interactive=true")));

    std::cout << "PASS: test_packagekit_client (SetHints interactive=true before InstallFiles & RemovePackages, cancel/auth_fail messages, Resolve flow)\n";
    return 0;
}

#include "test_packagekit_client.moc"
