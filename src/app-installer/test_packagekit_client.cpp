// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"
#include "PackageKitClient.hpp"
#include "UserAppStore.hpp"

#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <QtGui/QGuiApplication>
#include <cassert>
#include <cstdlib>
#include <iostream>

using namespace tinexus::app_installer;

class MockPkTx : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PackageKit.Transaction")
    Q_PROPERTY(bool AllowCancel READ allowCancel)
public:
    explicit MockPkTx(QDBusConnection bus, QString path, QObject* parent = nullptr)
        : QObject(parent), m_bus(bus), m_path(std::move(path)) {}

    bool allowCancel() const { return m_allowCancel; }
    void setAllowCancel(bool allowed) {
        m_allowCancel = allowed;
        QDBusMessage sig = QDBusMessage::createSignal(
            m_path,
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("PropertiesChanged"));
        QVariantMap changed;
        changed.insert(QStringLiteral("AllowCancel"), allowed);
        sig << QStringLiteral("org.freedesktop.PackageKit.Transaction")
            << changed
            << QStringList{};
        m_bus.send(sig);
    }

    QStringList hintsReceived;
    QStringList callOrder;
    QString mode{"ok"}; // "ok" | "cancel" | "auth_fail" | "hold_cancel" | "hold_nocancel"
    bool cancelCalled{false};
    bool lastAllowDeps{true};
    bool lastAutoremove{true};

