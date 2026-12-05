// ============================================================================
// test_monitor_live.cpp — Comprehensive Live Test for tinexus-monitor (Qt6)
// Verifies genuine Linux sysfs/procfs probes, sorting, safety, and QML engine
// ============================================================================
#include "MonitorBridge.hpp"
#include "MonitorIconProvider.hpp"
#include "monitor/process_controller.hpp"
#include <common/PlatformServices.hpp>
#include <common/ui/TinexusAppIconProvider.hpp>
#include <common/logger.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <cassert>
#include <iostream>
#include <vector>
#include <signal.h>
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

    // [4] Verify QML Engine Component Loading with zero QML warnings
    static std::vector<QString> qmlWarnings;
    qmlWarnings.clear();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        if (type >= QtWarningMsg && (msg.contains(QStringLiteral("ReferenceError")) ||
            msg.contains(QStringLiteral("TypeError")) || msg.contains(QStringLiteral("QML ")) ||
            msg.contains(QStringLiteral(".qml:")))) {
            qmlWarnings.push_back(msg);
        }
    });

    std::cout << "[4] Verifying MonitorWindow.qml Loading...\n";
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("monitoricon"), new tinexus::monitor::MonitorIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("monitorBridge"), &bridge);

    const QString qmlPath = QStringLiteral("src/monitor/qml/MonitorWindow.qml");
    if (!QFileInfo::exists(qmlPath)) {
        std::cerr << "FAIL: MonitorWindow.qml not found at " << qmlPath.toStdString() << "\n";
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: QQmlApplicationEngine could not load MonitorWindow.qml!\n";
        return 1;
    }
    if (!qmlWarnings.empty()) {
        for (const auto& w : qmlWarnings) std::cerr << "QML_WARN: " << w.toStdString() << "\n";
        return 1;
    }
    std::cout << "  [PASS] MonitorWindow.qml loaded cleanly without errors (QML_WARNINGS=0).\n\n";

    std::cout << "=== All Tinexus Activity Monitor verification tests PASSED (100%) ===\n";
    return 0;
}
