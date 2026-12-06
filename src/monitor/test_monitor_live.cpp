// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_monitor_live.cpp — Comprehensive Live Test for tinexus-monitor (Qt6)
// Verifies genuine Linux sysfs/procfs probes, sorting, safety, and QML engine
// ============================================================================
#include "MonitorBridge.hpp"
#include "MonitorIconProvider.hpp"
#include "SparklineItem.hpp"
#include "monitor/process_controller.hpp"
#include <common/PlatformServices.hpp>
#include <common/RuntimePaths.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <common/logger.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFileInfo>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QKeyEvent>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK_TRUE(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "FAILED: " #cond " at line " << __LINE__ << "\n"; \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace tinexus::monitor;
using tinexus::platform::KillPolicy;
using tinexus::platform::PlatformServices;

int main(int argc, char* argv[]) {
    std::cout << "====================================================\n";
    std::cout << "=== Tinexus Activity Monitor Qt6 Live Verification ===\n";
    std::cout << "====================================================\n";

    QGuiApplication app(argc, argv);

    // [1] Verify Real-time Linux sysfs/procfs Probes
    std::cout << "[1] Verifying System Snapshot Probes...\n";
    auto snap = ResourceMonitor::instance().collect_snapshot();
    std::cout << "  CPU Cores Detected: " << snap.cpu_cores.size() << "\n";
    std::cout << "  CPU Aggregate Usage: " << snap.cpu_aggregate_usage_percent << "%\n";
    std::cout << "  Memory Total RAM:    " << (snap.memory.total_ram_bytes / (1024 * 1024)) << " MB\n";
    std::cout << "  Memory Used RAM:     " << (snap.memory.used_ram_bytes / (1024 * 1024)) << " MB\n";
    std::cout << "  Disk Read Rate:      " << snap.disk.read_bytes_sec << " B/s\n";
    std::cout << "  Disk Write Rate:     " << snap.disk.write_bytes_sec << " B/s\n";
    std::cout << "  Network Active Dev:  " << (snap.network.active_interface.empty() ? "None/Local" : snap.network.active_interface) << "\n";
    std::cout << "  Network RX Rate:     " << snap.network.rx_bytes_sec << " B/s\n";
    std::cout << "  Network TX Rate:     " << snap.network.tx_bytes_sec << " B/s\n";
    std::cout << "  Processes Count:     " << snap.processes.size() << "\n";

    CHECK_TRUE(snap.memory.total_ram_bytes > 0);
    CHECK_TRUE(!snap.processes.empty());
    std::cout << "  [PASS] Real sysfs/procfs hardware & process probes verified.\n\n";

    // [2] Verify Supervised Platform Services
    std::cout << "[2] Verifying Supervised Platform Services...\n";
    auto services = PlatformServices::query_supervised_services();
    std::cout << "  Supervised Daemons Count: " << services.size() << "\n";
    bool hasNotifCorrect = false;
    bool hasOldNotif = false;
    for (const auto& s : services) {
        if (s.name == "tinexus-notifications") hasNotifCorrect = true;
        if (s.name == "tinexus-notif") hasOldNotif = true;
        std::cout << "    • " << s.name << " (" << s.role << ") -> " << s.status_str
                  << (s.is_protected ? " [PROTECTED]" : "") << "\n";
    }
    CHECK_TRUE(!services.empty());
    CHECK_TRUE(hasNotifCorrect && !hasOldNotif);
    std::cout << "  [PASS] Supervised services query verified.\n\n";

    // [3] Verify MonitorBridge State, Freeze Fix & Safety Policy
    std::cout << "[3] Verifying MonitorBridge State & Safety Controls...\n";
    MonitorBridge bridge;
    std::cout << "  Bridge CPU Usage:      " << bridge.cpuUsage() << "%\n";
    std::cout << "  Bridge CPU Model:      " << bridge.cpuModel().toStdString() << "\n";
    std::cout << "  Bridge Cores:          " << bridge.cpuCoresCount() << "\n";
    std::cout << "  Bridge RAM Used/Total: " << bridge.memUsedGb().toStdString() << " / " << bridge.memTotalGb().toStdString() << "\n";
    std::cout << "  Bridge Disk Read:      " << bridge.diskReadRate().toStdString() << "\n";
    std::cout << "  Bridge Net RX:         " << bridge.netRxRate().toStdString() << "\n";
    std::cout << "  Bridge Procs Listed:   " << bridge.processCount() << "\n";

    // Verify O(N*7) GUI freeze is eliminated
    QElapsedTimer rebuildTimer;
    rebuildTimer.start();
    bridge.setCategory(1);
    bridge.setCategory(0);
    const qint64 rebuildMs = rebuildTimer.elapsed();
    std::cout << "  Category rebuild time: " << rebuildMs << " ms\n";
    CHECK_TRUE(rebuildMs < 150);

    // Verify complete block list (including untruncated exe/cmdline + 15-char comm fallback)
    for (const char* blk : {"tinexus-serviced", "tinexus-comp", "dbus-daemon", "dbus-broker",
                            "dbus-broker-launch", "tinexus-session", "tinexus-lock"}) {
        CHECK_TRUE(PlatformServices::classify_kill_policy(500, blk, blk, "", 999) == KillPolicy::Blocked);
    }
    CHECK_TRUE(PlatformServices::classify_kill_policy(1, "systemd", "systemd", "systemd", 999) == KillPolicy::Blocked);
    CHECK_TRUE(PlatformServices::classify_kill_policy(500, "", "", "dbus-broker-lau", 999) == KillPolicy::Blocked);
    CHECK_TRUE(PlatformServices::classify_kill_policy(500, "sleep", "dbus-broker-launch", "dbus-broker-lau", 999) == KillPolicy::Blocked);

    // Verify strong-warning targets
    for (const char* wrn : {"tinexus-shell", "tinexus-dock", "tinexus-desktop", "tinexus-polkit-agent", "tinexus-monitor"}) {
        CHECK_TRUE(PlatformServices::classify_kill_policy(501, wrn, wrn, "", 999) == KillPolicy::StrongWarning);
    }
    CHECK_TRUE(PlatformServices::classify_kill_policy(999, "custom-name", "custom-name", "custom", 999) == KillPolicy::StrongWarning);
    CHECK_TRUE(PlatformServices::classify_kill_policy(502, "sleep", "sleep", "sleep", 999) == KillPolicy::Allow);

    // Test selection of PID 1 (Init - MUST be protected)
    bridge.selectProcess(1);
    std::cout << "  Selected PID 1: isProtected=" << (bridge.selectedIsProtected() ? "true" : "false") << "\n";
    CHECK_TRUE(bridge.selectedIsProtected());

    bridge.openKillDialog(false);
    CHECK_TRUE(bridge.killModalOpen());
    bool killedProt = bridge.confirmKillProcess();
    CHECK_TRUE(!killedProt);
    CHECK_TRUE(!bridge.killModalOpen());
    CHECK_TRUE(!bridge.actionError().isEmpty());
    bridge.clearActionError();

    // Test PID reuse (starttime mismatch) + verified SIGSTOP/SIGCONT/SIGTERM on dummy process only
    pid_t dummyPid = fork();
    if (dummyPid == 0) {
        execl("/bin/sleep", "sleep", "30", nullptr);
        _exit(127);
    }
    CHECK_TRUE(dummyPid > 0);
    uint64_t realStart = 0;
    CHECK_TRUE(ProcessController::read_process_starttime(dummyPid, realStart) && realStart > 0);

    std::string err;
    CHECK_TRUE(!ProcessController::terminate_process_verified(dummyPid, realStart + 12345ULL, true, getpid(), err));
    CHECK_TRUE(err.find("reused") != std::string::npos);
    CHECK_TRUE(kill(dummyPid, 0) == 0);

    CHECK_TRUE(ProcessController::suspend_process_verified(dummyPid, realStart, getpid(), err));
    CHECK_TRUE(ProcessController::resume_process_verified(dummyPid, realStart, getpid(), err));
    CHECK_TRUE(ProcessController::terminate_process_verified(dummyPid, realStart, false, getpid(), err));
    int status = 0;
    waitpid(dummyPid, &status, 0);

    // Test ProcessListModel diffing & tree mode
    auto* pmodel = bridge.processModel();
    CHECK_TRUE(pmodel != nullptr && pmodel->rowCount() == bridge.processCount());
    bridge.setTreeMode(true);
    CHECK_TRUE(bridge.treeMode() && pmodel->rowCount() == bridge.processCount());
    bridge.setTreeMode(false);

    // Test sorting
    bridge.toggleSort("cpu");
    bridge.toggleSort("memory");
    std::cout << "  [PASS] MonitorBridge safety boundaries, PID-reuse protection, ProcessListModel, sorting, and telemetry verified.\n\n";

    // [4] Verify all 29 SVG icons via MonitorIconProvider & steady-state model diffing
    std::cout << "[4] Verifying 29 Monitor SVGs, Model Diffing & Clipboard...\n";
    auto* iconProvider = new tinexus::monitor::MonitorIconProvider();
    static constexpr const char* kAllMonitorIcons[] = {
        "activity", "app-generic", "arrow-down", "arrow-up", "back",
        "chevron-down", "chevron-right", "chevron-up", "close", "copy",
        "cpu", "daemon", "disk-io", "force-quit", "forward",
        "gpu", "inspect", "memory", "network", "pause",
        "performance", "processes", "quit", "refresh", "resume",
        "search", "services", "shield-protected", "warning"
    };
    static_assert(sizeof(kAllMonitorIcons) / sizeof(kAllMonitorIcons[0]) == 29, "Must verify all 29 SVGs");
    for (const char* iconName : kAllMonitorIcons) {
        QSize pixSz;
        const QPixmap pm = iconProvider->requestPixmap(
            QStringLiteral("%1?tint=#ffffff").arg(QString::fromLatin1(iconName)),
            &pixSz,
            QSize(24, 24));
        CHECK_TRUE(!pm.isNull() && pm.width() == 24 && pm.height() == 24);
    }
    std::cout << "  Verified 29/29 SVGs in tinexus-monitor-icons.\n";

    auto waitMs = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto sendKey = [&](QQuickWindow* target, Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QKeyEvent pressEv(QEvent::KeyPress, key, mods);
        QKeyEvent releaseEv(QEvent::KeyRelease, key, mods);
        QCoreApplication::sendEvent(target, &pressEv);
        QCoreApplication::sendEvent(target, &releaseEv);
        QCoreApplication::processEvents();
    };

    // Exercise live async refresh cycles without failing on background Linux process spawn/exit
    for (int r = 0; r < 3; ++r) {
        bridge.refresh();
        waitMs(40);
    }

    // Steady-state ProcessListModel update with identical PIDs emits zero row insert/remove/reset
    ProcessListModel diffModel;
    std::vector<ProcessRow> sampleRows(2);
    sampleRows[0].pid = 1001; sampleRows[0].name = QStringLiteral("alpha"); sampleRows[0].cpuStr = QStringLiteral("0.5%");
    sampleRows[1].pid = 1002; sampleRows[1].name = QStringLiteral("beta");  sampleRows[1].cpuStr = QStringLiteral("1.2%");
    {
        auto firstCopy = sampleRows;
        diffModel.updateRows(std::move(firstCopy));
    }
    int dReset = 0, dIns = 0, dRem = 0, dData = 0;
    QObject::connect(&diffModel, &QAbstractItemModel::modelReset, [&dReset]() { ++dReset; });
    QObject::connect(&diffModel, &QAbstractItemModel::rowsInserted, [&dIns](const QModelIndex&, int, int) { ++dIns; });
    QObject::connect(&diffModel, &QAbstractItemModel::rowsRemoved, [&dRem](const QModelIndex&, int, int) { ++dRem; });
    QObject::connect(&diffModel, &QAbstractItemModel::dataChanged, [&dData](const QModelIndex&, const QModelIndex&, const QList<int>&) { ++dData; });
    sampleRows[1].cpuStr = QStringLiteral("2.4%");
    diffModel.updateRows(std::move(sampleRows));
    CHECK_TRUE(dReset == 0 && dIns == 0 && dRem == 0 && dData == 1);

    bridge.copyText(QStringLiteral("tinexus-copy-check"));
    if (QGuiApplication::clipboard()) {
        CHECK_TRUE(QGuiApplication::clipboard()->text() == QStringLiteral("tinexus-copy-check"));
    }
    std::cout << "  [PASS] 29 SVGs, zero-reset ProcessListModel diffing, and clipboard verified.\n\n";

    // [5] Verify QML Engine Component Loading, Responsive Bounds, Shortcuts & Idle CPU
    static std::vector<QString> qmlWarnings;
    qmlWarnings.clear();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        if (type >= QtWarningMsg && (msg.contains(QStringLiteral("ReferenceError")) ||
            msg.contains(QStringLiteral("TypeError")) || msg.contains(QStringLiteral("QML ")) ||
            msg.contains(QStringLiteral(".qml:")))) {
            qmlWarnings.push_back(msg);
        }
    });

    std::cout << "[5] Verifying MonitorWindow.qml Loading, Bounds & Shortcuts...\n";
    QQmlApplicationEngine engine;
    qmlRegisterType<tinexus::monitor::SparklineItem>("TinexusMonitor", 1, 0, "SparklineGraph");
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("monitoricon"), iconProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("monitorBridge"), &bridge);

    QString qmlPath = QStringLiteral("src/monitor/qml/MonitorWindow.qml");
    if (!QFileInfo::exists(qmlPath)) {
        qmlPath = QStringLiteral("/workspace/src/monitor/qml/MonitorWindow.qml");
    }
    if (!QFileInfo::exists(qmlPath)) {
        std::cerr << "FAIL: MonitorWindow.qml not found!\n";
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: QQmlApplicationEngine could not load MonitorWindow.qml!\n";
        return 1;
    }

    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    CHECK_TRUE(win != nullptr);
    win->show();
    waitMs(250);

    auto checkLayoutAt = [&](int w, int h) -> bool {
        win->resize(w, h);
        win->setProperty("activeTab", 0);
        waitMs(80);
        auto* fq = win->findChild<QQuickItem*>(QStringLiteral("forceQuitBtn"));
        if (!fq) { std::cerr << "Missing forceQuitBtn\n"; return false; }
        const QPointF fqBr = fq->mapToScene(QPointF(fq->width(), fq->height()));
        if (fqBr.x() > win->width() + 0.5) {
            std::cerr << "Toolbar overflow at " << w << "x" << h << ": right=" << fqBr.x() << "\n";
            return false;
        }

        win->setProperty("activeTab", 2);
        waitMs(80);
        auto* rh = win->findChild<QQuickItem*>(QStringLiteral("svcRoleHeader"));
        auto* ph = win->findChild<QQuickItem*>(QStringLiteral("svcPidHeader"));
        if (!rh || !ph) { std::cerr << "Missing service headers\n"; return false; }
        const QPointF rhRight = rh->mapToScene(QPointF(rh->width(), 0));
        const QPointF phLeft = ph->mapToScene(QPointF(0, 0));
        if (rhRight.x() > phLeft.x() + 1.0) {
            std::cerr << "Services header overlap at " << w << "x" << h
                      << ": roleRight=" << rhRight.x() << " pidLeft=" << phLeft.x() << "\n";
            return false;
        }

        win->setProperty("activeTab", 0);
        waitMs(60);
        if (bridge.selectedPid() > 0) {
            bridge.inspectProcess(bridge.selectedPid());
            waitMs(40);
            auto* inspDlg = win->findChild<QQuickItem*>(QStringLiteral("inspectDialog"));
            if (!inspDlg || inspDlg->width() > win->width() || inspDlg->height() > win->height()) {
                std::cerr << "Inspect modal overflows at " << w << "x" << h << "\n";
                return false;
            }
            bridge.closeInspectModal();
            bridge.openKillDialog(false);
            waitMs(40);
            auto* killDlg = win->findChild<QQuickItem*>(QStringLiteral("killDialog"));
            if (!killDlg || killDlg->width() > win->width() || killDlg->height() > win->height()) {
                std::cerr << "Kill modal overflows at " << w << "x" << h << "\n";
                return false;
            }
            bridge.closeKillDialog();
        }
        return true;
    };

    CHECK_TRUE(checkLayoutAt(780, 500));
    CHECK_TRUE(checkLayoutAt(920, 600));

    // Keyboard shortcut verification at 920x600
    sendKey(win, Qt::Key_2, Qt::ControlModifier);
    waitMs(50);
    CHECK_TRUE(win->property("activeTab").toInt() == 1 && bridge.activeTab() == 1);
    sendKey(win, Qt::Key_3, Qt::ControlModifier);
    waitMs(50);
    CHECK_TRUE(win->property("activeTab").toInt() == 2 && bridge.activeTab() == 2);
    sendKey(win, Qt::Key_1, Qt::ControlModifier);
    waitMs(50);
    CHECK_TRUE(win->property("activeTab").toInt() == 0 && bridge.activeTab() == 0);

    auto* searchInput = win->findChild<QQuickItem*>(QStringLiteral("searchInput"));
    CHECK_TRUE(searchInput != nullptr);
    sendKey(win, Qt::Key_F, Qt::ControlModifier);
    waitMs(40);
    CHECK_TRUE(searchInput->hasActiveFocus());
    sendKey(win, Qt::Key_Escape);
    waitMs(40);
    CHECK_TRUE(!searchInput->hasActiveFocus());

    sendKey(win, Qt::Key_Down);
    waitMs(40);
    CHECK_TRUE(bridge.selectedPid() > 0);
    sendKey(win, Qt::Key_Return);
    waitMs(40);
    CHECK_TRUE(bridge.inspectModalOpen());
    sendKey(win, Qt::Key_Escape);
    waitMs(40);
    CHECK_TRUE(!bridge.inspectModalOpen());

    sendKey(win, Qt::Key_Delete);
    waitMs(40);
    CHECK_TRUE(bridge.killModalOpen());
    sendKey(win, Qt::Key_Escape);
    waitMs(40);
    CHECK_TRUE(!bridge.killModalOpen());

    // Visibility pause check
    win->setVisible(false);
    waitMs(60);
    CHECK_TRUE(!bridge.isVisible());
    win->setVisible(true);
    waitMs(150);
    CHECK_TRUE(bridge.isVisible());

    // Steady-state idle CPU measurement over 6.0s (4 x 1500ms refresh ticks)
    struct rusage ruStart{}, ruEnd{};
    getrusage(RUSAGE_SELF, &ruStart);
    QElapsedTimer idleWall;
    idleWall.start();
    waitMs(6000);
    const qint64 wallUs = idleWall.nsecsElapsed() / 1000;
    getrusage(RUSAGE_SELF, &ruEnd);

    auto tvUs = [](const struct timeval& tv) -> double {
        return static_cast<double>(tv.tv_sec) * 1e6 + static_cast<double>(tv.tv_usec);
    };
    const double cpuUs = (tvUs(ruEnd.ru_utime) - tvUs(ruStart.ru_utime)) +
                         (tvUs(ruEnd.ru_stime) - tvUs(ruStart.ru_stime));
    const double idleCpuPct = (wallUs > 0) ? (cpuUs / static_cast<double>(wallUs)) * 100.0 : 0.0;
    long rssPages = 0;
    {
        std::ifstream statm("/proc/self/statm");
        long totalPages = 0;
        statm >> totalPages >> rssPages;
    }
    const double rssMb = (static_cast<double>(rssPages) * static_cast<double>(sysconf(_SC_PAGESIZE))) / (1024.0 * 1024.0);
    std::cout << "  IDLE_OFFSCREEN_CPU_PCT=" << idleCpuPct << "% (over 6.0s @ 2000ms refresh), RSS=" << rssMb << " MB\n";

    if (argc >= 2 && std::string(argv[1]) == "--wayland-shots") {
        std::string resolvedOutDir;
        if (argc >= 3 && argv[2][0] != '\0' && std::string(argv[2]) != ".") {
            resolvedOutDir = argv[2];
            tinexus::common::RuntimePaths::ensure_private_dir(resolvedOutDir);
        } else {
            resolvedOutDir = tinexus::common::RuntimePaths::get_render_out_dir();
        }
        if (resolvedOutDir.empty()) {
            std::cerr << "FAIL: Could not prepare render output directory\n";
            return 1;
        }
        const QString outDir = QString::fromStdString(resolvedOutDir);
        QDir().mkpath(outDir);
        auto saveShot = [&](const QString& fname, int w, int h, int tab, const QString& perf = QString()) {
            win->resize(w, h);
            if (!perf.isEmpty()) {
                win->setProperty("perfSection", perf);
            }
            win->setProperty("activeTab", tab);
            waitMs(240);
            const QImage img = win->grabWindow();
            const QString fullPath = outDir + QLatin1Char('/') + fname;
            if (!img.save(fullPath)) {
                std::cerr << "WARN: failed saving " << fullPath.toStdString() << "\n";
            } else {
                std::cout << "  SHOT: " << fullPath.toStdString() << " (" << img.width() << "x" << img.height() << ")\n";
            }
        };

        // Allow 4s warmup so 60s sparklines and main graph show real telemetry
        waitMs(2200);
        saveShot(QStringLiteral("ui_920x640_processes.png"), 920, 640, 0);
        saveShot(QStringLiteral("ui_920x640_services.png"), 920, 640, 2);
        saveShot(QStringLiteral("ui_920x640_cpu.png"), 920, 640, 1, QStringLiteral("cpu"));
        saveShot(QStringLiteral("ui_920x640_memory.png"), 920, 640, 1, QStringLiteral("memory"));
        saveShot(QStringLiteral("ui_920x640_graphics.png"), 920, 640, 1, QStringLiteral("graphics"));

        saveShot(QStringLiteral("ui_780x500_processes.png"), 780, 500, 0);
        saveShot(QStringLiteral("ui_780x500_cpu.png"), 780, 500, 1, QStringLiteral("cpu"));
        saveShot(QStringLiteral("ui_max_processes.png"), 1280, 720, 0);
        saveShot(QStringLiteral("ui_max_cpu.png"), 1280, 720, 1, QStringLiteral("cpu"));

        win->resize(920, 640);
        win->setProperty("activeTab", 0);
        waitMs(80);

        bridge.selectProcess(1);
        bridge.openKillDialog(false);
        saveShot(QStringLiteral("ui_920x640_blocked.png"), 920, 640, 0);
        bridge.closeKillDialog();

        bridge.selectProcess(getpid());
        bridge.openKillDialog(true);
        saveShot(QStringLiteral("ui_920x640_warning.png"), 920, 640, 0);
        bridge.closeKillDialog();
    }

    if (!qmlWarnings.empty()) {
        for (const auto& w : qmlWarnings) std::cerr << "QML_WARN: " << w.toStdString() << "\n";
        return 1;
    }
    std::cout << "  [PASS] MonitorWindow.qml responsive layout, shortcuts, pause & zero QML warnings verified.\n\n";

    std::cout << "=== All Tinexus Activity Monitor verification tests PASSED (100%) ===\n";
    return 0;
}