public slots:
    void SetHints(const QStringList& hints) {
        hintsReceived = hints;
        callOrder.append(QStringLiteral("SetHints"));
    }

    void InstallFiles(qulonglong /*flags*/, const QStringList& /*paths*/) {
        callOrder.append(QStringLiteral("InstallFiles"));
        QTimer::singleShot(10, this, [this]() {
            emit ItemProgress(QStringLiteral("demo;1.0;amd64;local"), 1u, 45u);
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

    void RemovePackages(qulonglong /*flags*/, const QStringList& /*ids*/, bool allowDeps, bool autoremove) {
        callOrder.append(QStringLiteral("RemovePackages"));
        lastAllowDeps = allowDeps;
        lastAutoremove = autoremove;
        if (mode == QLatin1String("hold_cancel")) {
            QTimer::singleShot(10, this, [this]() {
                emit ItemProgress(QStringLiteral("demo;1.0;amd64;installed"), 1u, 30u);
            });
            return;
        }
        if (mode == QLatin1String("hold_nocancel")) {
            QTimer::singleShot(10, this, [this]() {
                emit ItemProgress(QStringLiteral("demo;1.0;amd64;installed"), 1u, 60u);
                setAllowCancel(false);
            });
            return;
        }
        QTimer::singleShot(10, this, [this]() {
            emit ItemProgress(QStringLiteral("demo;1.0;amd64;installed"), 1u, 50u);
            if (mode == QLatin1String("auth_fail")) {
                emit ErrorCode(48u, QStringLiteral("uid 1000 failed to obtain auth"));
                emit Finished(2u, 5u);
            } else {
                emit Finished(1u, 5u);
            }
        });
    }

    void Cancel() {
        cancelCalled = true;
        callOrder.append(QStringLiteral("Cancel"));
        QTimer::singleShot(5, this, [this]() {
            emit ErrorCode(17u, QStringLiteral("Transaction cancelled by user"));
            emit Finished(3u, 5u);
        });
    }

signals:
    void ItemProgress(const QString& itemId, uint status, uint percentage);
    void Package(uint info, const QString& packageId, const QString& summary);
    void ErrorCode(uint code, const QString& details);
    void Finished(uint exitCode, uint runtimeMs);

private:
    QDBusConnection m_bus;
    QString m_path;
    bool m_allowCancel{true};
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
        const bool reg = m_bus.registerObject(path, tx,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties);
        (void)reg;
        assert(reg);
        txs.append(tx);
        return QDBusObjectPath(path);
    }

private:
    QDBusConnection m_bus;
    int m_seq{0};
};

static void pumpEvents(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmpHome;
    assert(tmpHome.isValid());
    qputenv("HOME", tmpHome.path().toUtf8());
    qputenv("XDG_DATA_HOME", tmpHome.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_CONFIG_HOME", tmpHome.filePath(QStringLiteral("cfg")).toUtf8());

    QGuiApplication app(argc, argv);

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

    // 2. Private session D-Bus mock verifying SetHints, progress text, AllowCancel & Cancel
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
        QStringList statuses;
        fn([&](int /*pct*/, const QString& s) { statuses.append(s); },
           [&](bool ok, bool cancelled, const QString& err) {
               called = true;
               outOk = ok;
               outCancelled = cancelled;
               outErr = err;
               loop.quit();
           });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        if (!called) loop.exec();
        assert(called);
        return std::tuple{outOk, outCancelled, outErr, statuses};
    };

    // Case A: InstallFiles sends SetHints(["interactive=true"]) BEFORE InstallFiles & emits Installing message
    daemon.nextMode = QStringLiteral("ok");
    auto [okA, canA, errA, stA] = runWait([&](auto prog, auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), prog, done);
    });
    assert(okA && !canA && errA.isEmpty());
    assert(daemon.txs.size() == 1);
    assert(daemon.txs.last()->callOrder == QStringList({QStringLiteral("SetHints"), QStringLiteral("InstallFiles")}));
    assert(daemon.txs.last()->hintsReceived.contains(QStringLiteral("interactive=true")));
    assert(stA.contains(QStringLiteral("Installing package...")));

    // Case B: Cancelled auth returns clear message
    daemon.nextMode = QStringLiteral("cancel");
    auto [okB, canB, errB, stB] = runWait([&](auto prog, auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), prog, done);
    });
    assert(!okB && canB);
    assert(errB.contains(QLatin1String("cancelled"), Qt::CaseInsensitive));

    // Case C: Wrong password / auth failure returns clear password message
    daemon.nextMode = QStringLiteral("auth_fail");
    auto [okC, canC, errC, stC] = runWait([&](auto prog, auto done) {
        client.installDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), prog, done);
    });
    assert(!okC && !canC);
    assert(errC.contains(QLatin1String("password"), Qt::CaseInsensitive));

    // Case D: RemovePackages resolves bare name, sends SetHints BEFORE RemovePackages, emits "Removing package..." (never "Installing...")
    daemon.nextMode = QStringLiteral("ok");
    auto [okD, canD, errD, stD] = runWait([&](auto prog, auto done) {
        client.removePackage(QStringLiteral("demo-pkg"), prog, done);
    });
    assert(okD && !canD && errD.isEmpty());
    assert(daemon.txs.size() == 5);
    assert(daemon.txs[3]->callOrder == QStringList({QStringLiteral("Resolve")}));
    assert(daemon.txs[4]->callOrder == QStringList({QStringLiteral("SetHints"), QStringLiteral("RemovePackages")}));
    assert(daemon.txs[4]->hintsReceived.contains(QStringLiteral("interactive=true")));
    assert(stD.contains(QStringLiteral("Removing package...")));
    assert(!stD.contains(QStringLiteral("Installing package...")));

    // Case E: End-to-end InstallerBridge .deb uninstall from Applications page:
    //   - heading is "Uninstalling DemoDeb..." (not "Installing...")
    //   - statusText is "Removing package..."
    //   - cancelOperation() actually invokes PackageKit Cancel!
    PackageInfo fakeDeb;
    fakeDeb.kind = PackageKind::DebPackage;
    fakeDeb.display_name = "DemoDeb";
    fakeDeb.deb_package = "demodeb";
    fakeDeb.version = "1.0.0";
    fakeDeb.source_path = "/tmp/dummy-never-installed.deb";
    std::string recErr;
    assert(UserAppStore::record_deb_install(fakeDeb, recErr));

    InstallerBridge bridge;
    bridge.setPackageKitBusConnection(bus);
    bridge.setSyncOtherAppsRefreshForTest(true);
    bridge.setDebProtectionChecker([](const std::string& pkg) -> ProtectionVerdict {
        if (pkg == "tinexus-core") return {true, "Tinexus platform package"};
        return {false, {}};
    });
    bridge.setDebSimulationRunner([](const std::string& pkg) -> RemovalSimulationResult {
        if (pkg == "risky-app") {
            return {false, true, {"risky-app", "important-dep"}, {}, "Refused: removing risky-app would also affect other packages (remove: important-dep)."};
        }
        return {true, false, {pkg}, {}, {}};
    });
    bridge.setOtherAppsProvider([](const std::vector<InstalledAppRecord>&) -> std::vector<OtherAppRecord> {
        OtherAppRecord prot;
        prot.desktop_id = "tinexus-core.desktop";
        prot.name = "Tinexus Core";
        prot.source_kind = "deb";
        prot.deb_package = "tinexus-core";
        prot.is_protected = true;
        prot.protected_reason = "Tinexus platform package";
        prot.can_open = true;
        prot.can_uninstall = false;

        OtherAppRecord risky;
        risky.desktop_id = "risky-app.desktop";
        risky.name = "Risky App";
        risky.source_kind = "deb";
        risky.deb_package = "risky-app";
        risky.can_open = true;
        risky.can_uninstall = true;

        OtherAppRecord safe;
        safe.desktop_id = "safe-app.desktop";
        safe.name = "Safe App";
        safe.source_kind = "deb";
        safe.deb_package = "safe-app";
        safe.can_open = true;
        safe.can_uninstall = true;
        return {prot, risky, safe};
    });
    bridge.showApplicationsPage();
    assert(bridge.state() == QLatin1String("apps"));
    assert(bridge.otherApps().size() == 3);

    // Case E: Protected & multi-package simulation refusal must NOT call PackageKit at all
    const qsizetype txBeforeRefusals = daemon.txs.size();
    bridge.requestOtherDebUninstall(QStringLiteral("tinexus-core.desktop"));
    assert(bridge.confirmUninstallBlocked());
    bridge.confirmUninstall();
    assert(daemon.txs.size() == txBeforeRefusals);
    bridge.cancelUninstallConfirm();

    bridge.requestOtherDebUninstall(QStringLiteral("risky-app.desktop"));
    assert(bridge.confirmUninstallBlocked());
    assert(bridge.confirmUninstallPackages().contains(QStringLiteral("risky-app")));
    assert(bridge.confirmUninstallPackages().contains(QStringLiteral("important-dep")));
    bridge.confirmUninstall();
    assert(daemon.txs.size() == txBeforeRefusals);
    bridge.cancelUninstallConfirm();

    // Safe Other .deb app passes simulation and calls PackageKit with allowDeps=false, autoremove=false
    daemon.nextMode = QStringLiteral("ok");
    bridge.requestOtherDebUninstall(QStringLiteral("safe-app.desktop"));
    assert(!bridge.confirmUninstallBlocked());
    assert(bridge.confirmUninstallPackages() == QStringList({QStringLiteral("safe-app")}));
    bridge.confirmUninstall();
    pumpEvents(80);
    assert(daemon.txs.size() == txBeforeRefusals + 2);
    assert(!daemon.txs.last()->lastAllowDeps);
    assert(!daemon.txs.last()->lastAutoremove);
    assert(bridge.state() == QLatin1String("apps"));

    // Case F: End-to-end InstallerBridge .deb uninstall from Applications page:
    //   - heading is "Uninstalling DemoDeb..." (not "Installing...")
    //   - statusText is "Removing package..."
    //   - cancelOperation() actually invokes PackageKit Cancel!
    daemon.nextMode = QStringLiteral("hold_cancel");
    bridge.requestUninstall(QStringLiteral("deb-demodeb"));
    assert(!bridge.confirmUninstallBlocked());
    bridge.confirmUninstall();
    assert(bridge.state() == QLatin1String("progress"));
    assert(bridge.progressTitle() == QLatin1String("Uninstalling DemoDeb..."));
    assert(bridge.canCancelOperation());
    pumpEvents(60);
    assert(bridge.statusText() == QLatin1String("Removing package..."));
    bridge.cancelOperation();
    pumpEvents(80);
    assert(daemon.txs.last()->cancelCalled);
    assert(bridge.state() == QLatin1String("failed"));
    assert(bridge.failedTitle() == QLatin1String("Uninstall Cancelled"));

    // Case G: When PackageKit sets AllowCancel=false, bridge disables Cancel and does NOT call Cancel
    daemon.nextMode = QStringLiteral("hold_nocancel");
    bridge.showApplicationsPage();
    bridge.requestUninstall(QStringLiteral("deb-demodeb"));
    bridge.confirmUninstall();
    pumpEvents(80);
    assert(!bridge.canCancelOperation());
    bridge.cancelOperation();
    pumpEvents(40);
    assert(!daemon.txs.last()->cancelCalled);

    // Case H: Verify progressTitle matches Installing and Extracting actions
    bridge.applyPreviewState(QStringLiteral("progress"), true);
    assert(bridge.progressTitle() == QLatin1String("Installing Sample Studio..."));
    // Extract-only on missing file fails cleanly without altering real files; verify title transitions.
    QTemporaryDir extDir;
    assert(extDir.isValid());
    const QString dummyTar = extDir.filePath(QStringLiteral("dummy.tar.gz"));
    {
        QFile f(dummyTar);
        assert(f.open(QIODevice::WriteOnly));
        f.write("not-a-tar");
    }
    bridge.loadPackage(dummyTar);
    pumpEvents(80);
    bridge.setAppName(QStringLiteral("Archive Demo"));
    bridge.startExtractOnly(extDir.path());
    assert(bridge.progressTitle() == QLatin1String("Extracting Archive Demo..."));
    pumpEvents(80);

    std::cout << "PASS: test_packagekit_client (SetHints, Installing/Removing/Extracting text, AllowCancel disabling, bridge .deb uninstall Cancel)\n";
    return 0;
}

#include "test_packagekit_client.moc"
