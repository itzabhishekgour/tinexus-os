// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_dock_render.cpp — RestInTray Visual & State Verification Harness (Qt6)
// ============================================================================
#include "dock/DockBridge.hpp"
#include "dock/DockModel.hpp"
#include "dock/DockMenuPopup.hpp"
#include "dock/DockWindow.hpp"
#include "dock/DnDHandler.hpp"
#include "dock/StacksModel.hpp"
#include "dock/StacksPopup.hpp"
#include "dock/RestInTrayPopup.hpp"
#include "dock/DockIpcClient.hpp"
#include "dock/DockIconProvider.hpp"
#include <common/RuntimePaths.hpp>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QUrl>
#include <QtGui/QImage>
#include <iostream>
#include <unistd.h>

int main(int argc, char* argv[]) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
        qputenv("QSG_RHI_BACKEND", "software");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("test-dock-render"));

    std::cout << "=== Tinexus RestInTray Verification Suite (Qt6) ===" << std::endl;

    tinexus::dock::DockModel dockModel;
    tinexus::dock::DockBridge bridge;
    tinexus::dock::DockMenuPopup menuPopup;
    tinexus::dock::DockWindow dockWindow;
    tinexus::dock::DnDHandler dndHandler;
    tinexus::dock::StacksModel stacksModel;
    tinexus::dock::StacksPopup stacksPopup(&stacksModel);
    tinexus::dock::RestInTrayPopup trayPopup;
    tinexus::dock::DockIpcClient ipcClient(&dockModel);

    dockWindow.setRestInTrayMode(true);
    bridge.attachModel(&dockModel);
    bridge.attachMenuPopup(&menuPopup);
    bridge.attachDockWindow(&dockWindow);
    bridge.attachStacksPopup(&stacksPopup);
    bridge.attachTrayPopup(&trayPopup);
    dndHandler.init(nullptr, nullptr, &bridge);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::dock::DockIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"),      &bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("dockModel"),   &dockModel);
    engine.rootContext()->setContextProperty(QStringLiteral("menuPopup"),   &menuPopup);
    engine.rootContext()->setContextProperty(QStringLiteral("dockWindow"),  &dockWindow);
    engine.rootContext()->setContextProperty(QStringLiteral("dndHandler"),  &dndHandler);
    engine.rootContext()->setContextProperty(QStringLiteral("stacksModel"), &stacksModel);
    engine.rootContext()->setContextProperty(QStringLiteral("stacksPopup"), &stacksPopup);
    engine.rootContext()->setContextProperty(QStringLiteral("ipcClient"),   &ipcClient);

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/DockBar.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/dock/qml/DockBar.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/dock/qml/DockBar.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../src/dock/qml/DockBar.qml"),
        QStringLiteral("/usr/share/tinexus/dock/qml/DockBar.qml"),
        QStringLiteral("src/dock/qml/DockBar.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }
    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate DockBar.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object" << std::endl;
        return 1;
    }
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) {
        std::cerr << "FAIL: Root object is not a QQuickWindow" << std::endl;
        return 1;
    }

    dockWindow.init(window, &engine, 0);
    dockWindow.setRestInTrayVisible(bridge.minimizedCount() > 0);
    trayPopup.init(&engine);
    for (int i = 0; i < 8; ++i) {
        app.processEvents();
        usleep(15000);
    }

    // 1. Hidden state when 0 windows are minimized
    if (bridge.minimizedCount() != 0 || dockWindow.exclusiveZone() != 0 ||
        window->isVisible() || !dockWindow.inputRegionRect().isEmpty()) {
        std::cerr << "  [FAIL] RestInTray not cleanly hidden at startup (count="
                  << bridge.minimizedCount() << ", ez=" << dockWindow.exclusiveZone()
                  << ", visible=" << window->isVisible() << ")" << std::endl;
        return 1;
    }
    std::cout << "  [SUCCESS] RestInTray hidden (visible=false, exclusiveZone=0) with 0 minimized windows." << std::endl;

    // 2. Minimize three windows across two apps -> grouped RestInTray (2 groups: terminal badge 2 + files badge 1)
    auto* h1 = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(static_cast<uintptr_t>(0x1001));
    auto* h2 = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(static_cast<uintptr_t>(0x1002));
    auto* h3 = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(static_cast<uintptr_t>(0x1003));

    dockModel.onToplevelAddedWithHandle(h1, QStringLiteral("tinexus-terminal"),
                                        QStringLiteral("bash — Projects"), false, true, false, false);
    dockModel.onToplevelAddedWithHandle(h3, QStringLiteral("tinexus-terminal"),
                                        QStringLiteral("zsh — Builds"), false, true, false, false);
    dockModel.onToplevelAddedWithHandle(h2, QStringLiteral("tinexus-files"),
                                        QStringLiteral("Downloads"), true, false, false, false);
    dockModel.onToplevelUpdatedWithHandle(h2, QStringLiteral("tinexus-files"),
                                          QStringLiteral("Downloads — Archive"), false, true, false, false);

    for (int i = 0; i < 20; ++i) {
        app.processEvents();
        usleep(15000);
    }

    if (bridge.minimizedCount() != 3 || bridge.minimizedGroupCount() != 2 || !bridge.trayVisible() ||
        dockWindow.exclusiveZone() != 0 || !window->isVisible() ||
        dockWindow.inputRegionRect().isEmpty()) {
        std::cerr << "  [FAIL] RestInTray failed to group 3 minimized windows into 2 groups (count="
                  << bridge.minimizedCount() << ", groups=" << bridge.minimizedGroupCount()
                  << ", visible=" << window->isVisible()
                  << ", ez=" << dockWindow.exclusiveZone() << ")" << std::endl;
        return 1;
    }

    // Open grouped hover popover on group 0 (tinexus-terminal x2)
    bridge.onTrayGroupHovered(0, 600.0, 1000.0);
    for (int i = 0; i < 8; ++i) {
        app.processEvents();
        usleep(10000);
    }
    if (!trayPopup.isOpen() || trayPopup.windows().size() != 2) {
        std::cerr << "  [FAIL] RestInTray grouped hover popover did not open with 2 windows" << std::endl;
        return 1;
    }
    const std::string outDir = tinexus::common::RuntimePaths::get_render_out_dir();
    if (outDir.empty()) {
        std::cerr << "  [FAIL] Could not prepare render output directory (set TINEXUS_RENDER_OUT_DIR or XDG_RUNTIME_DIR)" << std::endl;
        return 1;
    }

    if (trayPopup.window()) {
        QImage popImg = trayPopup.window()->grabWindow();
        if (!popImg.isNull()) {
            popImg.save(QString::fromStdString(outDir + "/restintray_group_popover.png"));
        }
    }

    {
        QImage img = window->grabWindow();
        if (img.isNull()) {
            std::cerr << "  [FAIL] grabWindow returned null for visible RestInTray" << std::endl;
            return 1;
        }
        img.save(QString::fromStdString(outDir + "/restintray_2_minimized.png"));
        std::cout << "  [SUCCESS] RestInTray grouped 3 minimized windows into 2 slots + popover ("
                  << img.width() << "x" << img.height() << ", exclusiveZone=0)." << std::endl;
    }

    // 3. Unminimize h1 & h3 -> terminal group shrinks and closes, count drops to 1
    dockModel.onToplevelUpdatedWithHandle(h1, QStringLiteral("tinexus-terminal"),
                                          QStringLiteral("bash — Projects"), true, false, false, false);
    dockModel.onToplevelUpdatedWithHandle(h3, QStringLiteral("tinexus-terminal"),
                                          QStringLiteral("zsh — Builds"), true, false, false, false);
    for (int i = 0; i < 10; ++i) {
        app.processEvents();
        usleep(10000);
    }
    if (bridge.minimizedCount() != 1 || bridge.minimizedGroupCount() != 1 || trayPopup.isOpen()) {
        std::cerr << "  [FAIL] Expected minimizedCount=1 and popover closed, got count="
                  << bridge.minimizedCount() << ", popupOpen=" << trayPopup.isOpen() << std::endl;
        return 1;
    }
    std::cout << "  [SUCCESS] Unminimizing windows updated RestInTray groups & closed popover (count=1)." << std::endl;

    // 4. Close remaining minimized window -> auto-removes and hides tray completely
    dockModel.onToplevelRemovedWithHandle(h2, QStringLiteral("tinexus-files"));
    for (int i = 0; i < 25; ++i) {
        app.processEvents();
        usleep(15000);
    }
    if (bridge.minimizedCount() != 0 || dockWindow.exclusiveZone() != 0 ||
        window->isVisible() || !dockWindow.inputRegionRect().isEmpty()) {
        std::cerr << "  [FAIL] RestInTray failed to hide after closing last minimized window (count="
                  << bridge.minimizedCount() << ", visible=" << window->isVisible() << ")" << std::endl;
        return 1;
    }
    std::cout << "  [SUCCESS] Closing last minimized window auto-hid RestInTray (visible=false, exclusiveZone=0)." << std::endl;

    // 5. Maximized window auto-hide + centered tripwire reveal
    auto* hMax = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(static_cast<uintptr_t>(0x1004));
    dockModel.onToplevelAddedWithHandle(h1, QStringLiteral("tinexus-terminal"), QStringLiteral("bash — Builds"), false, true, false, false);
    for (int i = 0; i < 15; ++i) {
        app.processEvents();
        usleep(10000);
    }
    dockModel.onToplevelAddedWithHandle(hMax, QStringLiteral("firefox"), QStringLiteral("Firefox"), true, false, true, false);
    for (int i = 0; i < 20; ++i) {
        app.processEvents();
        usleep(10000);
    }
    if (bridge.minimizedCount() != 1 || dockWindow.exclusiveZone() != 0 ||
        bridge.autoHideState() != 2 || !dockWindow.inputRegionRect().isEmpty()) {
        std::cerr << "  [FAIL] RestInTray did not auto-hide over maximized window (state="
                  << bridge.autoHideState() << ", ez=" << dockWindow.exclusiveZone() << ")" << std::endl;
        return 1;
    }
    dockWindow.onTripwireEntered();
    for (int i = 0; i < 20; ++i) {
        app.processEvents();
        usleep(10000);
    }
    if (bridge.autoHideState() != 0 || dockWindow.exclusiveZone() != 0 || dockWindow.inputRegionRect().isEmpty()) {
        std::cerr << "  [FAIL] Bottom-center tripwire did not reveal RestInTray overlay (state="
                  << bridge.autoHideState() << ")" << std::endl;
        return 1;
    }
    dockModel.onToplevelRemovedWithHandle(hMax, QStringLiteral("firefox"));
    dockModel.onToplevelRemovedWithHandle(h1, QStringLiteral("tinexus-terminal"));
    for (int i = 0; i < 15; ++i) {
        app.processEvents();
        usleep(10000);
    }
    std::cout << "  [SUCCESS] Maximized auto-hide & bottom-center tripwire reveal PASSED." << std::endl;

    // 6. Disconnect safety
    dockModel.onToplevelAddedWithHandle(h1, QStringLiteral("firefox"), QStringLiteral("Firefox"), false, true, false, false);
    dockModel.restoreMinimizedWindow(0); // null tracker must not crash
    dockModel.clearAllToplevels();
    for (int i = 0; i < 25; ++i) {
        app.processEvents();
        usleep(15000);
    }
    if (bridge.minimizedCount() != 0 || window->isVisible()) {
        std::cerr << "  [FAIL] clearAllToplevels did not clear RestInTray" << std::endl;
        return 1;
    }
    std::cout << "  [SUCCESS] Compositor disconnect cleared RestInTray safely." << std::endl;

    // 7. Transient removal safety (no use-after-remove when removing non-last or last transient item)
    auto* hInst = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(0x2001);
    auto* hCode = reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(0x2002);
    dockModel.onToplevelAddedWithHandle(hInst, QStringLiteral("tinexus-app-installer"), QStringLiteral("App Installer"), true, false, false, false);
    dockModel.onToplevelAddedWithHandle(hCode, QStringLiteral("code"), QStringLiteral("Visual Studio Code"), false, false, false, false);
    dockModel.onToplevelRemovedWithHandle(hInst, QStringLiteral("tinexus-app-installer"));
    auto hasApp = [&](const QString& id) {
        for (int r = 0; r < dockModel.rowCount(); ++r) {
            if (dockModel.data(dockModel.index(r, 0), tinexus::dock::DockRole::AppId).toString() == id) return true;
        }
        return false;
    };
    if (hasApp(QStringLiteral("tinexus-app-installer")) || !hasApp(QStringLiteral("code"))) {
        std::cerr << "  [FAIL] Removing tinexus-app-installer affected sibling transient 'code'" << std::endl;
        return 1;
    }
    dockModel.onToplevelRemovedWithHandle(hCode, QStringLiteral("code"));
    if (hasApp(QStringLiteral("code"))) {
        std::cerr << "  [FAIL] Closing last transient 'code' did not remove it" << std::endl;
        return 1;
    }
    std::cout << "  [SUCCESS] Transient removal preserves siblings and safely removes last item." << std::endl;
    std::cout << "[Visual Test] All RestInTray tests PASSED!" << std::endl;
    return 0;
}
