// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_desktop.cpp — Desktop Icons Suite: Layout, Selection, Menu & QML
// ============================================================================
#include "AsyncThumbnailProvider.hpp"
#include "DesktopLayoutStore.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include <files/trash_manager.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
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
    const QString xdgState = root + QStringLiteral("/xdg_state");
    QDir().mkpath(desktopDir);
    QDir().mkpath(docsDir);
    QDir().mkpath(xdgData + QStringLiteral("/Trash/files"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/info"));
    QDir().mkpath(xdgConfig + QStringLiteral("/tinexus"));
    QDir().mkpath(xdgState + QStringLiteral("/tinexus"));

    qputenv("HOME", homeDir.toUtf8());
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgConfig.toUtf8());
    qputenv("XDG_STATE_HOME", xdgState.toUtf8());
    qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
    qputenv("TINEXUS_NO_DETACHED_LAUNCH", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);

    const QString deskFolder = desktopDir + QStringLiteral("/DeskProject");
    const QString deskFile = desktopDir + QStringLiteral("/note.txt");
    const QString deskPdf = desktopDir + QStringLiteral("/report_final_2026_approved_copy.pdf");
    const QString docFile = docsDir + QStringLiteral("/from_files.txt");
    QDir().mkpath(deskFolder);
    CHECK_TRUE(writeFile(deskFile, "desktop-note"));
    CHECK_TRUE(writeFile(deskPdf, "not-a-real-pdf-forces-icon-fallback"));
    CHECK_TRUE(writeFile(docFile, "files-app-note"));

    FilesBridge bridge(desktopDir);
    bridge.setDesktopMode(true);
    CHECK_TRUE(bridge.desktopMode());
    CHECK_TRUE(bridge.currentPath() == QDir(desktopDir).canonicalPath());
    CHECK_TRUE(bridge.fileModel()->count() == 3);

    // 0. No item auto-selected on desktop startup
    CHECK_TRUE(bridge.selectedCount() == 0);

    // 1. Desktop openItem on a directory keeps Desktop pinned to ~/Desktop
    bridge.openItem(deskFolder, true);
    CHECK_TRUE(bridge.currentPath() == QDir(desktopDir).canonicalPath());

    // 2. Free placement persistence, clamping on resolution shrink, Clean Up & Sort By
    bridge.setDesktopViewport(1200, 640);
    bridge.moveDesktopItem(deskFile, 920, 460);
    auto movedPos = bridge.desktopIconPosition(deskFile);
    CHECK_TRUE(movedPos.value(QStringLiteral("x")).toInt() == 920);
    CHECK_TRUE(movedPos.value(QStringLiteral("y")).toInt() == 460);

    // Shrink viewport -> icon MUST clamp inside new usable bounds (never off-screen)
    bridge.setDesktopViewport(640, 360);
    auto clampedPos = bridge.desktopIconPosition(deskFile);
    CHECK_TRUE(clampedPos.value(QStringLiteral("x")).toInt() <= 640 - DesktopLayoutStore::kDefaultCellWidth);
    CHECK_TRUE(clampedPos.value(QStringLiteral("y")).toInt() <= 360 - DesktopLayoutStore::kDefaultCellHeight);

    // Persistence survives reload in a fresh DesktopLayoutStore instance
    DesktopLayoutStore reloaded;
    CHECK_TRUE(reloaded.load());
    CHECK_TRUE(reloaded.hasPosition(QStringLiteral("note.txt")));
    CHECK_TRUE(reloaded.positionFor(QStringLiteral("note.txt")).x() == clampedPos.value(QStringLiteral("x")).toInt());

    // Sort By & Clean Up persist order and snap to grid
    bridge.sortDesktopBy(QStringLiteral("name"), false);
    CHECK_TRUE(bridge.sortColumn() == QStringLiteral("name"));
    CHECK_TRUE(bridge.sortAscending() == false);
    bridge.cleanUpDesktop();
    auto cleanPos = bridge.desktopIconPosition(bridge.entryPathAt(0));
    CHECK_TRUE(cleanPos.value(QStringLiteral("x")).toInt() == 0);
    CHECK_TRUE(cleanPos.value(QStringLiteral("y")).toInt() == 0);

    // 3. Arrow key navigation & Select All
    bridge.clearSelection();
    bridge.navigateDesktopArrow(0, 1, false);
    CHECK_TRUE(bridge.selectedCount() == 1);
    const QString firstSel = bridge.selectedPath();
    bridge.navigateDesktopArrow(0, 1, true);
    CHECK_TRUE(bridge.selectedCount() == 2);
    CHECK_TRUE(firstSel != bridge.selectedPath() || bridge.selectedCount() == 2);
    bridge.selectAll();
    CHECK_TRUE(bridge.selectedCount() == 3);

    // 4. Multi-select Get Info summary
    const QVariantMap multiSum = bridge.getMultiFileSummary(bridge.selectedPaths());
    CHECK_TRUE(multiSum.value(QStringLiteral("count")).toInt() == 3);
    CHECK_TRUE(multiSum.value(QStringLiteral("fileCount")).toInt() == 2);
    CHECK_TRUE(multiSum.value(QStringLiteral("dirCount")).toInt() == 1);

    // 5. Open Terminal failure reporting when no terminal is available
    qputenv("TINEXUS_TEST_NO_TERMINAL", "1");
    bridge.openInTerminal(desktopDir);
    CHECK_TRUE(!bridge.operationError().isEmpty());
    bridge.clearOperationError();
    qunsetenv("TINEXUS_TEST_NO_TERMINAL");

    // 6. Bidirectional DnD: Files App -> Desktop & Undo
    CHECK_TRUE(bridge.canDropPaths({docFile}, desktopDir, 0));
    CHECK_TRUE(bridge.performDropPaths({docFile}, desktopDir, 0));
    const QString droppedOnDesk = desktopDir + QStringLiteral("/from_files.txt");
    CHECK_TRUE(!QFileInfo::exists(docFile));
    CHECK_TRUE(QFileInfo::exists(droppedOnDesk));
    CHECK_TRUE(bridge.fileModel()->indexOfPath(droppedOnDesk) >= 0);
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(docFile));
    CHECK_TRUE(!QFileInfo::exists(droppedOnDesk));

    // 7. Desktop -> Files App folder & Undo
    CHECK_TRUE(bridge.performDropPaths({deskFile}, docsDir, 0));
    const QString movedToDocs = docsDir + QStringLiteral("/note.txt");
    CHECK_TRUE(QFileInfo::exists(movedToDocs));
    CHECK_TRUE(!QFileInfo::exists(deskFile));
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(deskFile));

    // 8. DesktopWindow.qml load + 0 warnings + ellipsis + validation + modals + secondary mode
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

    // Label ellipsis helper preserves ellipsis and extension
    QVariant formatted;
    CHECK_TRUE(QMetaObject::invokeMethod(win, "formatDisplayLabel",
                                         Q_RETURN_ARG(QVariant, formatted),
                                         Q_ARG(QVariant, QStringLiteral("report_final_2026_approved_copy.pdf"))));
    CHECK_TRUE(formatted.toString().contains(QStringLiteral("…")));
    CHECK_TRUE(formatted.toString().endsWith(QStringLiteral(".pdf")));

    // New Folder inline validation helper
    QVariant badVal, okVal;
    CHECK_TRUE(QMetaObject::invokeMethod(win, "validateFolderName",
                                         Q_RETURN_ARG(QVariant, badVal),
                                         Q_ARG(QVariant, QStringLiteral("bad/name"))));
    CHECK_TRUE(!badVal.toString().isEmpty());
    CHECK_TRUE(QMetaObject::invokeMethod(win, "validateFolderName",
                                         Q_RETURN_ARG(QVariant, okVal),
                                         Q_ARG(QVariant, QStringLiteral("Valid Folder"))));
    CHECK_TRUE(okVal.toString().isEmpty());

    // Inline rename commit on Desktop
    bridge.selectItem(deskFile);
    bridge.beginInlineRename(deskFile);
    CHECK_TRUE(bridge.inlineRenamePath() == deskFile);
    CHECK_TRUE(bridge.commitInlineRename(QStringLiteral("renamed_note.txt")));
    const QString renamedDeskFile = desktopDir + QStringLiteral("/renamed_note.txt");
    CHECK_TRUE(QFileInfo::exists(renamedDeskFile));
    CHECK_TRUE(bridge.undoLastAction());
    CHECK_TRUE(QFileInfo::exists(deskFile));

    // Confirm permanent delete modal gate lists exact filenames
    bridge.setSelectedPaths({deskFile, deskPdf});
    CHECK_TRUE(QMetaObject::invokeMethod(win, "requestPermanentDeleteSelected"));
    CHECK_TRUE(win->property("confirmDestroyVisible").toBool() == true);
    CHECK_TRUE(win->property("confirmDestroyPaths").toStringList().size() == 2);
    CHECK_TRUE(QFileInfo::exists(deskFile));
    win->setProperty("confirmDestroyVisible", false);

    // Multi-select Get Info opens summary mode
    CHECK_TRUE(QMetaObject::invokeMethod(win, "openProperties", Q_ARG(QVariant, QString())));
    CHECK_TRUE(win->property("propertiesVisible").toBool() == true);
    CHECK_TRUE(win->property("propertiesIsMulti").toBool() == true);
    win->setProperty("propertiesVisible", false);

    // Secondary screen hides icons while remaining valid
    win->setProperty("isPrimaryScreen", false);
    QTest::qWait(40);
    win->setProperty("isPrimaryScreen", true);
    QTest::qWait(40);

    // 9. Real Qt pointer verification: single click, Ctrl+click, Shift+click (single signal!),
    //    rubber-band marquee drag, and free icon drag persisted to disk
    bridge.cleanUpDesktop();
    bridge.clearSelection();
    QTest::qWait(60);
    // Item 0 sits at canvas (0,0) -> window (12,12) .. (102,108) -> center (57,60)
    // Item 1 at (57,164), Item 2 at (57,268)
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(57, 60));
    QTest::qWait(40);
    CHECK_TRUE(bridge.selectedCount() == 1);

    // Ctrl+click on item 2 toggles it into selection (multi-select = 2)
    QTest::mouseClick(win, Qt::LeftButton, Qt::ControlModifier, QPoint(57, 268));
    QTest::qWait(40);
    CHECK_TRUE(bridge.selectedCount() == 2);

    // Shift+click after selecting item 0 must emit selectedPathsChanged ONCE (no double selectRange)
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(57, 60));
    QTest::qWait(30);
    int rangeSignals = 0;
    auto conn = QObject::connect(&bridge, &FilesBridge::selectedPathsChanged,
                                 [&]() { ++rangeSignals; });
    QTest::mouseClick(win, Qt::LeftButton, Qt::ShiftModifier, QPoint(57, 268));
    QTest::qWait(40);
    QObject::disconnect(conn);
    CHECK_TRUE(bridge.selectedCount() == 3);
    CHECK_TRUE(rangeSignals == 1);

    // Click empty space clears selection
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(760, 420));
    QTest::qWait(40);
    CHECK_TRUE(bridge.selectedCount() == 0);

    // Rubber-band drag covering items 0 & 1
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, QPoint(240, 20));
    QTest::mouseMove(win, QPoint(120, 120), 15);
    QTest::mouseMove(win, QPoint(16, 200), 15);
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, QPoint(16, 200));
    QTest::qWait(40);
    CHECK_TRUE(bridge.selectedCount() >= 2);

    // Free-drag item 0 to right side and confirm new coordinates persisted
    const QString dragTarget = bridge.entryPathAt(0);
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(57, 60));
    QTest::qWait(30);
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, QPoint(57, 60));
    QTest::mouseMove(win, QPoint(280, 190), 15);
    QTest::mouseMove(win, QPoint(520, 310), 15);
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, QPoint(520, 310));
    QTest::qWait(50);
    const auto draggedPos = bridge.desktopIconPosition(dragTarget);
    CHECK_TRUE(draggedPos.value(QStringLiteral("x")).toInt() > 350);
    CHECK_TRUE(draggedPos.value(QStringLiteral("y")).toInt() > 180);

    // Collision-free snap: dropping item A directly onto item B snaps A to nearest free slot
    {
        DesktopLayoutStore store;
        const int uw = 300; // 3 cols of 98px
        const int uh = 220; // 2 rows of 104px -> 6 total slots
        const QStringList names = {QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("c.txt")};
        store.setPosition(QStringLiteral("a.txt"), 0, 0, uw, uh);
        store.setPosition(QStringLiteral("b.txt"), 98, 0, uw, uh);
        store.setPosition(QStringLiteral("c.txt"), 0, 104, uw, uh);
        // Drop a.txt directly onto b.txt (98, 0)
        CHECK_TRUE(store.moveItem(QStringLiteral("a.txt"), 98, 0, names, uw, uh));
        const QPoint pa = store.positionFor(QStringLiteral("a.txt"));
        const QPoint pb = store.positionFor(QStringLiteral("b.txt"));
        CHECK_TRUE(std::abs(pa.x() - pb.x()) >= 84 || std::abs(pa.y() - pb.y()) >= 90);
        CHECK_TRUE(pa.x() >= 0 && pa.x() <= uw - DesktopLayoutStore::kDefaultCellWidth);
        CHECK_TRUE(pa.y() >= 0 && pa.y() <= uh - DesktopLayoutStore::kDefaultCellHeight);

        // Multi-selection preserves exact relative layout when dragged into open space
        store.setPosition(QStringLiteral("a.txt"), 0, 0, 600, 400);
        store.setPosition(QStringLiteral("b.txt"), 0, 104, 600, 400);
        CHECK_TRUE(store.moveItems({QStringLiteral("a.txt"), QStringLiteral("b.txt")}, 196, 104, names, 600, 400));
        const QPoint ma = store.positionFor(QStringLiteral("a.txt"));
        const QPoint mb = store.positionFor(QStringLiteral("b.txt"));
        CHECK_TRUE(ma == QPoint(196, 104));
        CHECK_TRUE(mb == QPoint(196, 208));

        // Full desktop: 6/6 slots occupied -> dropping f0 onto f1 keeps f0 at its own slot (zero overlap, in-bounds)
        const QStringList fullNames = {
            QStringLiteral("f0"), QStringLiteral("f1"), QStringLiteral("f2"),
            QStringLiteral("f3"), QStringLiteral("f4"), QStringLiteral("f5")
        };
        DesktopLayoutStore fullStore;
        fullStore.cleanUpPositions(fullNames, uw, uh);
        const QPoint before = fullStore.positionFor(QStringLiteral("f0"));
        const QPoint target = fullStore.positionFor(QStringLiteral("f1"));
        fullStore.moveItem(QStringLiteral("f0"), target.x(), target.y(), fullNames, uw, uh);
        CHECK_TRUE(fullStore.positionFor(QStringLiteral("f0")) == before);
        // 7th item when all 6 slots are taken -> refuses atomically without stacking off screen
        QStringList overfullNames = fullNames;
        overfullNames.append(QStringLiteral("f6"));
        const QPoint f6Prev = QPoint(40, 40);
        fullStore.setPosition(QStringLiteral("f6"), f6Prev.x(), f6Prev.y(), uw, uh);
        CHECK_TRUE(!fullStore.moveItem(QStringLiteral("f6"), target.x(), target.y(), overfullNames, uw, uh));
        CHECK_TRUE(fullStore.positionFor(QStringLiteral("f6")) == f6Prev);
    }

    // Inline New Folder + empty rename keeps existing name with zero error
    {
        CHECK_TRUE(bridge.createNewFolder(QStringLiteral("New Folder")));
        const QString nfPath = bridge.selectedPath();
        CHECK_TRUE(nfPath.endsWith(QStringLiteral("/New Folder")));
        bridge.beginInlineRename(nfPath);
        CHECK_TRUE(bridge.commitInlineRename(QStringLiteral("")));
        CHECK_TRUE(bridge.operationError().isEmpty());
        CHECK_TRUE(QFileInfo::exists(nfPath));
    }

    // Permanent delete outside Trash must actually remove the item, NOT trash it and NOT push Undo
    {
        const QString permFile = desktopDir + QStringLiteral("/perm_delete_me.txt");
        CHECK_TRUE(writeFile(permFile, "gone"));
        bridge.refresh();
        const QString trashFilesDir = QDir::cleanPath(
            QString::fromStdString((TrashManager::instance().get_trash_dir() / "files").string()));
        const int undoBefore = bridge.canUndo() ? 1 : 0;
        const qsizetype trashBefore = QDir(trashFilesDir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
        bridge.selectItem(permFile);
        CHECK_TRUE(bridge.deleteSelected(true));
        CHECK_TRUE(!QFileInfo::exists(permFile));
        const qsizetype trashAfter = QDir(trashFilesDir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
        CHECK_TRUE(trashAfter == trashBefore);
        if (undoBefore == 0) {
            CHECK_TRUE(!bridge.canUndo());
        }
        // Single-item deleteItem(path, true) outside Trash must also permanently delete
        const QString permSingle = desktopDir + QStringLiteral("/perm_single.txt");
        CHECK_TRUE(writeFile(permSingle, "gone2"));
        bridge.refresh();
        CHECK_TRUE(bridge.deleteItem(permSingle, true));
        CHECK_TRUE(!QFileInfo::exists(permSingle));
        CHECK_TRUE(QDir(trashFilesDir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() == trashBefore);

        // D-001: Snapshot permanent delete must remove ONLY dialog snapshot paths, never live selection.
        const QString snapDel = desktopDir + QStringLiteral("/snap_del.txt");
        const QString snapKeep = desktopDir + QStringLiteral("/snap_keep.txt");
        CHECK_TRUE(writeFile(snapDel, "remove"));
        CHECK_TRUE(writeFile(snapKeep, "keep"));
        bridge.refresh();
        // Guard: test paths must live strictly inside temp directory.
        CHECK_TRUE(snapDel.startsWith(root));
        CHECK_TRUE(snapKeep.startsWith(root));
        bridge.selectItem(snapDel);
        const QStringList dialogSnapshot = bridge.selectedPaths();
        bridge.selectAll(); // simulate selection changing while dialog is open
        CHECK_TRUE(bridge.selectedPaths().contains(snapKeep));
        CHECK_TRUE(!bridge.deletePathsPermanently(dialogSnapshot, false));
        CHECK_TRUE(QFileInfo::exists(snapDel));
        CHECK_TRUE(bridge.deletePathsPermanently(dialogSnapshot, true));
        CHECK_TRUE(!QFileInfo::exists(snapDel));
        CHECK_TRUE(QFileInfo::exists(snapKeep));
        CHECK_TRUE(QDir(trashFilesDir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() == trashBefore);

        // D-001: No desktop Shortcut may remain enabled while any modal is open.
        for (const char* modalProp : {"confirmDestroyVisible", "propertiesVisible", "openWithDialogVisible"}) {
            win->setProperty(modalProp, true);
            QTest::qWait(20);
            const auto shortcuts = win->findChildren<QObject*>();
            int checkedShortcuts = 0;
            for (QObject* obj : shortcuts) {
                if (!obj || QString::fromLatin1(obj->metaObject()->className()).indexOf(QStringLiteral("Shortcut")) < 0) {
                    continue;
                }
                ++checkedShortcuts;
                if (obj->property("enabled").toBool()) {
                    std::cerr << "FAIL: Shortcut remained enabled while " << modalProp << "=true: "
                              << obj->property("sequence").toString().toStdString() << "\n";
                    return 1;
                }
            }
            CHECK_TRUE(checkedShortcuts >= 12);
            win->setProperty(modalProp, false);
            QTest::qWait(20);
        }
        // Verify Ctrl+A does not change selection while confirmDestroyVisible is true.
        bridge.selectItem(snapKeep);
        win->setProperty("confirmDestroyVisible", true);
        QTest::qWait(20);
        QTest::keyClick(win, Qt::Key_A, Qt::ControlModifier);
        QTest::qWait(20);
        CHECK_TRUE(bridge.selectedCount() == 1 && bridge.selectedPath() == snapKeep);
        win->setProperty("confirmDestroyVisible", false);
        QTest::qWait(20);
    }

    // Live inotify detection on ~/Desktop
    const QString liveFile = desktopDir + QStringLiteral("/live_created.txt");
    CHECK_TRUE(writeFile(liveFile, "live"));
    CHECK_TRUE(QTest::qWaitFor([&]() { return bridge.fileModel()->indexOfPath(liveFile) >= 0; }, 1500));

    // Deferred external drag regression: scheduling a drag from QML must defer out
    // of onPositionChanged, safely bail when LeftButton is no longer held, clear
    // drag hover state via externalDragFinished, and survive model deletion/refresh.
    {
        QSignalSpy dragDoneSpy(&bridge, &FilesBridge::externalDragFinished);
        win->setProperty("dndHoverTarget", desktopDir);
        win->setProperty("itemDragging", true);
        win->setProperty("draggingPath", liveFile);
        // Simulate fast click-release (no LeftButton held when timer fires)
        bridge.scheduleExternalDrag({liveFile}, 0, nullptr);
        bridge.scheduleExternalDrag({liveFile}, 0, nullptr); // duplicate suppressed by m_dragPending
        QFile::remove(liveFile);
        bridge.refresh();
        CHECK_TRUE(QTest::qWaitFor([&]() { return dragDoneSpy.count() >= 1; }, 1000));
        QTest::qWait(30);
        CHECK_TRUE(dragDoneSpy.count() == 1);
        CHECK_TRUE(!bridge.isDragging());
        CHECK_TRUE(win->property("dndHoverTarget").toString().isEmpty());
        CHECK_TRUE(!win->property("itemDragging").toBool());
        CHECK_TRUE(win->property("draggingPath").toString().isEmpty());

        // Direct startItemDrag path through real DesktopWindow.qml uses deferred schedule
        const QString dragAgain = desktopDir + QStringLiteral("/drag_again.txt");
        CHECK_TRUE(writeFile(dragAgain, "again"));
        CHECK_TRUE(QTest::qWaitFor([&]() { return bridge.fileModel()->indexOfPath(dragAgain) >= 0; }, 1500));
        QSignalSpy dragDoneSpy2(&bridge, &FilesBridge::externalDragFinished);
        QMetaObject::invokeMethod(win, "startItemDrag",
                                  Q_ARG(QVariant, dragAgain),
                                  Q_ARG(QVariant, 0),
                                  Q_ARG(QVariant, QVariant::fromValue<QObject*>(win)),
                                  Q_ARG(QVariant, 10),
                                  Q_ARG(QVariant, 10));
        // Right after invokeMethod returns, drag must NOT have run synchronously
        CHECK_TRUE(!bridge.isDragging());
        CHECK_TRUE(dragDoneSpy2.count() == 0);
        QFile::remove(dragAgain);
        bridge.refresh();
        CHECK_TRUE(QTest::qWaitFor([&]() { return dragDoneSpy2.count() >= 1; }, 1000));
        CHECK_TRUE(!bridge.isDragging());
    }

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
