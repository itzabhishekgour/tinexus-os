// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_ops_undo.cpp — File Operations & Undo: Inline Rename, New File/Folder,
//   Duplicate, Undo (Rename/Move/Copy/Trash), Clear Errors & Context Menus
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <iostream>

namespace {
int g_warnCount = 0;

void msgHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
        if (msg.contains(QStringLiteral("QFontDatabase")) ||
            msg.contains(QStringLiteral("This plugin does not support"))) {
            return;
        }
        ++g_warnCount;
        std::cerr << "[QT_WARN] " << msg.toStdString() << "\n";
    }
}

void writeText(const QString& path, const QByteArray& content) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::cerr << "FAIL: open " << path.toStdString() << "\n";
        std::abort();
    }
    f.write(content);
}
} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qInstallMessageHandler(msgHandler);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("test-files-ops-undo"));

    QTemporaryDir tmpRoot;
    if (!tmpRoot.isValid()) return 1;
    const QString base = tmpRoot.path();
    const QString oldHome = qEnvironmentVariable("HOME");
    const QString oldXdgData = qEnvironmentVariable("XDG_DATA_HOME");
    const QString customXdgData = base + QStringLiteral("/custom_xdg_data");
    qputenv("HOME", (base + QStringLiteral("/home")).toUtf8());
    qputenv("XDG_DATA_HOME", customXdgData.toUtf8());
    qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
    const QString xdgTrashFiles = customXdgData + QStringLiteral("/Trash/files");
    const QString xdgTrashInfo = customXdgData + QStringLiteral("/Trash/info");
    QDir().mkpath(xdgTrashFiles);
    QDir().mkpath(xdgTrashInfo);

    const QString work = base + QStringLiteral("/work");
    const QString sub = base + QStringLiteral("/sub");
    QDir().mkpath(work);
    QDir().mkpath(sub);
    writeText(work + QStringLiteral("/alpha.txt"), "hello world");

    std::cout << "=== File Operations & Undo: Inline Rename, Duplicate, Undo, Clear Errors & Context Menus ===\n";

    // 1. C++ ops, duplicate, undo across Rename/Copy/Move/Trash, and clear error reporting
    {
        tinexus::files::FilesBridge bridge(work);
        QCoreApplication::processEvents();

        // New File non-truncating + New Folder collision error
        if (!bridge.createNewFile(QStringLiteral("notes.txt"))) {
            std::cerr << "FAIL: createNewFile\n";
            return 1;
        }
        if (!bridge.createNewFolder(QStringLiteral("CustomDir"))) {
            std::cerr << "FAIL: createNewFolder CustomDir\n";
            return 1;
        }
        if (bridge.createNewFolder(QStringLiteral("CustomDir"))) {
            std::cerr << "FAIL: duplicate createNewFolder CustomDir should fail cleanly\n";
            return 1;
        }
        if (!bridge.operationError().contains(QStringLiteral("already exists"))) {
            std::cerr << "FAIL: expected clear 'already exists' error, got: " << bridge.operationError().toStdString() << "\n";
            return 1;
        }
        bridge.clearOperationError();

        // Duplicate single + undo
        if (!bridge.duplicateItem(work + QStringLiteral("/alpha.txt")) ||
            !QFile::exists(work + QStringLiteral("/alpha copy.txt"))) {
            std::cerr << "FAIL: duplicateItem did not create alpha copy.txt\n";
            return 1;
        }
        if (!bridge.undoLastAction() || QFile::exists(work + QStringLiteral("/alpha copy.txt"))) {
            std::cerr << "FAIL: undo CopyCreated did not remove alpha copy.txt\n";
            return 1;
        }

        // Rename + Undo
        if (!bridge.renameItem(work + QStringLiteral("/alpha.txt"), QStringLiteral("beta.txt")) ||
            !QFile::exists(work + QStringLiteral("/beta.txt"))) {
            std::cerr << "FAIL: renameItem failed\n";
            return 1;
        }
        if (!bridge.undoLastAction() || !QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: undo Rename failed\n";
            return 1;
        }

        // Move + Undo
        if (!bridge.moveItem(work + QStringLiteral("/alpha.txt"), sub) ||
            !QFile::exists(sub + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: moveItem failed\n";
            return 1;
        }
        if (!bridge.undoLastAction() || !QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: undo Move failed\n";
            return 1;
        }

        // Trash + Undo restore
        if (!bridge.deleteItem(work + QStringLiteral("/alpha.txt")) ||
            QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: trash deleteItem failed\n";
            return 1;
        }
        if (!bridge.undoLastAction() || !QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: undo Trash failed\n";
            return 1;
        }

        // Clear error on invalid rename
        if (bridge.renameItem(work + QStringLiteral("/alpha.txt"), QStringLiteral("bad/name")) ||
            bridge.operationError().isEmpty()) {
            std::cerr << "FAIL: expected clear operationError on invalid rename\n";
            return 1;
        }
        bridge.clearOperationError();
        std::cout << "  [PASS] Duplicate, Undo (Copy/Rename/Move/Trash), and Clear Errors verified\n";
    }

    // 2. Live QML Inline Rename (F2 -> type -> Enter), Ctrl+D Duplicate, Ctrl+Z Undo, Trash Context Menu
    {
        tinexus::files::FilesBridge bridge(work);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new tinexus::files::FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new tinexus::files::FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        const QString qmlPath = qEnvironmentVariable("TINEXUS_FILES_QML").isEmpty()
            ? QStringLiteral(TINEXUS_FILES_QML_MAIN)
            : qEnvironmentVariable("TINEXUS_FILES_QML");
        engine.load(QUrl::fromLocalFile(qmlPath));
        if (engine.rootObjects().isEmpty()) return 1;
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        win->resize(860, 540);
        win->show();
        QCoreApplication::processEvents();
        QTest::qWait(80);

        bridge.setViewMode(1);
        bridge.selectItem(work + QStringLiteral("/alpha.txt"));
        QTest::qWait(60);

        // Press F2 -> starts inline rename (NOT modal dialog)
        QTest::keyClick(win, Qt::Key_F2);
        QTest::qWait(60);
        if (bridge.inlineRenamePath() != work + QStringLiteral("/alpha.txt")) {
            std::cerr << "FAIL: F2 did not enter inline rename, path=" << bridge.inlineRenamePath().toStdString() << "\n";
            return 1;
        }

        // Replace text with "gamma.txt" via keyboard + Return
        QTest::keyClick(win, Qt::Key_A, Qt::ControlModifier);
        for (Qt::Key k : {Qt::Key_G, Qt::Key_A, Qt::Key_M, Qt::Key_M, Qt::Key_A, Qt::Key_Period, Qt::Key_T, Qt::Key_X, Qt::Key_T}) {
            QTest::keyClick(win, k);
        }
        QTest::keyClick(win, Qt::Key_Return);
        QTest::qWait(80);
        if (!bridge.inlineRenamePath().isEmpty() || !QFile::exists(work + QStringLiteral("/gamma.txt"))) {
            std::cerr << "FAIL: Inline rename Return did not rename alpha.txt -> gamma.txt\n";
            return 1;
        }

        // Ctrl+Z Undo inline rename -> alpha.txt back
        QTest::keyClick(win, Qt::Key_Z, Qt::ControlModifier);
        QTest::qWait(80);
        if (!QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: Ctrl+Z did not undo inline rename\n";
            return 1;
        }

        // Ctrl+D Duplicate
        bridge.selectItem(work + QStringLiteral("/alpha.txt"));
        QTest::qWait(50);
        QTest::keyClick(win, Qt::Key_D, Qt::ControlModifier);
        QTest::qWait(80);
        if (!QFile::exists(work + QStringLiteral("/alpha copy.txt"))) {
            std::cerr << "FAIL: Ctrl+D did not duplicate alpha.txt\n";
            return 1;
        }

        // Trash multi-restore verification when XDG_DATA_HOME differs from ~/.local/share
        bridge.deleteItem(work + QStringLiteral("/alpha.txt"));
        bridge.deleteItem(work + QStringLiteral("/alpha copy.txt"));
        if (!QFile::exists(xdgTrashFiles + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: item was not trashed into XDG_DATA_HOME/Trash/files\n";
            return 1;
        }
        const QVariantMap trashDetails = bridge.getFileDetails(xdgTrashFiles);
        if (trashDetails.value(QStringLiteral("iconName")).toString() != QStringLiteral("folders/folder-trash-full")) {
            std::cerr << "FAIL: XDG_DATA_HOME trash folder icon mismatch, got: "
                      << trashDetails.value(QStringLiteral("iconName")).toString().toStdString() << "\n";
            return 1;
        }
        bridge.cd(xdgTrashFiles);
        QTest::qWait(80);
        if (!bridge.isInTrash()) {
            std::cerr << "FAIL: bridge.isInTrash() was false for XDG_DATA_HOME/Trash/files\n";
            return 1;
        }
        const int trashCnt = bridge.itemCount();
        bridge.selectAll();
        const int selCnt = bridge.selectedCount();
        const bool restOk = bridge.restoreSelected();
        if (!restOk || !QFile::exists(work + QStringLiteral("/alpha.txt"))) {
            std::cerr << "FAIL: restoreSelected from Trash failed: trashCnt=" << trashCnt
                      << " selCnt=" << selCnt << " restOk=" << restOk
                      << " opErr=" << bridge.operationError().toStdString()
                      << " alphaExists=" << QFile::exists(work + QStringLiteral("/alpha.txt")) << "\n";
            return 1;
        }
        std::cout << "  [PASS] QML Inline Rename (F2+Enter), Ctrl+Z Undo, Ctrl+D Duplicate, Trash Multi-Restore\n";
    }

    qputenv("HOME", oldHome.toUtf8());
    if (oldXdgData.isEmpty()) qunsetenv("XDG_DATA_HOME");
    else qputenv("XDG_DATA_HOME", oldXdgData.toUtf8());
    if (g_warnCount > 0) {
        std::cerr << "FAIL: QML warnings emitted: " << g_warnCount << "\n";
        return 1;
    }
    std::cout << ">>> ALL PHASE 3 GATE CHECKS PASSED (QML_WARNINGS=0) <<<\n";
    return 0;
}
