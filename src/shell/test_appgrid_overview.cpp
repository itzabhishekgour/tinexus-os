// SPDX-License-Identifier: GPL-2.0-or-later
// Offscreen verification for AppGridOverview drag-to-workspace (staying in Overview)
// and app-on-app / app-on-folder creation, rename, move-out, and collapse persistence.
// SAFETY: Uses a temporary XDG_CONFIG_HOME only; never modifies real user settings.

#include "ShellBridge.hpp"
#include "TinexusIconProvider.hpp"

#include <common/AppGridOrderStore.hpp>

#include <QColor>
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace {

void pump(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool checkCase(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("DBUS_SESSION_BUS_ADDRESS");

    QTemporaryDir tmpCfg;
    if (!tmpCfg.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", tmpCfg.path().toUtf8());

    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "Usage: test-appgrid-overview <repo-root> [snap-dir]\n");
        return 2;
    }
    const QString repo = QString::fromUtf8(argv[1]);
    const QString snapDir = (argc >= 3) ? QString::fromUtf8(argv[2]) : QString();
    if (!snapDir.isEmpty()) QDir().mkpath(snapDir);

    bool allOk = true;

    // 1. ShellBridge folder lifecycle & TOML persistence inside temp XDG_CONFIG_HOME
    tinexus::shell::ShellBridge realBridge;
    for (int i = 0; i < 120 && realBridge.applicationsList().isEmpty(); ++i) {
        pump(15);
    }
    const QVariantList apps = realBridge.applicationsList();
    allOk &= checkCase("applications scanned", apps.size() >= 3);

    QStringList ids;
    for (const QVariant& v : realBridge.appGridModel()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("type")).toString() != QLatin1String("folder")) {
            const QString id = m.value(QStringLiteral("desktopId")).toString();
            if (!id.isEmpty()) ids.append(id);
        }
        if (ids.size() == 3) break;
    }
    allOk &= checkCase("found 3 root apps for folder test", ids.size() == 3);
    if (ids.size() == 3) {
        const QString a = ids[0], b = ids[1], c = ids[2];
        allOk &= checkCase("reject self-folder", !realBridge.createFolderFromApps(a, a));
        allOk &= checkCase("reject unknown app", !realBridge.createFolderFromApps(a, QStringLiteral("nope.desktop")));
        allOk &= checkCase("create folder from 2 apps", realBridge.createFolderFromApps(a, b));

        auto findFolder = [&](const QString& title) -> QVariantMap {
            for (const QVariant& v : realBridge.appGridModel()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("type")).toString() == QLatin1String("folder") &&
                    m.value(QStringLiteral("name")).toString() == title) {
                    return m;
                }
            }
            return {};
        };

        QVariantMap created = findFolder(QStringLiteral("New Folder"));
        allOk &= checkCase("New Folder visible with 2 apps",
                           !created.isEmpty() && created.value(QStringLiteral("apps")).toList().size() == 2);

        allOk &= checkCase("move 3rd app into New Folder",
                           realBridge.moveAppIntoFolder(c, QStringLiteral("New Folder")));
        created = findFolder(QStringLiteral("New Folder"));
        allOk &= checkCase("New Folder now has 3 apps",
                           created.value(QStringLiteral("apps")).toList().size() == 3);

        allOk &= checkCase("reject empty folder rename",
                           !realBridge.renameAppGridFolder(QStringLiteral("New Folder"), QStringLiteral("   ")));
        allOk &= checkCase("reject colon in folder rename",
                           !realBridge.renameAppGridFolder(QStringLiteral("New Folder"), QStringLiteral("Bad:Name")));
        allOk &= checkCase("rename folder to Work Tools",
                           realBridge.renameAppGridFolder(QStringLiteral("New Folder"), QStringLiteral("Work Tools")));
        allOk &= checkCase("renamed folder present",
                           !findFolder(QStringLiteral("Work Tools")).isEmpty() &&
                           findFolder(QStringLiteral("New Folder")).isEmpty());

        const std::filesystem::path orderFile =
            std::filesystem::path(tmpCfg.path().toStdString()) / "tinexus" / "app-grid-order.toml";
        tinexus::common::appgrid::AppGridOrder loaded;
        allOk &= checkCase("folder persisted to temp app-grid-order.toml",
                           tinexus::common::appgrid::load_order(orderFile, loaded) &&
                           loaded.folder_orders.count("Work Tools") == 1 &&
                           loaded.folder_orders.at("Work Tools").size() == 3);

        // Reorder apps inside the folder: move c before b.
        allOk &= checkCase("reject self reorder inside folder",
                           !realBridge.reorderFolderApp(QStringLiteral("Work Tools"), c, c, false));
        allOk &= checkCase("reorder 3rd app before 1st inside folder",
                           realBridge.reorderFolderApp(QStringLiteral("Work Tools"), c, b, false));
        created = findFolder(QStringLiteral("Work Tools"));
        allOk &= checkCase("folder order updated after reorder",
                           created.value(QStringLiteral("apps")).toList().first().toMap()
                               .value(QStringLiteral("desktopId")).toString() == c);

        // Reorder root items: find a 4th root app and move folder before it / after it.
        allOk &= checkCase("reject self root reorder",
                           !realBridge.reorderAppGridItem(QStringLiteral("folder:Work Tools"),
                                                          QStringLiteral("folder:Work Tools"), true));
        QString otherRootId;
        for (const QVariant& v : realBridge.appGridModel()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("type")).toString() != QLatin1String("folder")) {
                otherRootId = m.value(QStringLiteral("desktopId")).toString();
                if (!otherRootId.isEmpty()) break;
            }
        }
        if (!otherRootId.isEmpty()) {
            allOk &= checkCase("reorder folder before root app",
                               realBridge.reorderAppGridItem(QStringLiteral("folder:Work Tools"), otherRootId, false));
            tinexus::common::appgrid::AppGridOrder afterRoot;
            allOk &= checkCase("root reorder persisted to temp TOML",
                               tinexus::common::appgrid::load_order(orderFile, afterRoot) &&
                               std::find(afterRoot.root_order.begin(), afterRoot.root_order.end(),
                                         std::string("folder:Work Tools")) <
                               std::find(afterRoot.root_order.begin(), afterRoot.root_order.end(),
                                         otherRootId.toStdString()));
        }

        allOk &= checkCase("remove 1 app leaves 2-app folder",
                           realBridge.removeAppFromFolder(c) &&
                           findFolder(QStringLiteral("Work Tools")).value(QStringLiteral("apps")).toList().size() == 2);

        allOk &= checkCase("remove 2nd app auto-collapses folder",
                           realBridge.removeAppFromFolder(b) &&
                           findFolder(QStringLiteral("Work Tools")).isEmpty());
    }

    // 2. QML compile + launch-on-workspace stays in Overview + drag-on-app visual state
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new tinexus::shell::TinexusIconProvider());
    QQmlComponent mockComp(&engine);
    mockComp.setData(R"(
        import QtQuick
        QtObject {
            signal flyoutStateChanged()
            signal appGridGestureStep(int delta)
            property bool darkMode: true
            property int accentIndex: 0
            property bool compositorBlurActive: false
            property bool appGridOpen: true
            property int activeWorkspaceId: 1
            property string wallpaperPath: ""
            property int closeCalls: 0
            property int switchCalls: 0
            property int launchWsCalls: 0
            property int lastLaunchWs: 0
            property string lastLaunchId: ""
            property int createFolderCalls: 0
            property int moveFolderCalls: 0
            property int reorderRootCalls: 0
            property int reorderFolderCalls: 0
            property var workspaceCardsModel: [
                { wsId: 1, label: "Desktop 1", isCurrent: true, windows: [], windowCount: 0 },
                { wsId: 2, label: "Desktop 2", isCurrent: false, windows: [], windowCount: 0 },
                { wsId: 3, label: "Desktop 3", isCurrent: false, windows: [], windowCount: 0 }
            ]
            property var applicationsList: [
                { name: "Files", icon: "folder", exec: "tinexus-files", desktopId: "tinexus-files.desktop" },
                { name: "Notes", icon: "accessories-text-editor", exec: "tinexus-editor", desktopId: "tinexus-editor.desktop" },
                { name: "Calc", icon: "accessories-calculator", exec: "tinexus-calc", desktopId: "tinexus-calc.desktop" }
            ]
            property var appGridModel: [
                { name: "Files", icon: "folder", exec: "tinexus-files", desktopId: "tinexus-files.desktop" },
                { name: "Notes", icon: "accessories-text-editor", exec: "tinexus-editor", desktopId: "tinexus-editor.desktop" },
                {
                    type: "folder",
                    name: "Utilities",
                    previewIcons: ["accessories-calculator"],
                    apps: [
                        { name: "Calc", icon: "accessories-calculator", exec: "tinexus-calc", desktopId: "tinexus-calc.desktop" }
                    ]
                }
            ]
            function closeAllFlyouts() { closeCalls++ }
            function switchWorkspace(ws) { switchCalls++ }
            function launchAppInWorkspaceWithId(exec, appId, ws) { launchWsCalls++; lastLaunchId = appId; lastLaunchWs = ws }
            function launchAppInWorkspace(exec, ws) { launchWsCalls++; lastLaunchWs = ws }
            function createFolderFromApps(src, dst) { createFolderCalls++; return true }
            function moveAppIntoFolder(src, folder) { moveFolderCalls++; return true }
            function removeAppFromFolder(src) { return true }
            function renameAppGridFolder(oldN, newN) { return true }
            function reorderAppGridItem(src, tgt, after) { reorderRootCalls++; return true }
            function reorderFolderApp(folder, src, tgt, after) { reorderFolderCalls++; return true }
            function setOverviewCardMetrics(w, h) {}
            function syncAppGridBlurOpacity(o, a) {}
            function setAppGridVisualOpen(v) {}
            function requestWorkspaceSnapshot() {}
            function jellyFrameTraceEnabled() { return false }
        }
    )", QUrl());
    QObject* mock = mockComp.create();
    if (!mock) {
        std::fprintf(stderr, "Mock creation failed: %s\n", mockComp.errorString().toUtf8().constData());
        return 1;
    }
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), mock);

    const QUrl qmlUrl = QUrl::fromLocalFile(repo + QStringLiteral("/src/shell/qml/AppGridOverview.qml"));
    QQmlComponent comp(&engine, qmlUrl);
    if (comp.isError()) {
        std::fprintf(stderr, "AppGridOverview QML error: %s\n", comp.errorString().toUtf8().constData());
        return 1;
    }

    QQuickWindow win;
    win.resize(1280, 720);
    win.setColor(QColor(22, 26, 36));
    win.show();

    auto* item = qobject_cast<QQuickItem*>(comp.create());
    allOk &= checkCase("AppGridOverview instantiates cleanly", item != nullptr);
    if (item) {
        item->setParentItem(win.contentItem());
        item->setWidth(1280);
        item->setHeight(720);
        pump(120);

        // Simulate app -> Desktop 2 drop: must stay in Overview and NOT switch workspace.
        item->setProperty("dragKind", QStringLiteral("app"));
        item->setProperty("dragLabel", QStringLiteral("Files"));
        item->setProperty("dragExec", QStringLiteral("tinexus-files"));
        item->setProperty("dragDesktopId", QStringLiteral("tinexus-files.desktop"));
        item->setProperty("hoveredDropWsId", 2);
        QMetaObject::invokeMethod(item, "finishDrag");
        pump(40);
        allOk &= checkCase("workspace drop calls launchAppInWorkspaceWithId",
                           mock->property("launchWsCalls").toInt() == 1 &&
                           mock->property("lastLaunchWs").toInt() == 2 &&
                           mock->property("lastLaunchId").toString() == QLatin1String("tinexus-files.desktop"));
        allOk &= checkCase("workspace drop stays in Overview without switching",
                           mock->property("closeCalls").toInt() == 0 &&
                           mock->property("switchCalls").toInt() == 0);
        allOk &= checkCase("pendingLaunchByWs records target workspace",
                           item->property("pendingLaunchByWs").toMap().contains(QStringLiteral("2")));

        // Simulate app -> app drop: calls createFolderFromApps.
        item->setProperty("dragKind", QStringLiteral("app"));
        item->setProperty("dragDesktopId", QStringLiteral("tinexus-files.desktop"));
        item->setProperty("hoveredDropWsId", -1);
        item->setProperty("hoveredDropAppType", QStringLiteral("app"));
        item->setProperty("hoveredDropAppId", QStringLiteral("tinexus-editor.desktop"));
        QMetaObject::invokeMethod(item, "finishDrag");
        allOk &= checkCase("app-on-app drop calls createFolderFromApps",
                           mock->property("createFolderCalls").toInt() == 1);

        // Simulate app -> folder drop: calls moveAppIntoFolder.
        item->setProperty("dragKind", QStringLiteral("app"));
        item->setProperty("dragDesktopId", QStringLiteral("tinexus-files.desktop"));
        item->setProperty("hoveredDropWsId", -1);
        item->setProperty("hoveredDropAppType", QStringLiteral("folder"));
        item->setProperty("hoveredDropFolderName", QStringLiteral("Utilities"));
        item->setProperty("hoveredDropAppId", QStringLiteral("folder:Utilities"));
        QMetaObject::invokeMethod(item, "finishDrag");
        allOk &= checkCase("app-on-folder drop calls moveAppIntoFolder",
                           mock->property("moveFolderCalls").toInt() == 1);

        // Simulate edge reorder in root strip.
        item->setProperty("dragKind", QStringLiteral("app"));
        item->setProperty("dragDesktopId", QStringLiteral("tinexus-files.desktop"));
        item->setProperty("hoveredDropWsId", -1);
        item->setProperty("hoveredReorderKey", QStringLiteral("tinexus-editor.desktop"));
        item->setProperty("hoveredReorderAfter", true);
        item->setProperty("hoveredReorderInFolder", false);
        QMetaObject::invokeMethod(item, "finishDrag");
        allOk &= checkCase("edge drop calls reorderAppGridItem",
                           mock->property("reorderRootCalls").toInt() == 1);

        // Simulate reorder inside open folder.
        item->setProperty("dragKind", QStringLiteral("app"));
        item->setProperty("dragDesktopId", QStringLiteral("tinexus-calc.desktop"));
        item->setProperty("dragFromFolder", QStringLiteral("Utilities"));
        item->setProperty("hoveredDropWsId", -1);
        item->setProperty("hoveredReorderKey", QStringLiteral("tinexus-editor.desktop"));
        item->setProperty("hoveredReorderAfter", false);
        item->setProperty("hoveredReorderInFolder", true);
        QMetaObject::invokeMethod(item, "finishDrag");
        allOk &= checkCase("folder edge drop calls reorderFolderApp",
                           mock->property("reorderFolderCalls").toInt() == 1);

        if (!snapDir.isEmpty()) {
            item->setProperty("dragKind", QStringLiteral("app"));
            item->setProperty("dragLabel", QStringLiteral("Files"));
            item->setProperty("dragIcon", QStringLiteral("folder"));
            item->setProperty("dragGhostX", 540);
            item->setProperty("dragGhostY", 580);
            item->setProperty("hoveredDropAppType", QStringLiteral("app"));
            item->setProperty("hoveredDropAppId", QStringLiteral("tinexus-editor.desktop"));
            pump(60);
            win.grabWindow().save(snapDir + QStringLiteral("/appgrid_drag_folder_hint.png"));
        }

        delete item;
    }
    delete mock;
    return allOk ? 0 : 1;
}
