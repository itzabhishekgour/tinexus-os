// SPDX-License-Identifier: GPL-2.0-or-later
#include "AsyncThumbnailProvider.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>
#include <QWheelEvent>
#include <QtTest/QtTest>

#include <filesystem>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;
using namespace tinexus::files;

namespace {

void writeTextFile(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

QQuickItem* findByName(QQuickItem* root, const QString& name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    const auto kids = root->childItems();
    for (QQuickItem* kid : kids) {
        if (auto* found = findByName(kid, name)) return found;
    }
    return nullptr;
}

QObject* findObjectByName(QObject* root, const QString& name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* kid : item->childItems()) {
            if (auto* found = findObjectByName(kid, name)) return found;
        }
    }
    for (QObject* ch : root->children()) {
        if (auto* found = findObjectByName(ch, name)) return found;
    }
    return nullptr;
}

bool waitUntil(std::function<bool()> pred, int timeoutMs = 5000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(15);
    }
    return pred();
}

QPoint toWindowPt(QQuickItem* item, qreal lx, qreal ly) {
    const QPointF p = item->mapToScene(QPointF(lx, ly));
    return QPoint(qRound(p.x()), qRound(p.y()));
}

void mouseDrag(QQuickWindow* win, QPoint from, QPoint to, Qt::KeyboardModifiers mods = Qt::NoModifier, int steps = 8) {
    QTest::mousePress(win, Qt::LeftButton, mods, from);
    for (int i = 1; i <= steps; ++i) {
        const qreal t = static_cast<qreal>(i) / static_cast<qreal>(steps);
        const QPoint cur(qRound(from.x() + (to.x() - from.x()) * t),
                         qRound(from.y() + (to.y() - from.y()) * t));
        QTest::mouseMove(win, cur);
        QTest::qWait(10);
    }
    QTest::mouseRelease(win, Qt::LeftButton, mods, to);
    QTest::qWait(30);
}

void touchDrag(QQuickWindow* win, QPointingDevice* device, QPoint from, QPoint to, int steps = 10) {
    QTest::touchEvent(win, device).press(0, from);
    QTest::qWait(16);
    for (int i = 1; i <= steps; ++i) {
        const qreal t = static_cast<qreal>(i) / static_cast<qreal>(steps);
        const QPoint cur(qRound(from.x() + (to.x() - from.x()) * t),
                         qRound(from.y() + (to.y() - from.y()) * t));
        QTest::touchEvent(win, device).move(0, cur);
        QTest::qWait(16);
    }
    QTest::touchEvent(win, device).release(0, to);
    QTest::qWait(60);
}

} // namespace

class FilesMarqueeSidebarTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QVERIFY(m_tmpHome.isValid());
        m_home = m_tmpHome.path();
        qputenv("HOME", m_home.toUtf8());
        qputenv("XDG_CONFIG_HOME", (m_home + QStringLiteral("/.config")).toUtf8());
        qputenv("XDG_DATA_HOME", (m_home + QStringLiteral("/.local/share")).toUtf8());
        qputenv("XDG_CACHE_HOME", (m_home + QStringLiteral("/.cache")).toUtf8());
        const fs::path base = fs::path(m_home.toStdString()) / "Documents";
        fs::create_directories(base / "TargetFolder");
        for (int i = 0; i < 40; ++i) {
            const std::string num = (i < 10 ? "0" : "") + std::to_string(i);
            writeTextFile(base / ("item_" + num + ".txt"), "sample content " + num);
        }
        m_workDir = QString::fromStdString(base.string());
    }

    void testRealMouseMarqueeAllViewsAndClipping() {
        FilesBridge bridge(m_workDir);
        QVERIFY(waitUntil([&]() { return !bridge.isLoadingDirectory() && bridge.itemCount() >= 40; }));

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QString::fromUtf8(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->resize(980, 620);
        win->show();
        QVERIFY(QTest::qWaitForWindowExposed(win));
        QTest::qWait(80);

        QQuickItem* viewport = findByName(win->contentItem(), QStringLiteral("viewportArea"));
        QQuickItem* rb = findByName(win->contentItem(), QStringLiteral("rubberBandRect"));
        QVERIFY(viewport != nullptr && rb != nullptr);
        // Item 2: viewport strictly clips children so rubber band can never draw over the sidebar
        QVERIFY2(viewport->clip(), "viewportArea must have clip: true");

        // ── VIEW 0: Grid view ──
        bridge.setViewMode(0);
        bridge.clearSelection();
        QTest::qWait(80);

        // Down-right from top-left margin (empty spot)
        mouseDrag(win, toWindowPt(viewport, 6, 6), toWindowPt(viewport, 360, 240));
        QVERIFY2(bridge.selectedCount() >= 4, "Grid down-right marquee should select multiple items");

        QQuickItem* grid = nullptr;
        for (QQuickItem* ch : viewport->findChildren<QQuickItem*>()) {
            if (ch->inherits("QQuickGridView")) { grid = ch; break; }
        }
        QVERIFY(grid != nullptr);

        // Up-left from exact grid gutter (cell 112x110, delegate 100x98, ScrollView margin 12 => x=342, y=226)
        bridge.clearSelection();
        mouseDrag(win, toWindowPt(viewport, 342, 226), toWindowPt(viewport, 10, 10));
        QVERIFY2(bridge.selectedCount() >= 4, "Grid up-left marquee should select multiple items");

        // Diagonal up-right after scrolling down (gutter x=342, y=226)
        grid->setProperty("contentY", 120.0);
        QTest::qWait(50);
        bridge.clearSelection();
        mouseDrag(win, toWindowPt(viewport, 6, 226), toWindowPt(viewport, 360, 20));
        QVERIFY2(bridge.selectedCount() >= 2, "Grid scrolled diagonal marquee should select items");
        grid->setProperty("contentY", 0.0);
        QTest::qWait(50);

        // Ctrl toggles (pre-selected item inside band gets toggled OFF; unselected item gets toggled ON)
        const QString firstPath = bridge.entryPathAt(0);
        const QString secondPath = bridge.entryPathAt(1);
        bridge.setSelectedPaths({firstPath});
        mouseDrag(win, toWindowPt(viewport, 6, 6), toWindowPt(viewport, 240, 120), Qt::ControlModifier);
        QVERIFY2(!bridge.isSelected(firstPath), "Ctrl marquee should toggle pre-selected item OFF");
        QVERIFY2(bridge.isSelected(secondPath), "Ctrl marquee should toggle unselected item ON");

        // Shift adds (pre-selected item stays selected and new hits are added)
        bridge.setSelectedPaths({firstPath});
        mouseDrag(win, toWindowPt(viewport, 6, 6), toWindowPt(viewport, 240, 120), Qt::ShiftModifier);
        QVERIFY2(bridge.isSelected(firstPath), "Shift marquee must keep pre-selected item");
        QVERIFY2(bridge.isSelected(secondPath), "Shift marquee must add hit items");

        // Clamping test: start inside grid gutter and drag well LEFT over the sidebar
        bridge.clearSelection();
        const QPoint insideStart = toWindowPt(viewport, 230, 116);
        const QPoint overSidebar = QPoint(10, insideStart.y() - 60);
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, insideStart);
        QTest::mouseMove(win, overSidebar);
        QTest::qWait(30);
        QVERIFY(rb->isVisible());
        QVERIFY2(rb->x() >= -0.5, qPrintable(QStringLiteral("rubberBand.x leaked over sidebar: %1").arg(rb->x())));
        QVERIFY2(rb->y() >= -0.5, qPrintable(QStringLiteral("rubberBand.y leaked above viewport: %1").arg(rb->y())));
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, overSidebar);
        QTest::qWait(30);
        QVERIFY(!rb->isVisible());

        // Wheel while dragging cleans up and keeps marquee consistent
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, toWindowPt(viewport, 8, 8));
        QTest::mouseMove(win, toWindowPt(viewport, 200, 180));
        QWheelEvent we(QPointF(200, 180), QPointF(200, 180), QPoint(0, -120), QPoint(0, -120),
                      Qt::LeftButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(win, &we);
        QTest::qWait(30);
        QVERIFY(rb->isVisible());
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, toWindowPt(viewport, 200, 180));
        QTest::qWait(30);
        QVERIFY(!rb->isVisible());

        // ── VIEW 1: List view (blank part of row starts selection; icon/name does not) ──
        bridge.setViewMode(1);
        bridge.clearSelection();
        QTest::qWait(100);
        const qreal blankX = viewport->width() - 36;
        mouseDrag(win, toWindowPt(viewport, blankX, 50), toWindowPt(viewport, blankX - 80, 210));
        QVERIFY2(bridge.selectedCount() >= 3, "List blank-row down-left marquee must select multiple rows");

        bridge.clearSelection();
        mouseDrag(win, toWindowPt(viewport, blankX, 210), toWindowPt(viewport, blankX - 60, 50));
        QVERIFY2(bridge.selectedCount() >= 3, "List blank-row up-left marquee must select multiple rows");

        // Pressing on icon/name MUST NOT show rubberBand (preserves file drag-and-drop)
        bridge.clearSelection();
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, toWindowPt(viewport, 28, 45));
        QTest::mouseMove(win, toWindowPt(viewport, 60, 90));
        QTest::qWait(25);
        QVERIFY2(!rb->isVisible(), "Dragging list icon/name must not start rubber-band selection");
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, toWindowPt(viewport, 60, 90));
        QTest::qWait(25);

        // Confirm file drag-and-drop move still works into TargetFolder
        const QString movedFile = m_workDir + QStringLiteral("/item_00.txt");
        const QString targetDir = m_workDir + QStringLiteral("/TargetFolder");
        QVERIFY(bridge.canDropPaths({movedFile}, targetDir, Qt::NoModifier));
        QVERIFY(bridge.performDropPaths({movedFile}, targetDir, Qt::NoModifier, 0));
        QVERIFY(waitUntil([&]() { return QFileInfo::exists(targetDir + QStringLiteral("/item_00.txt")); }));

        // ── VIEW 2: Column view (empty area to the right of column 0) ──
        bridge.setViewMode(2);
        bridge.clearSelection();
        QTest::qWait(220);
        mouseDrag(win, toWindowPt(viewport, viewport->width() - 40, 20), toWindowPt(viewport, 60, 220));
        QVERIFY2(bridge.selectedCount() >= 3, "Column empty-right marquee must select multiple items");

        // ── VIEW 3: Gallery view (hero empty space drag) ──
        bridge.setViewMode(3);
        bridge.clearSelection();
        QTest::qWait(120);
        mouseDrag(win, toWindowPt(viewport, 20, 20), toWindowPt(viewport, 320, 560));
        QVERIFY2(bridge.selectedCount() >= 2, "Gallery marquee should select items in filmstrip");

        win->close();
    }

    void testSidebarResizeToggleCollapseAndPersistence() {
        {
            FilesBridge bridge(m_workDir);
            QVERIFY(waitUntil([&]() { return !bridge.isLoadingDirectory(); }));

            QQmlApplicationEngine engine;
            engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
            engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
            engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
            engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
            engine.load(QUrl::fromLocalFile(QString::fromUtf8(TINEXUS_FILES_QML_MAIN)));
            QVERIFY(!engine.rootObjects().isEmpty());

            auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            QVERIFY(win != nullptr);
            win->resize(980, 620);
            win->show();
            QVERIFY(QTest::qWaitForWindowExposed(win));
            QTest::qWait(80);

            QQuickItem* handle = findByName(win->contentItem(), QStringLiteral("sidebarResizeHandle"));
            QVERIFY(handle != nullptr);
            QCOMPARE(bridge.sidebarWidth(), 204);

            // Real mouse drag resize right by +70px
            const QPoint hStart = toWindowPt(handle, handle->width() * 0.5, 120);
            mouseDrag(win, hStart, QPoint(hStart.x() + 70, hStart.y()), Qt::NoModifier, 6);
            QVERIFY2(bridge.sidebarWidth() > 240 && bridge.sidebarWidth() <= 340,
                     qPrintable(QStringLiteral("Unexpected resized width: %1").arg(bridge.sidebarWidth())));

            // Double-click resets to 204
            const QPoint hCur = toWindowPt(handle, handle->width() * 0.5, 120);
            QTest::mouseDClick(win, Qt::LeftButton, Qt::NoModifier, hCur);
            QTest::qWait(40);
            QCOMPARE(bridge.sidebarWidth(), 204);

            // Clamp limits
            bridge.setSidebarWidth(80);
            QCOMPARE(bridge.sidebarWidth(), 160);
            bridge.setSidebarWidth(500);
            QCOMPARE(bridge.sidebarWidth(), 340);
            bridge.setSidebarWidth(260);
            QCOMPARE(bridge.sidebarWidth(), 260);

            // Collapsible section
            QVERIFY(!bridge.isSidebarSectionCollapsed(QStringLiteral("FAVORITES")));
            bridge.toggleSidebarSection(QStringLiteral("FAVORITES"));
            QVERIFY(bridge.isSidebarSectionCollapsed(QStringLiteral("FAVORITES")));

            // Ctrl+B toggles sidebar collapsed state
            QVERIFY(!bridge.sidebarCollapsed());
            QTest::keyClick(win, Qt::Key_B, Qt::ControlModifier);
            QVERIFY(waitUntil([&]() { return bridge.sidebarCollapsed(); }));
            QTest::keyClick(win, Qt::Key_B, Qt::ControlModifier);
            QVERIFY(waitUntil([&]() { return !bridge.sidebarCollapsed(); }));

            // Toggle button click collapses
            QQuickItem* toggleBtn = findByName(win->contentItem(), QStringLiteral("sidebarToggleBtn"));
            QVERIFY(toggleBtn != nullptr);
            QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, toWindowPt(toggleBtn, 14, 14));
            QVERIFY(waitUntil([&]() { return bridge.sidebarCollapsed(); }));

            // Verify themed tooltips exist (TinexusToolTip — not unstyled default ToolTip)
            QObject* sbTip = findObjectByName(win->contentItem(), QStringLiteral("sidebarToggleToolTip"));
            QObject* inspTip = findObjectByName(win->contentItem(), QStringLiteral("inspectorToggleToolTip"));
            QVERIFY(sbTip != nullptr && inspTip != nullptr);
            QCOMPARE(sbTip->property("darkMode").toBool(), bridge.darkMode());
            QCOMPARE(inspTip->property("darkMode").toBool(), bridge.darkMode());

            // Optional screenshots in dark and light mode
            const QByteArray shotDirEnv = qgetenv("TINEXUS_SAVE_SCREENSHOTS_DIR");
            if (!shotDirEnv.isEmpty()) {
                bridge.setSidebarCollapsed(false);
                bridge.toggleSidebarSection(QStringLiteral("FAVORITES")); // expand for screenshot
                bridge.setViewMode(0);
                QTest::qWait(220);
                const QString outDir = QString::fromUtf8(shotDirEnv);
                QDir().mkpath(outDir);
                QVERIFY(win->grabWindow().save(outDir + QStringLiteral("/files_themed_dark.png")));

                writeTextFile(fs::path((m_home + QStringLiteral("/.config/tinexus/settings.toml")).toStdString()),
                              "theme = \"light\"\n");
                bridge.reloadAppearance();
                QTest::qWait(220);
                QVERIFY(win->grabWindow().save(outDir + QStringLiteral("/files_themed_light.png")));
                bridge.toggleSidebarSection(QStringLiteral("FAVORITES"));
                bridge.setSidebarCollapsed(true);
            }

            win->close();
        }

        // Fresh FilesBridge must restore width, collapsed state, and collapsed sections
        FilesBridge restored(m_workDir);
        QCOMPARE(restored.sidebarWidth(), 260);
        QVERIFY(restored.sidebarCollapsed());
        QVERIFY(restored.isSidebarSectionCollapsed(QStringLiteral("FAVORITES")));
    }

    void testTouchDragScrollingAllViews() {
        FilesBridge bridge(m_workDir);
        QVERIFY(waitUntil([&]() { return !bridge.isLoadingDirectory() && bridge.itemCount() >= 40; }));

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QString::fromUtf8(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->resize(980, 620);
        win->show();
        QVERIFY(QTest::qWaitForWindowExposed(win));
        QTest::qWait(80);

        QQuickItem* viewport = findByName(win->contentItem(), QStringLiteral("viewportArea"));
        QQuickItem* rb = findByName(win->contentItem(), QStringLiteral("rubberBandRect"));
        QVERIFY(viewport != nullptr && rb != nullptr);

        QPointingDevice* touch = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
        QVERIFY(touch != nullptr);

        // Ensure plenty of scrollable overflow in every view
        bridge.setSidebarCollapsed(false);

        // 1. Grid View (vertical touch drag)
        bridge.setViewMode(0);
        bridge.clearSelection();
        QTest::qWait(100);
        QQuickItem* grid = nullptr;
        for (QQuickItem* ch : viewport->findChildren<QQuickItem*>()) {
            if (ch->inherits("QQuickGridView")) { grid = ch; break; }
        }
        QVERIFY(grid != nullptr);
        grid->setProperty("contentY", 0.0);
        QVERIFY2(grid->property("contentHeight").toReal() > grid->height(), "Grid must overflow vertically");
        touchDrag(win, touch, toWindowPt(grid, 200, 320), toWindowPt(grid, 200, 80));
        QVERIFY2(!rb->isVisible(), "Touch drag in Grid must not show rubber-band");
        QVERIFY2(bridge.selectedCount() == 0, "Touch drag in Grid must not marquee-select items");
        QVERIFY2(grid->property("contentY").toReal() > 60.0,
                 qPrintable(QStringLiteral("Grid touch drag failed to scroll (contentY=%1)")
                                .arg(grid->property("contentY").toReal())));

        // 2. List View (vertical touch drag on blank row area)
        bridge.setViewMode(1);
        bridge.clearSelection();
        QQuickItem* listView = findByName(viewport, QStringLiteral("filesListView"));
        QVERIFY(listView != nullptr);
        QVERIFY(waitUntil([&]() { return listView->property("contentHeight").toReal() > listView->height(); }, 3000));
        listView->setProperty("contentY", 0.0);
        QTest::qWait(80);
        const qreal listBlankX = std::max<qreal>(120.0, listView->width() - 48.0);
        touchDrag(win, touch, toWindowPt(listView, listBlankX, 300), toWindowPt(listView, listBlankX, 80));
        QVERIFY2(!rb->isVisible(), "Touch drag in List must not show rubber-band");
        QVERIFY2(bridge.selectedCount() == 0, "Touch drag in List must not marquee-select items");
        QVERIFY2(listView->property("contentY").toReal() > 60.0,
                 qPrintable(QStringLiteral("List touch drag failed to scroll (contentY=%1)")
                                .arg(listView->property("contentY").toReal())));

        // 3. Column View (vertical touch drag inside column 0 + horizontal touch drag across columns)
        bridge.setViewMode(2);
        bridge.clearSelection();
        QTest::qWait(150);
        QQuickItem* colList0 = findByName(viewport, QStringLiteral("columnListView_0"));
        QVERIFY(colList0 != nullptr);
        colList0->setProperty("contentY", 0.0);
        QVERIFY2(colList0->property("contentHeight").toReal() > colList0->height(), "Column 0 must overflow vertically");
        touchDrag(win, touch, toWindowPt(colList0, 140, 300), toWindowPt(colList0, 140, 80));
        QVERIFY2(!rb->isVisible(), "Touch drag in Column list must not show rubber-band");
        QVERIFY2(bridge.selectedCount() == 0, "Touch drag in Column list must not marquee-select items");
        QVERIFY2(colList0->property("contentY").toReal() > 60.0,
                 qPrintable(QStringLiteral("Column 0 touch drag failed to scroll vertically (contentY=%1)")
                                .arg(colList0->property("contentY").toReal())));

        // Horizontal overflow check in Column ScrollView (select TargetFolder so 2+ columns exist and narrow window)
        bridge.selectColumnItem(0, 0);
        bridge.setSidebarCollapsed(true);
        win->resize(360, 520);
        QTest::qWait(220);
        QQuickItem* colFlick = nullptr;
        for (QQuickItem* ch : viewport->findChildren<QQuickItem*>()) {
            if (ch->inherits("QQuickFlickable") && !ch->inherits("QQuickListView") && !ch->inherits("QQuickGridView")
                && ch->property("contentWidth").toReal() > ch->width() + 20.0) {
                colFlick = ch;
                break;
            }
        }
        if (colFlick) {
            colFlick->setProperty("contentX", 0.0);
            touchDrag(win, touch, toWindowPt(colFlick, 240, 300), toWindowPt(colFlick, 40, 300));
            QVERIFY2(colFlick->property("contentX").toReal() > 40.0,
                     qPrintable(QStringLiteral("Column outer touch drag failed to scroll horizontally (contentX=%1)")
                                    .arg(colFlick->property("contentX").toReal())));
        }
        win->resize(980, 620);
        QTest::qWait(100);

        // 4. Gallery View (horizontal touch drag in bottom filmstrip)
        bridge.setViewMode(3);
        bridge.clearSelection();
        QQuickItem* strip = findByName(viewport, QStringLiteral("galleryStripList"));
        QVERIFY(strip != nullptr);
        QVERIFY(waitUntil([&]() { return strip->property("contentWidth").toReal() > strip->width(); }, 3000));
        strip->setProperty("contentX", 0.0);
        QTest::qWait(80);
        touchDrag(win, touch, toWindowPt(strip, 360, 36), toWindowPt(strip, 80, 36));
        QVERIFY2(!rb->isVisible(), "Touch drag in Gallery strip must not show rubber-band");
        QVERIFY2(bridge.selectedCount() == 0, "Touch drag in Gallery strip must not marquee-select items");
        QVERIFY2(strip->property("contentX").toReal() > 60.0,
                 qPrintable(QStringLiteral("Gallery strip touch drag failed to scroll horizontally (contentX=%1)")
                                .arg(strip->property("contentX").toReal())));

        // 5. Touch tap (< dragThreshold) still selects an item cleanly
        bridge.setViewMode(0);
        bridge.clearSelection();
        QTest::qWait(100);
        grid->setProperty("contentY", 0.0);
        QTest::qWait(50);
        const QPoint itemCenter = toWindowPt(grid, 50, 48);
        QTest::touchEvent(win, touch).press(0, itemCenter);
        QTest::qWait(30);
        QTest::touchEvent(win, touch).release(0, itemCenter);
        QTest::qWait(60);
        QVERIFY2(bridge.selectedCount() == 1,
                 qPrintable(QStringLiteral("Touch tap on Grid item must select 1 item (got %1)")
                                .arg(bridge.selectedCount())));

        win->close();
    }

private:
    QTemporaryDir m_tmpHome;
    QString m_home;
    QString m_workDir;
};

QTEST_MAIN(FilesMarqueeSidebarTest)
#include "test_files_marquee_sidebar.moc"
