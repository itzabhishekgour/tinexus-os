// SPDX-License-Identifier: GPL-2.0-or-later
#include "AsyncThumbnailProvider.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QtTest/QtTest>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace tinexus::files;

namespace {

void writeFileText(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

QQuickItem* findItemByObjectName(QQuickItem* root, const QString& name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    const auto kids = root->childItems();
    for (QQuickItem* kid : kids) {
        if (auto* found = findItemByObjectName(kid, name)) return found;
    }
    return nullptr;
}

bool waitForCondition(std::function<bool()> pred, int timeoutMs = 5000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        QTest::qWait(15);
    }
    return pred();
}

} // namespace

class FilesPolishAuditTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QVERIFY(m_tmpHome.isValid());
        m_homePath = m_tmpHome.path();
        qputenv("HOME", m_homePath.toUtf8());
        qputenv("XDG_CONFIG_HOME", (m_homePath + QStringLiteral("/.config")).toUtf8());
        qputenv("XDG_DATA_HOME", (m_homePath + QStringLiteral("/.local/share")).toUtf8());
        qputenv("XDG_CACHE_HOME", (m_homePath + QStringLiteral("/.cache")).toUtf8());
        fs::create_directories(fs::path(m_homePath.toStdString()) / "Documents");
        fs::create_directories(fs::path(m_homePath.toStdString()) / "Downloads");
        fs::create_directories(fs::path(m_homePath.toStdString()) / ".local/share");
        fs::create_directories(fs::path(m_homePath.toStdString()) / ".config");
    }

    void testMultiSelectHelpers() {
        const fs::path base = fs::path(m_homePath.toStdString()) / "multi_test";
        const fs::path dirA = base / "FolderA";
        const fs::path dirB = base / "FolderB";
        fs::create_directories(dirA);
        fs::create_directories(dirB);
        const fs::path archA = base / "a.zip";
        const fs::path archB = base / "b.tar.gz";
        writeFileText(archA, "PK");
        writeFileText(archB, "gz");
        const fs::path note = base / "note.txt";
        writeFileText(note, "hello");

        FilesBridge bridge;
        bridge.cd(QString::fromStdString(base.string()));
        waitForCondition([&]() { return !bridge.isLoadingDirectory(); });

        bridge.setSelectedPaths({QString::fromStdString(dirA.string()), QString::fromStdString(dirB.string())});
        QVERIFY(bridge.areAllSelectedDirs());
        QVERIFY(!bridge.areAllSelectedArchives());
        QVERIFY(!bridge.areAllSelectedFavorites());

        QVERIFY(bridge.addSelectedToFavorites());
        QVERIFY(bridge.areAllSelectedFavorites());
        QVERIFY(bridge.removeSelectedFromFavorites());
        QVERIFY(!bridge.areAllSelectedFavorites());

        QVERIFY(bridge.openSelectedInNewTabs());
        QVERIFY(bridge.tabCount() >= 3);

        const QVariantMap summary = bridge.getMultiFileSummary(
            {QString::fromStdString(dirA.string()), QString::fromStdString(note.string())});
        QCOMPARE(summary.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(summary.value(QStringLiteral("names")).toStringList().size(), 2);

        bridge.setSelectedPaths({QString::fromStdString(archA.string()), QString::fromStdString(archB.string())});
        QVERIFY(!bridge.areAllSelectedDirs());
        QVERIFY(bridge.areAllSelectedArchives());

        bridge.setSelectedPaths({QString::fromStdString(archA.string()), QString::fromStdString(note.string())});
        QVERIFY(!bridge.areAllSelectedArchives());
    }

    void testAsyncThisComputerData() {
        const fs::path existing = fs::path(m_homePath.toStdString()) / "Documents" / "report.txt";
        const fs::path missing = fs::path(m_homePath.toStdString()) / "Documents" / "deleted.txt";
        writeFileText(existing, "quarterly numbers");
        const QString existingUrl = QUrl::fromLocalFile(QString::fromStdString(existing.string())).toString();
        const QString missingUrl = QUrl::fromLocalFile(QString::fromStdString(missing.string())).toString();

        const fs::path xbel = fs::path(m_homePath.toStdString()) / ".local/share/recently-used.xbel";
        writeFileText(xbel,
            std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n") +
            "<xbel version=\"1.0\">\n" +
            "  <bookmark href=\"" + existingUrl.toStdString() + "\" modified=\"2026-12-30T10:00:00Z\"/>\n" +
            "  <bookmark href=\"" + missingUrl.toStdString() + "\" modified=\"2026-12-30T11:00:00Z\"/>\n" +
            "  <bookmark href=\"https://example.invalid/remote.pdf\" modified=\"2026-12-30T12:00:00Z\"/>\n" +
            "</xbel>\n");

        FilesBridge bridge;
        QSignalSpy spy(&bridge, &FilesBridge::thisComputerDataChanged);
        bridge.refreshThisComputerAsync();
        QVERIFY(waitForCondition([&]() { return !bridge.isLoadingThisComputer() && spy.count() >= 1; }));

        const QVariantMap info = bridge.systemInfo();
        QVERIFY(!info.value(QStringLiteral("osName")).toString().isEmpty());
        QVERIFY(!info.value(QStringLiteral("hostname")).toString().isEmpty());
        QVERIFY(!info.value(QStringLiteral("memoryTotalStr")).toString().isEmpty());

        const QVariantList recent = bridge.recentFiles();
        QCOMPARE(recent.size(), 1);
        QCOMPARE(recent.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("report.txt"));
    }

    void testPathBarOutsideClickTagClearDialogsAndThisComputer() {
        const fs::path work = fs::path(m_homePath.toStdString()) / "Documents";
        const fs::path f1 = work / "alpha.txt";
        const fs::path f2 = work / "beta.txt";
        writeFileText(f1, "alpha");
        writeFileText(f2, "beta");

        FilesBridge bridge;
        bridge.cd(QString::fromStdString(work.string()));
        waitForCondition([&]() { return !bridge.isLoadingDirectory(); });

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QString::fromUtf8(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->resize(980, 680);
        win->show();
        QVERIFY(QTest::qWaitForWindowExposed(win));
        QTest::qWait(80);

        // 1. Path field closes on outside click AND target still receives the click
        win->setProperty("addressBarEditMode", true);
        QTest::qWait(40);
        QCOMPARE(win->property("addressBarEditMode").toBool(), true);
        const QPoint outsidePt(480, 320);
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, outsidePt);
        QVERIFY(waitForCondition([&]() { return !win->property("addressBarEditMode").toBool(); }));

        // 2. Visible Clear tag button for single and multi-selection
        const QString p1 = QString::fromStdString(f1.string());
        const QString p2 = QString::fromStdString(f2.string());
        bridge.setSelectedPaths({p1});
        bridge.setTagOnItem(p1, QStringLiteral("Red"));
        win->setProperty("contextMenuTarget", p1);
        win->setProperty("contextMenuIsDir", false);
        win->setProperty("contextMenuIsBg", false);
        win->setProperty("contextMenuVisible", true);
        QTest::qWait(50);

        QQuickItem* clearBtn = findItemByObjectName(win->contentItem(), QStringLiteral("contextMenuClearTagBtn"));
        QVERIFY(clearBtn != nullptr);
        QVERIFY(clearBtn->isVisible());

        bridge.setTagOnItem(p1, QString());
        QTest::qWait(30);
        QVERIFY(!clearBtn->isVisible());

        // Multi-select with one tagged item
        bridge.setSelectedPaths({p1, p2});
        bridge.setTagOnItem(p2, QStringLiteral("Blue"));
        QTest::qWait(30);
        QVERIFY(clearBtn->isVisible());
        bridge.setTagOnSelected(QString());
        QTest::qWait(30);
        QVERIFY(!clearBtn->isVisible());
        win->setProperty("contextMenuVisible", false);

        // 3. Destructive confirm dialog starts focused on Cancel, arrows/Tab toggle, Escape cancels
        QMetaObject::invokeMethod(win, "requestPermanentDeleteSelected");
        QVERIFY(waitForCondition([&]() { return win->property("confirmDestroyVisible").toBool(); }));
        QQuickItem* cancelBtn = findItemByObjectName(win->contentItem(), QStringLiteral("confirmDestroyCancelBtn"));
        QQuickItem* confirmBtn = findItemByObjectName(win->contentItem(), QStringLiteral("confirmDestroyConfirmBtn"));
        QVERIFY(cancelBtn != nullptr && confirmBtn != nullptr);
        QVERIFY(waitForCondition([&]() { return win->activeFocusItem() == cancelBtn; }));

        QTest::keyClick(win, Qt::Key_Right);
        QVERIFY(waitForCondition([&]() { return win->activeFocusItem() == confirmBtn; }));
        QTest::keyClick(win, Qt::Key_Left);
        QVERIFY(waitForCondition([&]() { return win->activeFocusItem() == cancelBtn; }));
        QTest::keyClick(win, Qt::Key_Tab);
        QVERIFY(waitForCondition([&]() { return win->activeFocusItem() == confirmBtn; }));
        QTest::keyClick(win, Qt::Key_Backtab);
        QVERIFY(waitForCondition([&]() { return win->activeFocusItem() == cancelBtn; }));
        QTest::keyClick(win, Qt::Key_Escape);
        QVERIFY(waitForCondition([&]() { return !win->property("confirmDestroyVisible").toBool(); }));
        QVERIFY(fs::exists(f1) && fs::exists(f2));

        // 4. Text field modal keeps normal Left/Right cursor behavior
        win->setProperty("newFolderDialogVisible", true);
        QVERIFY(waitForCondition([&]() { return win->property("newFolderDialogVisible").toBool(); }));
        QTest::qWait(80);
        QQuickItem* inputBefore = win->activeFocusItem();
        QVERIFY(inputBefore != nullptr);
        QTest::keyClick(win, Qt::Key_Left);
        QTest::qWait(25);
        QCOMPARE(win->activeFocusItem(), inputBefore);
        QTest::keyClick(win, Qt::Key_Right);
        QTest::qWait(25);
        QCOMPARE(win->activeFocusItem(), inputBefore);
        QTest::keyClick(win, Qt::Key_Escape);
        QVERIFY(waitForCondition([&]() { return !win->property("newFolderDialogVisible").toBool(); }));

        // 5. This Computer view: async data loaded, empty network section hidden, screenshots
        bridge.cd(QStringLiteral("tinexus://computer"));
        QVERIFY(waitForCondition([&]() {
            return bridge.isThisComputer() && !bridge.isLoadingThisComputer() && !bridge.systemInfo().isEmpty();
        }));
        QTest::qWait(150);

        QQuickItem* netSection = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerNetworkSection"));
        QQuickItem* sysSection = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerSystemInfoSection"));
        QQuickItem* recentSection = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerRecentSection"));
        QVERIFY(sysSection != nullptr && sysSection->isVisible());
        QVERIFY(recentSection != nullptr && recentSection->isVisible());

        // Verify Tinexus logo is shown only on the system drive mounted at "/"
        QVERIFY(!bridge.logoUrl().isEmpty());
        QQuickItem* sysLogo = findItemByObjectName(win->contentItem(), QStringLiteral("systemDriveLogo"));
        QVERIFY(sysLogo != nullptr);
        QVERIFY(sysLogo->isVisible());
        QCOMPARE(sysLogo->property("source").toUrl().toString(), bridge.logoUrl());

        if (netSection) {
            bool hasNet = false;
            const auto drives = bridge.systemDrives();
            for (const auto& v : drives) {
                const auto m = v.toMap();
                const QString fsType = m.value(QStringLiteral("fsType")).toString().toUpper();
                if (fsType == QLatin1String("GVFS") || fsType == QLatin1String("MTP")) hasNet = true;
            }
            if (!hasNet) QVERIFY(!netSection->isVisible());
        }

        const QByteArray shotDirEnv = qgetenv("TINEXUS_SAVE_SCREENSHOTS_DIR");
        if (!shotDirEnv.isEmpty()) {
            const QString outDir = QString::fromUtf8(shotDirEnv);
            QDir().mkpath(outDir);
            QTest::qWait(160);
            const QImage img = win->grabWindow();
            QVERIFY(!img.isNull());
            const QString modeName = bridge.darkMode() ? QStringLiteral("dark") : QStringLiteral("light");
            QVERIFY(img.save(outDir + QStringLiteral("/this_computer_logo_") + modeName + QStringLiteral(".png")));

            const QString cfgPath = m_homePath + QStringLiteral("/.config/tinexus/settings.toml");
            const bool nextDark = !bridge.darkMode();
            writeFileText(fs::path(cfgPath.toStdString()),
                          nextDark ? "theme = \"dark\"\n" : "theme = \"light\"\n");
            bridge.reloadAppearance();
            QTest::qWait(220);
            const QImage img2 = win->grabWindow();
            QVERIFY(!img2.isNull());
            const QString modeName2 = bridge.darkMode() ? QStringLiteral("dark") : QStringLiteral("light");
            QVERIFY(img2.save(outDir + QStringLiteral("/this_computer_logo_") + modeName2 + QStringLiteral(".png")));

            // Open drive info modal for "/" and capture screenshot
            const auto drives = bridge.systemDrives();
            for (const auto& v : drives) {
                const auto m = v.toMap();
                if (m.value(QStringLiteral("mountPath")).toString() == QLatin1String("/")) {
                    QQuickItem* compView = sysSection;
                    while (compView && !compView->property("driveInfoVisible").isValid()) {
                        compView = compView->parentItem();
                    }
                    QVERIFY(compView != nullptr);
                    QMetaObject::invokeMethod(compView, "openDriveInfo", Q_ARG(QVariant, QVariant(m)));
                    QVERIFY(waitForCondition([&]() { return compView->property("driveInfoVisible").toBool(); }));
                    QTest::qWait(200);
                    QQuickItem* modalLogo = findItemByObjectName(win->contentItem(), QStringLiteral("driveInfoSystemLogo"));
                    QVERIFY(modalLogo != nullptr && modalLogo->isVisible());
                    const QImage infoImg = win->grabWindow();
                    QVERIFY(!infoImg.isNull());
                    QVERIFY(infoImg.save(outDir + QStringLiteral("/drive_info_logo_") + modeName2 + QStringLiteral(".png")));
                    compView->setProperty("driveInfoVisible", false);
                    QTest::qWait(60);
                    break;
                }
            }
        }

        // 6. This Computer Sort By dropdown stays above Quick Access and accepts real mouse clicks
        QQuickItem* compView = sysSection;
        while (compView && !compView->property("sortMenuOpen").isValid()) {
            compView = compView->parentItem();
        }
        QVERIFY(compView != nullptr);
        QQuickItem* sortBtn = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerSortBtn"));
        QVERIFY(sortBtn != nullptr);
        const QPointF sortPt = sortBtn->mapToScene(QPointF(sortBtn->width() * 0.5, sortBtn->height() * 0.5));
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(qRound(sortPt.x()), qRound(sortPt.y())));
        QVERIFY(waitForCondition([&]() { return compView->property("sortMenuOpen").toBool(); }));
        QQuickItem* sortMenu = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerSortMenu"));
        QQuickItem* sortBackdrop = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerSortBackdrop"));
        QQuickItem* freeOpt = findItemByObjectName(win->contentItem(), QStringLiteral("thisComputerSortOpt_free"));
        QVERIFY(sortMenu != nullptr && sortBackdrop != nullptr && freeOpt != nullptr);
        QVERIFY(sortMenu->z() > sortBackdrop->z());
        QVERIFY(sortMenu->isVisible());
        const QPointF optPt = freeOpt->mapToScene(QPointF(freeOpt->width() * 0.5, freeOpt->height() * 0.5));
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(qRound(optPt.x()), qRound(optPt.y())));
        QVERIFY(waitForCondition([&]() { return !compView->property("sortMenuOpen").toBool(); }));
        QCOMPARE(compView->property("sortMode").toString(), QStringLiteral("free"));
        QVERIFY2(bridge.isThisComputer(), "Clicking Sort dropdown option must not click through to Quick Access behind it");

        // 7. Search bar: click -> click outside clears focus -> click again & search on This Computer works immediately
        QQuickItem* searchInput = findItemByObjectName(win->contentItem(), QStringLiteral("toolbarSearchInput"));
        QVERIFY(searchInput != nullptr);
        const QPointF sPt = searchInput->mapToScene(QPointF(searchInput->width() * 0.5, searchInput->height() * 0.5));
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(qRound(sPt.x()), qRound(sPt.y())));
        QVERIFY(waitForCondition([&]() { return searchInput->hasActiveFocus(); }));

        // Click outside on empty area -> search focus clears cleanly
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(100, 420));
        QVERIFY(waitForCondition([&]() { return !searchInput->hasActiveFocus(); }));

        // Click search again, type "report", press Enter -> searches Home from This Computer
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, QPoint(qRound(sPt.x()), qRound(sPt.y())));
        QVERIFY(waitForCondition([&]() { return searchInput->hasActiveFocus(); }));
        for (const char ch : {'r', 'e', 'p', 'o', 'r', 't'}) {
            QTest::keyClick(win, Qt::Key(ch - 'a' + Qt::Key_A));
        }
        QTest::keyClick(win, Qt::Key_Return);
        QVERIFY(waitForCondition([&]() { return bridge.isSearching() && bridge.isSearchFinished(); }));
        QVERIFY2(bridge.searchResultCount() >= 1, "Searching 'report' from This Computer should search Home and find report.txt");
        QVERIFY2(!compView->isVisible(), "This Computer view should hide while showing search results");

        // Escape clears search and restores This Computer
        QTest::keyClick(win, Qt::Key_Escape);
        QVERIFY(waitForCondition([&]() { return !bridge.isSearching() && bridge.isThisComputer(); }));
        QVERIFY(compView->isVisible());

        win->close();
    }

private:
    QTemporaryDir m_tmpHome;
    QString m_homePath;
};

QTEST_MAIN(FilesPolishAuditTest)
#include "test_files_polish_audit.moc"
