// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_features.cpp — Search Filters & Batch Ops Suite: Search Filters, Permissions,
// Symlinks, Async Thumbnails, Favorites, Open With Default, Hindi/Long Names,
// 10,500+ Item Scale, Copy Path, Compress/Extract & Zero-Warning QML
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <fcntl.h>
#include <unistd.h>
#include <utime.h>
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
    QTemporaryDir sandbox;
    CHECK_TRUE(sandbox.isValid());
    const QString root = sandbox.path();
    const QString homeDir = root + QStringLiteral("/home");
    const QString xdgData = root + QStringLiteral("/xdg_data");
    const QString xdgConfig = root + QStringLiteral("/xdg_config");
    const QString xdgCache = root + QStringLiteral("/xdg_cache");
    QDir().mkpath(homeDir + QStringLiteral("/Documents"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/files"));
    QDir().mkpath(xdgData + QStringLiteral("/Trash/info"));
    QDir().mkpath(xdgConfig + QStringLiteral("/tinexus"));
    QDir().mkpath(xdgCache);

    qputenv("HOME", homeDir.toUtf8());
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgConfig.toUtf8());
    qputenv("XDG_CACHE_HOME", xdgCache.toUtf8());
    qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
    qputenv("TINEXUS_NO_DETACHED_LAUNCH", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);

    const QString ws = root + QStringLiteral("/work");
    const QString subFolder = ws + QStringLiteral("/SubDir");
    QDir().mkpath(subFolder);

    const QString txtPath = ws + QStringLiteral("/notes.txt");
    const QString oldDocPath = ws + QStringLiteral("/old_notes.txt");
    const QString pngPath = ws + QStringLiteral("/sample_pic.png");
    const QString hindiPath = ws + QStringLiteral("/दस्तावेज़_फ़ाइल_परीक्षण.txt");
    const QString longNamePath = ws + QLatin1Char('/') + QString(200, QLatin1Char('x')) + QStringLiteral(".txt");
    const QString hiddenPath = ws + QStringLiteral("/.hidden_cfg");
    const QString linkPath = ws + QStringLiteral("/notes_link.txt");
    const QString brokenLinkPath = ws + QStringLiteral("/broken_link.txt");

    CHECK_TRUE(writeFile(txtPath, "hello tinexus phase 5 notes\nline 2"));
    CHECK_TRUE(writeFile(oldDocPath, "old notes"));
    CHECK_TRUE(writeFile(hindiPath, "hindi utf8 test"));
    CHECK_TRUE(writeFile(longNamePath, "long filename test"));
    CHECK_TRUE(writeFile(hiddenPath, "secret=1"));

    // Make oldDocPath older by 45 days for Date Filter check
    struct utimbuf ut {};
    ut.actime = std::time(nullptr) - (45 * 86400);
    ut.modtime = std::time(nullptr) - (45 * 86400);
    ::utime(QFile::encodeName(oldDocPath).constData(), &ut);

    QImage genImg(96, 96, QImage::Format_RGBA8888);
    genImg.fill(QColor(46, 136, 235));
    CHECK_TRUE(genImg.save(pngPath, "PNG"));

    CHECK_TRUE(::symlink(QFile::encodeName(txtPath).constData(), QFile::encodeName(linkPath).constData()) == 0);
    CHECK_TRUE(::symlink("/nonexistent/target_12345", QFile::encodeName(brokenLinkPath).constData()) == 0);

    FilesBridge bridge(ws);

    // 1. Symlinks (valid & broken), Hidden toggle, Hindi & Very Long names
    CHECK_TRUE(bridge.fileModel()->indexOfPath(hindiPath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(longNamePath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(linkPath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(brokenLinkPath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(hiddenPath) < 0);
    bridge.toggleHiddenFiles();
    CHECK_TRUE(bridge.fileModel()->indexOfPath(hiddenPath) >= 0);
    bridge.toggleHiddenFiles();

    // 2. Properties, symlinkTarget, Permissions (chmod), Recursive Folder Size
    const QVariantMap linkDet = bridge.getFileDetails(linkPath);
    CHECK_TRUE(linkDet.value(QStringLiteral("isSymLink")).toBool() == true);
    CHECK_TRUE(!linkDet.value(QStringLiteral("symLinkTarget")).toString().isEmpty());

    CHECK_TRUE(bridge.setPermissions(txtPath, true, true, true, true, false, true, false, false, false));
    const QVariantMap permDet = bridge.getFileDetails(txtPath);
    CHECK_TRUE(permDet.value(QStringLiteral("modeOctal")).toString() == QStringLiteral("750"));
    CHECK_TRUE(bridge.setPermissions(txtPath, true, true, false, true, false, false, true, false, false));
    CHECK_TRUE(bridge.getFileDetails(txtPath).value(QStringLiteral("modeOctal")).toString() == QStringLiteral("644"));

    QSignalSpy sizeSpy(&bridge, &FilesBridge::folderSizeComputed);
    bridge.computeFolderSizeAsync(ws);
    CHECK_TRUE(QTest::qWaitFor([&]() {
        return bridge.computedFolderSizePath() == ws &&
               bridge.computedFolderSizeStr() != QStringLiteral("Calculating...") &&
               !bridge.computedFolderSizeStr().isEmpty();
    }, 3000));

    // 3. Search with Type / Size / Date filters
    bridge.startSearch(QStringLiteral(""), true);
    CHECK_TRUE(!bridge.isSearching()); // empty query + default filters does not search

    bridge.setSearchFilters(QStringLiteral("images"), QStringLiteral("any"), QStringLiteral("any"));
    CHECK_TRUE(bridge.isSearching());
    CHECK_TRUE(QTest::qWaitFor([&]() { return bridge.isSearchFinished(); }, 3000));
    CHECK_TRUE(bridge.fileModel()->indexOfPath(pngPath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(txtPath) < 0);

    bridge.setSearchFilters(QStringLiteral("documents"), QStringLiteral("small"), QStringLiteral("today"));
    bridge.setSearchQuery(QStringLiteral("notes"));
    CHECK_TRUE(QTest::qWaitFor([&]() { return bridge.isSearchFinished(); }, 3000));
    CHECK_TRUE(bridge.fileModel()->indexOfPath(txtPath) >= 0);
    CHECK_TRUE(bridge.fileModel()->indexOfPath(oldDocPath) < 0);
    bridge.resetSearchFilters();
    bridge.clearSearch();
    CHECK_TRUE(!bridge.isSearching());

    // 4. Async Cached Thumbnail Provider (Memory + Disk Cache)
    FileThumbnailProvider thumbProv;
    std::unique_ptr<QQuickImageResponse> r1(
        thumbProv.requestImageResponse(QString::fromUtf8(QUrl::toPercentEncoding(pngPath)), QSize(64, 64)));
    QSignalSpy thumbSpy1(r1.get(), &QQuickImageResponse::finished);
    CHECK_TRUE(thumbSpy1.wait(3000));
    std::unique_ptr<QQuickTextureFactory> tex1(r1->textureFactory());
    CHECK_TRUE(tex1 != nullptr);
    QDir thumbCacheDir(AsyncThumbnailCache::instance().cacheDir());
    CHECK_TRUE(!thumbCacheDir.entryList({QStringLiteral("*.png")}, QDir::Files).isEmpty());

    std::unique_ptr<QQuickImageResponse> r2(
        thumbProv.requestImageResponse(QString::fromUtf8(QUrl::toPercentEncoding(pngPath)), QSize(64, 64)));
    QSignalSpy thumbSpy2(r2.get(), &QQuickImageResponse::finished);
    CHECK_TRUE(thumbSpy2.wait(1000));
    std::unique_ptr<QQuickTextureFactory> tex2(r2->textureFactory());
    CHECK_TRUE(tex2 != nullptr);

    // 5. Favorites Add / Reorder / Persistence / Remove
    CHECK_TRUE(!bridge.isFavorite(subFolder));
    CHECK_TRUE(bridge.addFavorite(subFolder, QStringLiteral("CustomSub")));
    CHECK_TRUE(bridge.isFavorite(subFolder));
    CHECK_TRUE(bridge.moveFavoritePath(subFolder, -1));
    {
        FilesBridge bridgeReloaded(ws);
        CHECK_TRUE(bridgeReloaded.isFavorite(subFolder));
    }
    CHECK_TRUE(bridge.removeFavorite(subFolder));
    CHECK_TRUE(!bridge.isFavorite(subFolder));

    // 6. Open With & Default App persistence in mimeapps.list
    CHECK_TRUE(bridge.openWithApp(txtPath, QStringLiteral("/usr/bin/tinexus-edit"), QStringLiteral("tinexus-edit.desktop"), true));
    const QVariantMap owMap = bridge.getOpenWithApps(txtPath);
    CHECK_TRUE(owMap.value(QStringLiteral("defaultDesktopFile")).toString() == QStringLiteral("tinexus-edit.desktop"));

    // 7. Copy Path (Single & Multi-select) + Open New Window
    bridge.selectItem(txtPath);
    bridge.copyPath();
    CHECK_TRUE(QGuiApplication::clipboard()->text() == txtPath);
    bridge.setSelectedPaths({txtPath, pngPath});
    bridge.copyPath();
    CHECK_TRUE(QGuiApplication::clipboard()->text() == (txtPath + QLatin1Char('\n') + pngPath));
    CHECK_TRUE(bridge.openNewWindow(ws));

    // 8. Compress & Extract round-trip (if zip/unzip present)
    if (QFileInfo::exists(QStringLiteral("/usr/bin/zip")) && QFileInfo::exists(QStringLiteral("/usr/bin/unzip"))) {
        QSignalSpy opSpy(&bridge, &FilesBridge::operationCompleted);
        CHECK_TRUE(bridge.compressItem(txtPath));
        CHECK_TRUE(opSpy.wait(5000));
        CHECK_TRUE(opSpy.takeFirst().at(0).toBool());
        const QString zipPath = ws + QStringLiteral("/notes.zip");
        CHECK_TRUE(QFileInfo::exists(zipPath));
        CHECK_TRUE(bridge.extractArchive(zipPath));
        CHECK_TRUE(opSpy.wait(5000));
        CHECK_TRUE(opSpy.takeFirst().at(0).toBool());
        CHECK_TRUE(QFileInfo::exists(ws + QStringLiteral("/notes/notes.txt")));
    }

    // 9. 10,500+ Item Folder Scale Benchmark (non-blocking first batch + async full load)
    const QString hugeDir = root + QStringLiteral("/huge_10k");
    QDir().mkpath(hugeDir);
    for (int i = 0; i < 10500; ++i) {
        const QString p = hugeDir + QStringLiteral("/f_%1.dat").arg(i, 5, 10, QLatin1Char('0'));
        const int fd = ::open(QFile::encodeName(p).constData(), O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0) ::close(fd);
    }
    QElapsedTimer timer;
    timer.start();
    bridge.cd(hugeDir);
    const qint64 firstBatchMs = timer.elapsed();
    std::cout << "10500_ITEMS_FIRST_BATCH_MS=" << firstBatchMs << " COUNT=" << bridge.fileModel()->count() << "\n";
    CHECK_TRUE(firstBatchMs < 500);
    while (bridge.isLoadingDirectory() && timer.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    const qint64 loadMs = timer.elapsed();
    std::cout << "10500_ITEMS_FULL_LOAD_MS=" << loadMs << " COUNT=" << bridge.fileModel()->count() << "\n";
    CHECK_TRUE(!bridge.isLoadingDirectory());
    CHECK_TRUE(bridge.fileModel()->count() == 10500);
    CHECK_TRUE(loadMs < 5000);

    // 9b. Natural filename sorting (file2.txt < file10.txt) + debounced .tmp detection
    const QString natDir = root + QStringLiteral("/nat_sort");
    QDir().mkpath(natDir);
    for (const char* n : {"file10.txt", "file2.txt", "file1.txt", "file20.txt"}) {
        QFile f(natDir + QLatin1Char('/') + QString::fromLatin1(n));
        CHECK_TRUE(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    bridge.cd(natDir);
    CHECK_TRUE(bridge.fileModel()->count() == 4);
    CHECK_TRUE(bridge.fileModel()->get(0).value(QStringLiteral("name")).toString() == QStringLiteral("file1.txt"));
    CHECK_TRUE(bridge.fileModel()->get(1).value(QStringLiteral("name")).toString() == QStringLiteral("file2.txt"));
    CHECK_TRUE(bridge.fileModel()->get(2).value(QStringLiteral("name")).toString() == QStringLiteral("file10.txt"));
    CHECK_TRUE(bridge.fileModel()->get(3).value(QStringLiteral("name")).toString() == QStringLiteral("file20.txt"));
    {
        QFile tmpF(natDir + QStringLiteral("/user_notes.tmp"));
        CHECK_TRUE(tmpF.open(QIODevice::WriteOnly));
        tmpF.write("keep");
    }
    QElapsedTimer wTimer;
    wTimer.start();
    while (bridge.fileModel()->count() < 5 && wTimer.elapsed() < 1500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    CHECK_TRUE(bridge.fileModel()->count() == 5);

    // 10. Full QML smoke with Properties + QuickLook + Zero QML warnings
    static std::vector<QString> qmlWarnings;
    qmlWarnings.clear();
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        if (type >= QtWarningMsg && containsWarningMsg(msg)) {
            qmlWarnings.push_back(msg);
        }
    });

    bridge.cd(ws);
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
    QTest::qWait(100);

    CHECK_TRUE(QMetaObject::invokeMethod(win, "openGetInfo", Q_ARG(QVariant, QVariant(txtPath))));
    QTest::qWait(80);
    win->setProperty("getInfoVisible", false);
    CHECK_TRUE(QMetaObject::invokeMethod(win, "openQuickLook", Q_ARG(QVariant, QVariant(pngPath))));
    QTest::qWait(180);
    win->setProperty("quickLookVisible", false);
    QTest::qWait(180);

    // 11. Real mouse press/release selection (immediate press + multi-select preserve + singular '1 item' + sidebar Trash without header)
    CHECK_TRUE(writeFile(subFolder + QStringLiteral("/one.txt"), "1"));
    CHECK_TRUE(bridge.getFileDetails(subFolder).value(QStringLiteral("sizeStr")).toString() == QStringLiteral("1 item"));
    for (const QVariant& sv : bridge.sidebarLocations()) {
        const QVariantMap sm = sv.toMap();
        CHECK_TRUE(!(sm.value(QStringLiteral("isHeader")).toBool() && sm.value(QStringLiteral("label")).toString() == QStringLiteral("TRASH")));
    }

    bridge.setViewMode(0);
    QTest::qWait(80);
    QQuickItem* notesTxtItem = findByText(win->contentItem(), QStringLiteral("notes.txt"));
    QQuickItem* subDirItem = findByText(win->contentItem(), QStringLiteral("SubDir"));
    CHECK_TRUE(notesTxtItem != nullptr && subDirItem != nullptr);
    const QPoint notesPt = notesTxtItem->mapToScene(QPointF(notesTxtItem->width() * 0.5, -10.0)).toPoint();
    const QPoint subPt = subDirItem->mapToScene(QPointF(subDirItem->width() * 0.5, -10.0)).toPoint();

    // Pressing an unselected item selects it IMMEDIATELY on mousePress (before release!)
    bridge.setSelectedPaths({txtPath});
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, subPt);
    QTest::qWait(20);
    CHECK_TRUE(bridge.selectedCount() == 1);
    CHECK_TRUE(bridge.selectedPath() == subFolder);
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, subPt);
    QTest::qWait(20);

    // Pressing an item that is already in a multi-selection MUST NOT collapse on mousePress,
    // and only collapses on clean click release without drag
    bridge.setSelectedPaths({txtPath, pngPath});
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, notesPt);
    QTest::qWait(20);
    CHECK_TRUE(bridge.selectedCount() == 2);
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, notesPt);
    QTest::qWait(20);
    CHECK_TRUE(bridge.selectedCount() == 1);
    CHECK_TRUE(bridge.selectedPath() == txtPath);

    // Dragging inside empty toolbar/breadcrumb area >= 5px must NOT open addressBarEditMode
    win->setProperty("addressBarEditMode", false);
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, QPoint(330, 25));
    QTest::mouseMove(win, QPoint(350, 25));
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, QPoint(350, 25));
    QTest::qWait(30);
    CHECK_TRUE(!win->property("addressBarEditMode").toBool());

    // Clean click (< 5px movement) inside empty breadcrumb area opens addressBarEditMode
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, QPoint(330, 25));
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, QPoint(330, 25));
    QTest::qWait(30);
    CHECK_TRUE(win->property("addressBarEditMode").toBool());
    win->setProperty("addressBarEditMode", false);

    if (!qmlWarnings.empty()) {
        for (const auto& w : qmlWarnings) {
            std::cerr << "QML WARNING: " << w.toStdString() << "\n";
        }
        return 1;
    }

    std::cout << "PHASE5_FEATURES_TESTS_PASSED=1\n";
    std::cout << "QML_WARNINGS=0\n";
    return 0;
}
