// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_views_model.cpp — Model & Sorting Suite: QAbstractListModel, Sorting,
//   Per-Folder View Memory, Selection, Type-to-Jump & Keyboard Shortcuts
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
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtTest/QSignalSpy>
#include <QtCore/QTemporaryDir>
#include <iostream>
#include <vector>
#include <utime.h>
#include <sys/stat.h>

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

void writeFileWithTime(const QString& path, qint64 bytes, time_t mtimeSec) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::cerr << "FAIL: cannot open " << path.toStdString() << "\n";
        std::abort();
    }
    if (bytes > 0) {
        f.write(QByteArray(static_cast<int>(bytes), 'A'));
    }
    f.close();
    struct utimbuf tb{};
    tb.actime = mtimeSec;
    tb.modtime = mtimeSec;
    ::utime(path.toUtf8().constData(), &tb);
}

QQuickItem* findByText(QQuickItem* root, const QString& text) {
    if (!root || !root->isVisible()) return nullptr;
    if (root->property("text").toString() == text) return root;
    for (QQuickItem* ch : root->childItems()) {
        if (auto* f = findByText(ch, text)) return f;
    }
    return nullptr;
}
} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qInstallMessageHandler(msgHandler);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("test-files-views-model"));

    QTemporaryDir tmpRoot;
    if (!tmpRoot.isValid()) {
        std::cerr << "FAIL: invalid temporary directory\n";
        return 1;
    }
    const QString base = tmpRoot.path();
    const QString oldHome = qEnvironmentVariable("HOME");
    const QString oldXdg = qEnvironmentVariable("XDG_CONFIG_HOME");
    qputenv("HOME", (base + QStringLiteral("/home")).toUtf8());
    qputenv("XDG_CONFIG_HOME", (base + QStringLiteral("/xdg")).toUtf8());

    const QString dirA = base + QStringLiteral("/DirA");
    const QString dirB = base + QStringLiteral("/DirB");
    QDir().mkpath(base + QStringLiteral("/home/.local/share/Trash/files"));
    QDir().mkpath(base + QStringLiteral("/home/.local/share/Trash/info"));
    QDir().mkpath(base + QStringLiteral("/xdg"));
    QDir().mkpath(dirA + QStringLiteral("/AlphaSub"));
    QDir().mkpath(dirB);

    // Distinct sizes and timestamps designed to catch naive string sorting:
    //   small.txt:   9 B      (oldest: 1700000100) -> "9 B"
    //   medium.pdf:  2048 B   (newest: 1700000300) -> "2.0 KB" ("2.0 KB" < "9 B" lexicographically!)
    //   big.xlsx:    15360 B  (middle: 1700000200) -> "15.0 KB" ("15.0 KB" < "2.0 KB" < "9 B" lexicographically!)
    writeFileWithTime(dirA + QStringLiteral("/small.txt"), 9, 1700000100);
    writeFileWithTime(dirA + QStringLiteral("/big.xlsx"), 15360, 1700000200);
    writeFileWithTime(dirA + QStringLiteral("/medium.pdf"), 2048, 1700000300);
    writeFileWithTime(dirA + QStringLiteral("/.hidden.txt"), 12, 1700000400);
    writeFileWithTime(dirB + QStringLiteral("/other.txt"), 100, 1700000100);

    std::cout << "=== Model & Sorting Suite: QAbstractListModel, Sorting, View Memory, Type-to-Jump, QML Shortcuts ===\n";

    // 1. Model roles & numeric Modified / Size / Kind sorting
    {
        tinexus::files::FilesBridge bridge(dirA);
        auto* model = bridge.fileModel();
        if (!model || model->rowCount() != 4) { // AlphaSub + 3 visible files
            std::cerr << "FAIL: expected 4 rows in DirA, got " << (model ? model->rowCount() : -1) << "\n";
            return 1;
        }
        const auto roles = model->roleNames();
        for (const char* req : {"name", "path", "isDir", "sizeBytes", "sizeStr", "modifiedMs", "modified", "iconName", "kind", "tag"}) {
            if (!roles.values().contains(QByteArray(req))) {
                std::cerr << "FAIL: missing role " << req << "\n";
                return 1;
            }
        }

        // Size ASC: AlphaSub (dir first!), small.txt (9 B), medium.pdf (2048 B), big.xlsx (15360 B)
        bridge.sortBy(QStringLiteral("size"), true);
        auto rowName = [&](int r) { return model->data(model->index(r, 0), tinexus::files::FileEntryListModel::NameRole).toString(); };
        if (rowName(0) != QStringLiteral("AlphaSub") ||
            rowName(1) != QStringLiteral("small.txt") ||
            rowName(2) != QStringLiteral("medium.pdf") ||
            rowName(3) != QStringLiteral("big.xlsx")) {
            std::cerr << "FAIL: size ASC order wrong: "
                      << rowName(0).toStdString() << ", " << rowName(1).toStdString() << ", "
                      << rowName(2).toStdString() << ", " << rowName(3).toStdString() << "\n";
            return 1;
        }

        // Size DESC: AlphaSub (dir first!), big.xlsx (15360), medium.pdf (2048), small.txt (9)
        bridge.sortBy(QStringLiteral("size"), false);
        if (rowName(0) != QStringLiteral("AlphaSub") ||
            rowName(1) != QStringLiteral("big.xlsx") ||
            rowName(2) != QStringLiteral("medium.pdf") ||
            rowName(3) != QStringLiteral("small.txt")) {
            std::cerr << "FAIL: size DESC order wrong\n";
            return 1;
        }

        // Modified ASC: AlphaSub, small.txt (100), big.xlsx (200), medium.pdf (300)
        bridge.sortBy(QStringLiteral("modified"), true);
        if (rowName(1) != QStringLiteral("small.txt") ||
            rowName(2) != QStringLiteral("big.xlsx") ||
            rowName(3) != QStringLiteral("medium.pdf")) {
            std::cerr << "FAIL: modified ASC order wrong\n";
            return 1;
        }

        // Modified DESC: AlphaSub, medium.pdf (300), big.xlsx (200), small.txt (100)
        bridge.sortBy(QStringLiteral("modified"), false);
        if (rowName(1) != QStringLiteral("medium.pdf") ||
            rowName(2) != QStringLiteral("big.xlsx") ||
            rowName(3) != QStringLiteral("small.txt")) {
            std::cerr << "FAIL: modified DESC order wrong\n";
            return 1;
        }

        // Kind ASC: AlphaSub (Folder), medium.pdf ("PDF"), big.xlsx ("Spreadsheet"), small.txt ("Text")
        bridge.sortBy(QStringLiteral("kind"), true);
        if (rowName(1) != QStringLiteral("medium.pdf") ||
            rowName(2) != QStringLiteral("big.xlsx") ||
            rowName(3) != QStringLiteral("small.txt")) {
            std::cerr << "FAIL: kind ASC order wrong\n";
            return 1;
        }

        // Incremental O(1) dataChanged on tag update (must NOT reset model)
        QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
        QSignalSpy dataSpy(model, &QAbstractItemModel::dataChanged);
        bridge.setTagOnItem(dirA + QStringLiteral("/medium.pdf"), QStringLiteral("Blue"));
        if (resetSpy.count() != 0 || dataSpy.count() < 1) {
            std::cerr << "FAIL: tag update should emit dataChanged without resetting model (reset="
                      << resetSpy.count() << " data=" << dataSpy.count() << ")\n";
            return 1;
        }
        bridge.setTagOnItem(dirA + QStringLiteral("/medium.pdf"), QString());

        // Set per-folder view memory for DirA (List + size DESC) and DirB (Gallery + name ASC)
        bridge.setViewMode(1);
        bridge.sortBy(QStringLiteral("size"), false);
        bridge.cd(dirB);
        bridge.setViewMode(3);
        bridge.sortBy(QStringLiteral("name"), true);
        bridge.cd(dirA);
        if (bridge.currentViewMode() != 1 || bridge.sortColumn() != QStringLiteral("size") || bridge.sortAscending()) {
            std::cerr << "FAIL: DirA per-folder memory did not restore in-session\n";
            return 1;
        }
        std::cout << "  [PASS] Model roles, numeric Size/Modified/Kind sorting, O(1) dataChanged, and in-session view memory\n";
    }

    // 2. Per-folder view memory persisted across bridge restarts + Type-to-Jump
    {
        tinexus::files::FilesBridge bridge(dirB);
        if (bridge.currentViewMode() != 3 || bridge.sortColumn() != QStringLiteral("name") || !bridge.sortAscending()) {
            std::cerr << "FAIL: DirB per-folder memory did not persist across restart\n";
            return 1;
        }
        bridge.cd(dirA);
        if (bridge.currentViewMode() != 1 || bridge.sortColumn() != QStringLiteral("size") || bridge.sortAscending()) {
            std::cerr << "FAIL: DirA per-folder memory did not persist across restart\n";
            return 1;
        }
        const int hit = bridge.jumpToPrefix(QStringLiteral("med"));
        if (hit < 0 || bridge.selectedPath() != dirA + QStringLiteral("/medium.pdf")) {
            std::cerr << "FAIL: jumpToPrefix('med') failed, hit=" << hit << " sel=" << bridge.selectedPath().toStdString() << "\n";
            return 1;
        }
        std::cout << "  [PASS] Per-folder view memory across restart + jumpToPrefix\n";
    }

    // 3. Live QML window shortcut & type-to-jump & Shift+Delete confirmation test
    {
        tinexus::files::FilesBridge bridge(dirA);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new tinexus::files::FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new tinexus::files::FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        const QString qmlPath = qEnvironmentVariable("TINEXUS_FILES_QML").isEmpty()
            ? QStringLiteral(TINEXUS_FILES_QML_MAIN)
            : qEnvironmentVariable("TINEXUS_FILES_QML");
        engine.load(QUrl::fromLocalFile(qmlPath));
        if (engine.rootObjects().isEmpty()) {
            std::cerr << "FAIL: QML failed to load\n";
            return 1;
        }
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        win->resize(860, 540);
        win->show();
        QCoreApplication::processEvents();
        QTest::qWait(80);

        // Ctrl+1 / Ctrl+2 / Ctrl+3 / Ctrl+4 view shortcuts
        QTest::keyClick(win, Qt::Key_1, Qt::ControlModifier);
        QTest::qWait(40);
        if (bridge.currentViewMode() != 0) { std::cerr << "FAIL: Ctrl+1 did not switch to Grid\n"; return 1; }
        QTest::keyClick(win, Qt::Key_2, Qt::ControlModifier);
        QTest::qWait(40);
        if (bridge.currentViewMode() != 1) { std::cerr << "FAIL: Ctrl+2 did not switch to List\n"; return 1; }

        // Ctrl+H hidden toggle
        const int beforeHidden = bridge.itemCount();
        QTest::keyClick(win, Qt::Key_H, Qt::ControlModifier);
        QTest::qWait(40);
        if (bridge.itemCount() != beforeHidden + 1 || !bridge.showHiddenFiles()) {
            std::cerr << "FAIL: Ctrl+H did not show .hidden.txt\n";
            return 1;
        }
        QTest::keyClick(win, Qt::Key_H, Qt::ControlModifier);
        QTest::qWait(40);

        // Type-to-jump via real keyboard input
        QTest::keyClick(win, Qt::Key_S);
        QTest::keyClick(win, Qt::Key_M);
        QTest::keyClick(win, Qt::Key_A);
        QTest::qWait(40);
        if (bridge.selectedPath() != dirA + QStringLiteral("/small.txt")) {
            std::cerr << "FAIL: QML type-to-jump 'sma' selected " << bridge.selectedPath().toStdString() << "\n";
            return 1;
        }
        QTest::keyClick(win, Qt::Key_Escape);
        QTest::qWait(30);

        // Ctrl+A selectAll
        QTest::keyClick(win, Qt::Key_A, Qt::ControlModifier);
        QTest::qWait(30);
        if (bridge.selectedCount() != bridge.itemCount()) {
            std::cerr << "FAIL: Ctrl+A did not select all items\n";
            return 1;
        }

        // Shift+Delete MUST ask confirmation & Cancel must preserve file
        bridge.selectItem(dirA + QStringLiteral("/small.txt"));
        QTest::qWait(30);
        QTest::keyClick(win, Qt::Key_Delete, Qt::ShiftModifier);
        QTest::qWait(100);
        if (!win->property("confirmDestroyVisible").toBool()) {
            std::cerr << "FAIL: Shift+Delete did not open confirmation dialog\n";
            return 1;
        }
        auto* cancelTxt = findByText(win->contentItem(), QStringLiteral("Cancel"));
        if (!cancelTxt || !cancelTxt->parentItem()) {
            std::cerr << "FAIL: Cancel button missing in Shift+Delete modal\n";
            return 1;
        }
        QPointF pt = cancelTxt->parentItem()->mapToScene(QPointF(cancelTxt->parentItem()->width() * 0.5, cancelTxt->parentItem()->height() * 0.5));
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, pt.toPoint());
        QTest::qWait(100);
        if (win->property("confirmDestroyVisible").toBool() || !QFile::exists(dirA + QStringLiteral("/small.txt"))) {
            std::cerr << "FAIL: Cancel did not dismiss modal safely or deleted file\n";
            return 1;
        }
        std::cout << "  [PASS] QML shortcuts (Ctrl+1/2, Ctrl+H, Ctrl+A, Shift+Delete confirm+cancel, Type-to-Jump)\n";
    }

    qputenv("HOME", oldHome.toUtf8());
    qputenv("XDG_CONFIG_HOME", oldXdg.toUtf8());
    if (g_warnCount > 0) {
        std::cerr << "FAIL: QML warnings emitted: " << g_warnCount << "\n";
        return 1;
    }
    std::cout << ">>> ALL PHASE 2 GATE CHECKS PASSED (QML_WARNINGS=0) <<<\n";
    return 0;
}
