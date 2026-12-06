// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_desktop.cpp — Desktop Icons Suite: ~/Desktop Layer, DnD & QML
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <iostream>
#include <vector>

using namespace tinexus::files;

#define CHECK_TRUE(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "FAILED: " #cond " at line " << __LINE__ << "\n"; \
            return 1;                                                        \
        }                                                                    \
    } while (0)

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
    const QString desktopDir = homeDir + QStringLiteral("/Desktop");
    const QString docsDir = homeDir + QStringLiteral("/Documents");
    const QString xdgData = root + QStringLiteral("/xdg_data");
    const QString xdgConfig = root + QStringLiteral("/xdg_config");
    QDir().mkpath(desktopDir);
    QDir().mkpath(docsDir);
    QDir().mkpath(xdgData + QStringLiteral("/Trash/files"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/info"));
    QDir().mkpath(xdgConfig + QStringLiteral("/tinexus"));

    qputenv("HOME", homeDir.toUtf8());
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgConfig.toUtf8());
    qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
    qputenv("TINEXUS_NO_DETACHED_LAUNCH", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);

    const QString deskFolder = desktopDir + QStringLiteral("/DeskProject");
    const QString deskFile = desktopDir + QStringLiteral("/note.txt");
    const QString docFile = docsDir + QStringLiteral("/from_files.txt");
    QDir().mkpath(deskFolder);
    CHECK_TRUE(writeFile(deskFile, "desktop-note"));
    CHECK_TRUE(writeFile(docFile, "files-app-note"));

    FilesBridge bridge(desktopDir);
    bridge.setDesktopMode(true);
    CHECK_TRUE(bridge.desktopMode());
    CHECK_TRUE(bridge.currentPath() == QDir(desktopDir).canonicalPath());
    CHECK_TRUE(bridge.fileModel()->count() == 2);

    // 1. Desktop openItem on a directory keeps Desktop pinned to ~/Desktop
    bridge.openItem(deskFolder, true);
    CHECK_TRUE(bridge.currentPath() == QDir(desktopDir).canonicalPath());

    // 2. Bidirectional DnD: Files App -> Desktop & Undo
    CHECK_TRUE(bridge.canDropPaths({docFile}, desktopDir, 0));
    CHECK_TRUE(bridge.performDropPaths({docFile}, desktopDir, 0));
    const QString droppedOnDesk = desktopDir + QStringLiteral("/from_files.txt");
    CHECK_TRUE(!QFileInfo::exists(docFile));
    CHECK_TRUE(QFileInfo::exists(droppedOnDesk));
    CHECK_TRUE(bridge.fileModel()->indexOfPath(droppedOnDesk) >= 0);
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(docFile));
    CHECK_TRUE(!QFileInfo::exists(droppedOnDesk));

    // 3. Desktop -> Files App folder & Undo
    CHECK_TRUE(bridge.performDropPaths({deskFile}, docsDir, 0));
    const QString movedToDocs = docsDir + QStringLiteral("/note.txt");
    CHECK_TRUE(QFileInfo::exists(movedToDocs));
    CHECK_TRUE(!QFileInfo::exists(deskFile));
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(deskFile));

    // 4. DesktopWindow.qml load + 0 warnings + selection + inline rename + perm delete guard
    static std::vector<QString> qmlWarnings;
    qmlWarnings.clear();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        if (type >= QtWarningMsg && containsWarningMsg(msg)) {
            qmlWarnings.push_back(msg);
        }
    });

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
    engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_DESKTOP_QML_MAIN)));
    CHECK_TRUE(!engine.rootObjects().isEmpty());
    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    CHECK_TRUE(win != nullptr);
    win->resize(1280, 720);
    win->show();
    QTest::qWait(120);

    // Inline rename commit on Desktop
    bridge.selectItem(deskFile);
    bridge.beginInlineRename(deskFile);
    CHECK_TRUE(bridge.inlineRenamePath() == deskFile);
    CHECK_TRUE(bridge.commitInlineRename(QStringLiteral("renamed_note.txt")));
    const QString renamedDeskFile = desktopDir + QStringLiteral("/renamed_note.txt");
    CHECK_TRUE(QFileInfo::exists(renamedDeskFile));
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(deskFile));

    // Confirm permanent delete modal gate (no unconfirmed delete)
    bridge.selectItem(deskFile);
    CHECK_TRUE(QMetaObject::invokeMethod(win, "requestPermanentDeleteSelected"));
    CHECK_TRUE(win->property("confirmDestroyVisible").toBool() == true);
    CHECK_TRUE(QFileInfo::exists(deskFile)); // still alive until confirmed!
    win->setProperty("confirmDestroyVisible", false);

    // Live inotify detection on ~/Desktop
    const QString liveFile = desktopDir + QStringLiteral("/live_created.txt");
    CHECK_TRUE(writeFile(liveFile, "live"));
    CHECK_TRUE(QTest::qWaitFor([&]() { return bridge.fileModel()->indexOfPath(liveFile) >= 0; }, 1500));

    if (!qmlWarnings.empty()) {
        for (const auto& w : qmlWarnings) {
            std::cerr << "QML WARNING: " << w.toStdString() << "\n";
        }
        return 1;
    }

    std::cout << "PHASE4C_DESKTOP_TESTS_PASSED=1\n";
    std::cout << "QML_WARNINGS=0\n";
    return 0;
}
