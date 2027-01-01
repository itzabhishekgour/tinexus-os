// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsBridge.hpp"
#include "controllers/DisplayController.hpp"

#include <common/AtomicFile.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

int fail(const std::string& msg) {
    std::fprintf(stderr, "FAIL: %s\n", msg.c_str());
    return 1;
}

bool writeAtomic(const QString& path, const QByteArray& content) {
    std::string err;
    return tinexus::common::write_file_atomic_locked(
        path.toStdString(),
        std::string_view(content.constData(), static_cast<size_t>(content.size())),
        &err,
        0644);
}

bool pumpUntil(QGuiApplication& app, int timeoutMs, const std::function<bool()>& pred) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeoutMs) {
        app.processEvents(QEventLoop::AllEvents, 20);
        if (pred()) return true;
        usleep(5000);
    }
    app.processEvents(QEventLoop::AllEvents, 20);
    return pred();
}

} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) return fail("failed to create temp dir");

    const QString cfgBase = tmpDir.path() + QStringLiteral("/config");
    const QString runBase = tmpDir.path() + QStringLiteral("/run");
    const QString cfgDir = cfgBase + QStringLiteral("/tinexus");
    const QString runDir = runBase + QStringLiteral("/tinexus");
    QDir().mkpath(cfgDir);
    QDir().mkpath(runDir);

    qputenv("XDG_CONFIG_HOME", cfgBase.toUtf8());
    qputenv("XDG_RUNTIME_DIR", runBase.toUtf8());
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/tinexus-test-bus");

    const QString outputsPath = runDir + QStringLiteral("/outputs");
    const QByteArray oneOutput =
        "output|panel-a|1920x1080|60000|1|0|0|1920x1080@60000|1920x1080@60000|1|0|0|0|1||VendorA|ModelA|S1\n"
        "projection|0\n";
    const QByteArray twoOutputs =
        "output|panel-a|1920x1080|60000|1|0|0|1920x1080@60000|1920x1080@60000|1|0|0|0|1||VendorA|ModelA|S1\n"
        "output|ext-b|1280x720|60000|1|0|0|1280x720@60000|1280x720@60000|1|1920|0|0|0||VendorB|ModelB|S2\n"
        "projection|0\n";

    if (!writeAtomic(outputsPath, oneOutput)) return fail("failed to write initial outputs");

    QGuiApplication app(argc, argv);
    tinexus::settings_ui::SettingsBridge bridge;
    auto* disp = bridge.findChild<tinexus::settings_ui::DisplayController*>();
    if (!disp) return fail("DisplayController child not found");

    if (bridge.displays().size() != 1) {
        return fail("expected 1 display initially, got " + std::to_string(bridge.displays().size()));
    }

    int changeCount = 0;
    QObject::connect(disp, &tinexus::settings_ui::DisplayController::displayHardwareChanged,
                     &app, [&]() { ++changeCount; });

    // 1. Atomic hotplug: 1 -> 2 displays without calling refreshHardware().
    if (!writeAtomic(outputsPath, twoOutputs)) return fail("failed to write 2-output telemetry");
    if (!pumpUntil(app, 1000, [&]() { return bridge.displays().size() == 2; })) {
        return fail("Settings did not update live to 2 displays after atomic outputs rename");
    }
    if (changeCount < 1) {
        return fail("displayHardwareChanged was not emitted on hotplug");
    }

    // 2. Unrelated file in runtime dir must NOT trigger spurious displayHardwareChanged.
    const int countBeforeNoise = changeCount;
    writeAtomic(runDir + QStringLiteral("/unrelated"), "hello\n");
    pumpUntil(app, 250, []() { return false; });
    if (changeCount != countBeforeNoise) {
        return fail("unrelated runtime file triggered spurious displayHardwareChanged (" +
                    std::to_string(changeCount - countBeforeNoise) + " extra signals)");
    }

    // 3. Second atomic replace (watcher must survive inode replacement!): 2 -> 1 display.
    if (!writeAtomic(outputsPath, oneOutput)) return fail("failed to write 1-output telemetry");
    if (!pumpUntil(app, 1000, [&]() { return bridge.displays().size() == 1; })) {
        return fail("Settings did not update live back to 1 display after second atomic rename");
    }

    // 4. DisplayPage.qml onVisibleChanged must refresh immediately when page becomes visible.
    const QString qmlPath = QStringLiteral(TINEXUS_SETTINGS_QML_DIR "/DisplayPage.qml");
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    QQmlComponent comp(&engine, QUrl::fromLocalFile(qmlPath));
    if (comp.isError()) {
        return fail("failed to load DisplayPage.qml: " + comp.errorString().toStdString());
    }
    QQuickWindow win;
    win.resize(900, 640);
    win.show();
    std::unique_ptr<QObject> pageObj(comp.create());
    auto* page = qobject_cast<QQuickItem*>(pageObj.get());
    if (!page) return fail("DisplayPage root is not a QQuickItem");
    page->setParentItem(win.contentItem());

    page->setVisible(false);
    app.processEvents();
    const int countBeforeShow = changeCount;
    // Write 2 outputs and immediately show the page (before any debounce timer could fire).
    if (!writeAtomic(outputsPath, twoOutputs)) return fail("failed to write 2-output telemetry for visibility check");
    page->setVisible(true);
    if (bridge.displays().size() != 2 || changeCount <= countBeforeShow) {
        return fail("DisplayPage becoming visible did not immediately refresh display state (displays=" +
                    std::to_string(bridge.displays().size()) + ")");
    }

    std::printf("PASS: test_display_hotplug_refresh\n");
    return 0;
}
