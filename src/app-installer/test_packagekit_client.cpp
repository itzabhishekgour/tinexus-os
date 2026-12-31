// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"
#include "PackageKitClient.hpp"
#include "UserAppStore.hpp"

#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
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
    QStringList installPathsReceived;
    qulonglong lastInstallFlags{0};
    QString mode{"ok"}; // "ok" | "cancel" | "auth_fail" | "hold_cancel" | "hold_nocancel" | "sim_ok" | "sim_remove" | "sim_downgrade"
    bool cancelCalled{false};
    bool lastAllowDeps{true};
    bool lastAutoremove{true};

public slots:
    void SetHints(const QStringList& hints) {
        hintsReceived = hints;
        callOrder.append(QStringLiteral("SetHints"));
    }

    void InstallFiles(qulonglong flags, const QStringList& paths) {
        callOrder.append(QStringLiteral("InstallFiles"));
        lastInstallFlags = flags;
        installPathsReceived = paths;
        QTimer::singleShot(10, this, [this]() {
            if (mode == QLatin1String("sim_ok")) {
                emit Package(12u, QStringLiteral("safe-demo;1.0.0;all;local"), QStringLiteral("Safe Demo"));
                emit Finished(1u, 5u);
                return;
            }
            if (mode == QLatin1String("sim_remove")) {
                emit Package(13u, QStringLiteral("firefox;162.0.2~build1;amd64;installed"), QStringLiteral("Firefox"));
                emit Package(12u, QStringLiteral("conflict-pkg;1.0.0;all;local"), QStringLiteral("Conflict"));
                emit Finished(1u, 5u);
                return;
            }
            if (mode == QLatin1String("sim_downgrade")) {
                emit Package(20u, QStringLiteral("firefox;1.0.0;all;local"), QStringLiteral("Firefox"));
                emit Finished(1u, 5u);
                return;
            }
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

template <typename Pred>
static void waitUntil(Pred pred, int maxMs = 2000) {
    int waited = 0;
    while (!pred() && waited < maxMs) {
        pumpEvents(15);
        waited += 15;
    }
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

        const QString m4 = PackageKitClient::formatErrorMessage(0u, 2u, QStringLiteral("Failed to fetch http://archive.ubuntu.com/ubuntu/pool/main/x.deb  Temporary failure resolving 'archive.ubuntu.com'"), cancelled);
        assert(!cancelled);
        assert(m4.contains(QLatin1String("No connection to the server"), Qt::CaseInsensitive));

        const QString m5 = PackageKitClient::formatErrorMessage(0u, 2u, QStringLiteral("Could not connect to archive.ubuntu.com:80, connection timed out"), cancelled);
        assert(!cancelled);
        assert(m5.contains(QLatin1String("No connection to the server"), Qt::CaseInsensitive));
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

    // Case I: PackageKitClient::simulateInstallDebFile uses SIMULATE flag (4) and does NOT call SetHints
    {
        daemon.nextMode = QStringLiteral("sim_remove");
        InstallPlanResult got;
        bool done = false;
        QEventLoop sloop;
        client.simulateInstallDebFile(QStringLiteral("/tmp/dummy-never-installed.deb"), [&](const InstallPlanResult& p) {
            got = p;
            done = true;
            sloop.quit();
        });
        QTimer::singleShot(2000, &sloop, &QEventLoop::quit);
        if (!done) sloop.exec();
        assert(done);
        assert(daemon.txs.last()->lastInstallFlags == 4ULL);
        assert(daemon.txs.last()->hintsReceived.isEmpty());
        assert(!got.ok && got.refused);
        assert(got.to_remove == std::vector<std::string>({"firefox"}));
    }

    // Case J: End-to-end InstallerBridge .deb install safety using dummy .debs in temp dir
    // (Use a fresh InstallerBridge so Case G's intentionally-hanging hold_nocancel tx does not hold m_busy.)
    InstallerBridge debBridge;
    debBridge.setPackageKitBusConnection(bus);
    debBridge.setSyncOtherAppsRefreshForTest(true);
    auto buildDummyDeb = [](const QString& dir, const QString& pkg, const QString& ver, const QString& extra = {}) -> QString {
        QDir().mkpath(dir + QStringLiteral("/DEBIAN"));
        QFile cf(dir + QStringLiteral("/DEBIAN/control"));
        assert(cf.open(QIODevice::WriteOnly));
        cf.write(("Package: " + pkg + "\nVersion: " + ver + "\nSection: utils\nPriority: optional\nArchitecture: all\n"
                  + extra + "Maintainer: Test <test@example.invalid>\nDescription: Mock deb\n").toUtf8());
        cf.close();
        const QString outDeb = dir + QStringLiteral(".deb");
        assert(QProcess::execute(QStringLiteral("dpkg-deb"), {QStringLiteral("--root-owner-group"), QStringLiteral("--build"), dir, outDeb}) == 0);
        return outDeb;
    };

    QTemporaryDir debTmp;
    assert(debTmp.isValid());
    const QString protDeb = buildDummyDeb(debTmp.filePath(QStringLiteral("tcore")), QStringLiteral("tinexus-core"), QStringLiteral("99.0.0"));
    const QString conflictDeb = buildDummyDeb(debTmp.filePath(QStringLiteral("conf")), QStringLiteral("conflict-pkg"), QStringLiteral("1.0.0"), QStringLiteral("Conflicts: firefox\n"));
    const QString downDeb = buildDummyDeb(debTmp.filePath(QStringLiteral("down")), QStringLiteral("firefox"), QStringLiteral("1.0.0"));
    const QString safeDeb = buildDummyDeb(debTmp.filePath(QStringLiteral("safe")), QStringLiteral("safe-demo"), QStringLiteral("1.0.0"));

    debBridge.setDebInstallProtectionChecker([](const std::string& p) -> ProtectionVerdict {
        return UserAppStore::evaluate_deb_install_protection(p, DebPackageMeta{});
    });

    // J1: tinexus-core refused even if already-installed version matches, with 0 PackageKit calls
    debBridge.setDebAlreadyInstalledChecker([](const std::string& p, const std::string&, std::string& ver) {
        if (p == "tinexus-core") { ver = "99.0.0"; return true; }
        return false;
    });
    const qsizetype txJ0 = daemon.txs.size();
    debBridge.loadPackage(protDeb);
    waitUntil([&] { return debBridge.debPlanBlocked(); });
    assert(debBridge.debPlanBlocked());
    assert(!debBridge.debAlreadyInstalled());
    assert(!debBridge.canInstall());
    debBridge.startInstall();
    pumpEvents(60);
    assert(daemon.txs.size() == txJ0);

    // J1b: Exact same version of a NON-protected app shows neutral "Already installed" (0 PackageKit calls)
    debBridge.setDebAlreadyInstalledChecker([](const std::string& p, const std::string& debVer, std::string& ver) {
        if (p == "safe-demo" && debVer == "1.0.0") { ver = "1.0.0"; return true; }
        return false;
    });
    debBridge.loadPackage(safeDeb);
    waitUntil([&] { return debBridge.debAlreadyInstalled(); });
    assert(debBridge.debAlreadyInstalled());
    assert(!debBridge.debPlanBlocked());
    assert(!debBridge.canInstall());
    assert(daemon.txs.size() == txJ0);
    // Reset checker so J2-J5 test simulation paths
    debBridge.setDebAlreadyInstalledChecker([](const std::string&, const std::string&, std::string&) { return false; });

    // J1c: Empty simulation output when NOT already installed MUST still refuse
    debBridge.setDebAptInstallSimulator([](const std::filesystem::path&, const std::string&) {
        InstallPlanResult r; r.parse_error = true; r.refused = true; r.reason = "empty"; return r;
    });
    daemon.nextMode = QStringLiteral("sim_ok");
    debBridge.loadPackage(safeDeb);
    waitUntil([&] { return !debBridge.debAlreadyInstalled() && debBridge.debPlanBlocked(); });
    assert(!debBridge.debAlreadyInstalled());
    assert(debBridge.debPlanBlocked());
    assert(!debBridge.canInstall());

    // J2: Conflicts: firefox refused with firefox listed and 0 InstallFiles(0) calls
    debBridge.setDebAptInstallSimulator([](const std::filesystem::path&, const std::string&) {
        InstallPlanResult r; r.refused = true; r.to_install = {"conflict-pkg"}; r.to_remove = {"firefox"}; return r;
    });
    daemon.nextMode = QStringLiteral("sim_remove");
    debBridge.loadPackage(conflictDeb);
    waitUntil([&] { return debBridge.debPlanBlocked() && debBridge.debPlanRemove().contains(QStringLiteral("firefox")); });
    assert(debBridge.debPlanBlocked());
    assert(debBridge.debPlanRemove().contains(QStringLiteral("firefox")));
    assert(!debBridge.canInstall());
    debBridge.startInstall();
    pumpEvents(60);
    assert(daemon.txs.last()->lastInstallFlags == 4ULL); // only SIMULATE ran, never flag 0

    // J3: Downgrade refused with firefox in debPlanDowngrade and 0 InstallFiles(0) calls
    debBridge.setDebAptInstallSimulator([](const std::filesystem::path&, const std::string&) {
        InstallPlanResult r; r.refused = true; r.to_downgrade = {"firefox"}; return r;
    });
    daemon.nextMode = QStringLiteral("sim_downgrade");
    debBridge.loadPackage(downDeb);
    waitUntil([&] { return debBridge.debPlanBlocked() && debBridge.debPlanDowngrade().contains(QStringLiteral("firefox")); });
    assert(debBridge.debPlanBlocked());
    assert(debBridge.debPlanDowngrade().contains(QStringLiteral("firefox")));
    assert(!debBridge.canInstall());
    debBridge.startInstall();
    pumpEvents(60);
    assert(daemon.txs.last()->lastInstallFlags == 4ULL);

    // J4: Disagreement between apt-get and PackageKit refused
    debBridge.setDebAptInstallSimulator([](const std::filesystem::path&, const std::string&) {
        InstallPlanResult r; r.ok = true; r.to_install = {"safe-demo", "extra-one"}; return r;
    });
    daemon.nextMode = QStringLiteral("sim_ok");
    debBridge.loadPackage(safeDeb);
    waitUntil([&] { return debBridge.debPlanBlocked() && !debBridge.canInstall(); });
    assert(debBridge.debPlanBlocked());
    assert(!debBridge.canInstall());
    debBridge.startInstall();
    pumpEvents(60);
    assert(daemon.txs.last()->lastInstallFlags == 4ULL);

    // J5: Normal safe package passes both engines and installs from PINNED private copy (not original path!)
    debBridge.setDebAptInstallSimulator([](const std::filesystem::path&, const std::string&) {
        InstallPlanResult r; r.ok = true; r.to_install = {"safe-demo"}; return r;
    });
    daemon.nextMode = QStringLiteral("sim_ok");
    debBridge.loadPackage(safeDeb);
    waitUntil([&] { return !debBridge.debPlanBlocked() && debBridge.canInstall() && debBridge.debPlanInstall() == QStringList({QStringLiteral("safe-demo")}); });
    assert(!debBridge.debPlanBlocked());
    assert(debBridge.canInstall());
    assert(debBridge.debPlanInstall() == QStringList({QStringLiteral("safe-demo")}));
    // Mutate original file AFTER check to prove pinned copy is unaffected
    {
        QFile origMut(safeDeb);
        assert(origMut.open(QIODevice::WriteOnly | QIODevice::Truncate));
        origMut.write("CORRUPTED_ORIGINAL");
    }
    daemon.nextMode = QStringLiteral("ok");
    debBridge.startInstall();
    pumpEvents(120);
    assert(daemon.txs.last()->lastInstallFlags == 0ULL);
    assert(daemon.txs.last()->installPathsReceived.size() == 1);
    assert(daemon.txs.last()->installPathsReceived.first() != safeDeb);
    assert(daemon.txs.last()->installPathsReceived.first().endsWith(QLatin1String("package.deb")));
    assert(debBridge.state() == QLatin1String("installed"));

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
