// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_dnd.cpp — Drag & Drop Suite: Drag & Drop, Modifiers,
// Spring-Loaded Folders, Self/Subfolder Protection, Trash & Undo
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <iostream>
#include <vector>

#define CHECK_TRUE(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "FAILED: " #cond " at line " << __LINE__ << "\n"; \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace tinexus::files;

namespace {
bool writeFile(const QString& path, const QByteArray& content) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(content);
    f.flush();
    f.close();
    return true;
}

bool containsWarningMsg(const QString& msg) {
    return msg.contains(QStringLiteral("ReferenceError")) ||
           msg.contains(QStringLiteral("TypeError")) ||
           msg.contains(QStringLiteral("is not a function")) ||
           msg.contains(QStringLiteral("Unable to assign")) ||
           msg.contains(QStringLiteral("Cannot read property")) ||
           msg.contains(QStringLiteral("Cannot assign to non-existent property")) ||
           msg.contains(QStringLiteral("QML ")) ||
           msg.contains(QStringLiteral("qrc:")) ||
           msg.contains(QStringLiteral(".qml:"));
}
} // namespace

int main(int argc, char* argv[]) {
    QTemporaryDir sandbox;
    CHECK_TRUE(sandbox.isValid());
    const QString root = sandbox.path();
    const QString homeDir = root + QStringLiteral("/home");
    const QString xdgData = root + QStringLiteral("/xdg_data");
    const QString xdgConfig = root + QStringLiteral("/xdg_config");
    QDir().mkpath(homeDir + QStringLiteral("/Desktop"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/files"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/info"));
    QDir().mkpath(xdgConfig + QStringLiteral("/tinexus"));

    qputenv("HOME", homeDir.toUtf8());
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgConfig.toUtf8());
    qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);

    const QString ws = root + QStringLiteral("/workspace");
    const QString dirA = ws + QStringLiteral("/FolderA");
    const QString dirSub = dirA + QStringLiteral("/SubFolder");
    const QString dirDeep = dirSub + QStringLiteral("/Deep");
    const QString dirB = ws + QStringLiteral("/FolderB");
    QDir().mkpath(dirDeep);
    QDir().mkpath(dirB);

    const QString file1 = dirA + QStringLiteral("/alpha.txt");
    const QString file2 = dirA + QStringLiteral("/beta.txt");
    CHECK_TRUE(writeFile(file1, "alpha-payload"));
    CHECK_TRUE(writeFile(file2, "beta-payload"));

    FilesBridge bridge(dirA);

    // 1. Self & descendant drop protection
    CHECK_TRUE(!bridge.isPathOrDescendant(dirA, dirB));
    CHECK_TRUE(bridge.isPathOrDescendant(dirA, dirA));
    CHECK_TRUE(bridge.isPathOrDescendant(dirDeep, dirA));
    CHECK_TRUE(bridge.resolveDropAction({dirA}, dirA, 0) == 0);
    CHECK_TRUE(bridge.resolveDropAction({dirA}, dirSub, 0) == 0);
    CHECK_TRUE(bridge.resolveDropAction({dirA}, dirDeep, Qt::ControlModifier) == 0);
    CHECK_TRUE(!bridge.canDropPaths({dirA}, dirDeep, 0));
    CHECK_TRUE(!bridge.performDropPaths({dirA}, dirDeep, 0));
    CHECK_TRUE(!bridge.operationError().isEmpty());
    bridge.clearOperationError();

    // 2. Dropping items onto own parent is forbidden unless Ctrl copy
    CHECK_TRUE(bridge.resolveDropAction({file1}, dirA, 0) == 0);
    CHECK_TRUE(bridge.resolveDropAction({file1}, dirA, Qt::ControlModifier) == 2);

    // 3. Same drive default = Move (1), Ctrl = Copy (2), Shift = Move (1)
    CHECK_TRUE(bridge.areSameVolume(dirA, dirB));
    CHECK_TRUE(bridge.resolveDropAction({file1}, dirB, 0) == 1);
    CHECK_TRUE(bridge.resolveDropAction({file1}, dirB, Qt::ControlModifier) == 2);
    CHECK_TRUE(bridge.resolveDropAction({file1}, dirB, Qt::ShiftModifier) == 1);

    // 4. Perform Move via URL list (multi-item batch move + Undo)
    QList<QUrl> urls = {QUrl::fromLocalFile(file1), QUrl::fromLocalFile(file2)};
    CHECK_TRUE(bridge.canDropUrls(urls, dirB, 0));
    CHECK_TRUE(bridge.performDrop(urls, dirB, 0));
    const QString moved1 = dirB + QStringLiteral("/alpha.txt");
    const QString moved2 = dirB + QStringLiteral("/beta.txt");
    CHECK_TRUE(!QFileInfo::exists(file1) && !QFileInfo::exists(file2));
    CHECK_TRUE(QFileInfo::exists(moved1) && QFileInfo::exists(moved2));
    CHECK_TRUE(bridge.canUndo());
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(file1) && QFileInfo::exists(file2));
    CHECK_TRUE(!QFileInfo::exists(moved1) && !QFileInfo::exists(moved2));

    // 5. Perform Ctrl-forced Copy via performDropPaths (async worker) + Undo deletes copied file
    QSignalSpy doneSpy(&bridge, &FilesBridge::operationCompleted);
    CHECK_TRUE(bridge.performDropPaths({file1}, dirB, Qt::ControlModifier));
    if (bridge.isOperating()) {
        CHECK_TRUE(doneSpy.wait(5000));
    }
    CHECK_TRUE(QFileInfo::exists(file1));
    CHECK_TRUE(QFileInfo::exists(moved1));
    CHECK_TRUE(bridge.canUndo());
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(file1));
    CHECK_TRUE(!QFileInfo::exists(moved1));

    // 6. Drop onto Trash sidebar path -> moves to Trash + Undo restores
    const QString trashFiles = xdgData + QStringLiteral("/Trash/files");
    CHECK_TRUE(bridge.resolveDropAction({file2}, trashFiles, 0) == 3);
    CHECK_TRUE(bridge.dropActionLabel({file2}, trashFiles, 0) == QStringLiteral("Move to Trash"));
    CHECK_TRUE(bridge.performDropPaths({file2}, trashFiles, 0));
    CHECK_TRUE(!QFileInfo::exists(file2));
    CHECK_TRUE(bridge.canUndo());
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(file2));

    // 7. Full QML load verification (0 QML warnings) + spring-loaded folder timer check
    static std::vector<QString> qmlWarnings;
    qmlWarnings.clear();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        if (type >= QtWarningMsg && containsWarningMsg(msg)) {
            qmlWarnings.push_back(msg);
        }
    });

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
    engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
    CHECK_TRUE(!engine.rootObjects().isEmpty());
    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    CHECK_TRUE(win != nullptr);
    win->resize(960, 620);
    win->show();
    QTest::qWait(120);

    // Check helper methods exist cleanly on rootWindow
    CHECK_TRUE(QMetaObject::invokeMethod(win, "clearDndHover"));
    CHECK_TRUE(QFileInfo::exists(dirSub));
    bridge.cd(dirA);
    QTest::qWait(40);
    CHECK_TRUE(bridge.currentPath() == dirA);

    // Test FolderDropTarget directly via dynamic component for spring-load + exit cancel
    QQmlComponent fdtComp(&engine, QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_DIR "/FolderDropTarget.qml")));
    CHECK_TRUE(fdtComp.status() == QQmlComponent::Ready);
    std::unique_ptr<QObject> fdt(fdtComp.createWithInitialProperties(
        {
            {QStringLiteral("appWin"), QVariant::fromValue(static_cast<QObject*>(win))},
            {QStringLiteral("targetPath"), dirSub},
            {QStringLiteral("springDelayMs"), 80},
            {QStringLiteral("useSpringOpenItem"), true}
        }));
    CHECK_TRUE(fdt != nullptr);
    QObject* springTimer = fdt->findChild<QObject*>(QStringLiteral("springTimer"));
    CHECK_TRUE(springTimer != nullptr);
    // Simulate hover -> spring triggers cd to SubFolder
    CHECK_TRUE(QMetaObject::invokeMethod(springTimer, "start"));
    QTest::qWait(140);
    CHECK_TRUE(bridge.currentPath() == dirSub);

    // Navigate back and verify exit stops spring timer without navigation
    bridge.cd(dirA);
    QTest::qWait(40);
    CHECK_TRUE(QMetaObject::invokeMethod(springTimer, "start"));
    QTest::qWait(20);
    QMetaObject::invokeMethod(fdt.get(), "exited");
    QTest::qWait(120);
    CHECK_TRUE(bridge.currentPath() == dirA);

    if (!qmlWarnings.empty()) {
        for (const auto& w : qmlWarnings) {
            std::cerr << "QML WARNING: " << w.toStdString() << "\n";
        }
        return 1;
    }

    std::cout << "PHASE4_DND_TESTS_PASSED=1\n";
    std::cout << "QML_WARNINGS=0\n";
    return 0;
}
