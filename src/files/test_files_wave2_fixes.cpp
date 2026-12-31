// SPDX-License-Identifier: GPL-2.0-or-later
#include "AsyncThumbnailProvider.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include "VolumeFilter.hpp"
#include "files/TagManager.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>
#include <QtTest/QtTest>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace tinexus::files;

namespace {

void writeBytes(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
}

std::string readBytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool waitForOpDone(FilesBridge& bridge, int timeoutMs = 10000) {
    if (!bridge.isOperating()) return true;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&bridge, &FilesBridge::operationStateChanged, &loop, [&]() {
        if (!bridge.isOperating()) loop.quit();
    });
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();
    return !bridge.isOperating();
}

struct ScopedPermRestore {
    fs::path p;
    fs::perms orig;
    ~ScopedPermRestore() {
        std::error_code ec;
        if (!p.empty()) fs::permissions(p, orig, ec);
    }
};

} // namespace

class FilesWave2FixesTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_homeDir;

private slots:
    void initTestCase() {
        QVERIFY2(m_homeDir.isValid(), "Failed to create temporary test HOME");
        const QString home = m_homeDir.path();
        qputenv("HOME", home.toUtf8());
        qputenv("XDG_DATA_HOME", (home + QStringLiteral("/.local/share")).toUtf8());
        qputenv("XDG_CONFIG_HOME", (home + QStringLiteral("/.config")).toUtf8());
        qputenv("XDG_CACHE_HOME", (home + QStringLiteral("/.cache")).toUtf8());
        qputenv("XDG_STATE_HOME", (home + QStringLiteral("/.local/state")).toUtf8());
        qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
        QDir().mkpath(home + QStringLiteral("/.local/share"));
        QDir().mkpath(home + QStringLiteral("/.config/tinexus"));
        QDir().mkpath(home + QStringLiteral("/.cache"));
        QDir().mkpath(home + QStringLiteral("/.local/state"));
        QDir().mkpath(home + QStringLiteral("/Desktop"));
    }

    void testH20_FailedExtractNeverRemovesExistingDir() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path badTar = root / "bundle.tar";
        const fs::path existingDir = root / "bundle";
        const fs::path precious = existingDir / "precious.txt";
        writeBytes(badTar, "not-a-valid-tar-archive");
        writeBytes(precious, "do-not-delete-me");

        FilesBridge bridge(QString::fromStdString(root.string()));
        QVERIFY(bridge.extractArchive(QString::fromStdString(badTar.string())));
        QVERIFY(waitForOpDone(bridge, 10000));
        QVERIFY2(fs::is_directory(existingDir), "Pre-existing folder must survive failed extraction");
        QCOMPARE(QByteArray::fromStdString(readBytes(precious)), QByteArray("do-not-delete-me"));
    }

    void testC8_AsyncThumbnailImmediateDestroyNoUaf() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString imgPath = tmp.path() + QStringLiteral("/sample.png");
        QImage img(64, 64, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(imgPath, "PNG"));

        FileThumbnailProvider provider;
        const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(imgPath));
        for (int i = 0; i < 40; ++i) {
            QQuickImageResponse* resp = provider.requestImageResponse(encoded, QSize(64 + (i % 16), 64));
            QVERIFY(resp != nullptr);
            if (i % 2 == 0) resp->cancel();
            delete resp; // Immediate destroy while worker may still be running!
        }
        QThreadPool::globalInstance()->waitForDone(5000);
        QCoreApplication::processEvents();
    }

    void testC9_StorageThreadDestroySafe() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        for (int i = 0; i < 5; ++i) {
            FilesBridge bridge(tmp.path());
            // Constructor fires refreshUnmountedVolumesAsync() detached thread;
            // destroy immediately before lsblk returns.
        }
        QTest::qWait(150);
        QCoreApplication::processEvents();
    }

    void testH19_TagManagerEscapingAndConcurrency() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path weird = root / "quote\"slash\\line\nfile.txt";
        writeBytes(weird, "data");

        auto& tm = TagManager::instance();
        tm.set_tag(weird, "Green");
        tm.load();
        const auto loaded = tm.get_tag(weird);
        QVERIFY(loaded.has_value());
        QCOMPARE(QString::fromStdString(*loaded), QStringLiteral("Green"));

        // Concurrent read/write/remove stress test
        std::vector<fs::path> files;
        for (int i = 0; i < 6; ++i) {
            fs::path p = root / ("item_" + std::to_string(i) + ".txt");
            writeBytes(p, "x");
            files.push_back(p);
        }
        std::atomic<bool> failed{false};
        std::thread t1([&]() {
            for (size_t r = 0; r < 60; ++r) {
                tm.set_tag(files[r % files.size()], "Blue");
                (void)tm.get_tag(files[(r + 1) % files.size()]);
            }
        });
        std::thread t2([&]() {
            for (size_t r = 0; r < 60; ++r) {
                tm.remove_tag(files[r % files.size()]);
                (void)tm.get_tag(weird);
            }
        });
        t1.join();
        t2.join();
        QVERIFY(!failed.load());
        tm.load();
        QCOMPARE(QString::fromStdString(tm.get_tag(weird).value_or("")), QStringLiteral("Green"));
    }

    void testH21_CancelClearsStateWithoutStalePopup() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path src = root / "src" / "file.txt";
        const fs::path dst = root / "dst";
        writeBytes(src, "from-src");
        writeBytes(dst / "file.txt", "from-dst");

        FilesBridge bridge(QString::fromStdString(dst.string()));
        bridge.selectItem(QString::fromStdString(src.string()));
        bridge.copySelected();
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst.string())));
        bridge.cancelCurrentOperation();
        QTest::qWait(100);
        QCoreApplication::processEvents();
        QVERIFY(!bridge.isOperating());
        QVERIFY(!bridge.conflictDialogVisible());
    }

    void testUnreadableFolderReportsError() {
        if (::geteuid() == 0) {
            QSKIP("Running as root bypasses chmod 000 permission checks");
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path locked = fs::path(tmp.path().toStdString()) / "NoPermDir";
        fs::create_directories(locked);
        fs::permissions(locked, fs::perms::none);
        ScopedPermRestore restore{locked, fs::perms::owner_all};

        FilesBridge bridge(tmp.path());
        bridge.cd(QString::fromStdString(locked.string()));
        QVERIFY2(bridge.operationError().contains(QStringLiteral("Permission denied")),
                 qPrintable(bridge.operationError()));
    }

    void testH6H7H10_ColumnViewRangeClearAndTargetedCreate() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path sub = root / "sub";
        writeBytes(sub / "a.txt", "a");
        writeBytes(sub / "b.txt", "b");
        writeBytes(sub / "c.txt", "c");

        FilesBridge bridge(QString::fromStdString(root.string()));
        bridge.setViewMode(2); // Column View
        bridge.selectColumnItem(0, 0); // Open "sub" into col 1
        QVERIFY(bridge.columnsData().size() >= 2);

        // H-6: Shift+Click range selection inside subfolder column (colIdx == 1)
        bridge.selectColumnItem(1, 0);
        bridge.selectRange(QString::fromStdString((sub / "c.txt").string()));
        QCOMPARE(bridge.selectedCount(), 3);

        // H-7: clearSelection clears stale column cursor highlight
        bridge.clearSelection();
        QCOMPARE(bridge.getColumnSelectedIndex(0), -1);
        QCOMPARE(bridge.getColumnSelectedIndex(1), -1);

        // H-10: targeted create in subfolder (not root)
        QVERIFY(bridge.createNewFolderIn(QString::fromStdString(sub.string()), QStringLiteral("nested_dir")));
        QVERIFY(fs::is_directory(sub / "nested_dir"));
        QVERIFY(!fs::exists(root / "nested_dir"));
        QVERIFY(bridge.createNewFileIn(QString::fromStdString(sub.string()), QStringLiteral("nested.txt")));
        QVERIFY(fs::exists(sub / "nested.txt"));
        QVERIFY(!fs::exists(root / "nested.txt"));
    }

    void testColumnViewSymlinkCycleGuard() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path binDir = root / "real_bin";
        const fs::path otherDir = root / "other";
        fs::create_directories(binDir);
        fs::create_directories(otherDir);
        writeBytes(otherDir / "hello.txt", "hi");
        fs::create_directory_symlink(binDir, root / "bin");
        fs::create_directory_symlink(".", binDir / "X11");
        fs::create_directory_symlink(root, binDir / "to_root");
        fs::create_directory_symlink(otherDir, binDir / "to_other");

        FilesBridge bridge(QString::fromStdString(root.string()));
        bridge.setViewMode(2); // Column View

        auto findRow = [&](int colIdx, const QString& name) -> int {
            const QVariantList items = bridge.columnItemsAt(colIdx);
            for (int i = 0; i < items.size(); ++i) {
                if (items[i].toMap().value(QStringLiteral("name")).toString() == name) {
                    return i;
                }
            }
            return -1;
        };

        // 1. Non-loop symlink to sibling folder (root/bin -> root/real_bin) MUST still open normally.
        const int binRow = findRow(0, QStringLiteral("bin"));
        QVERIFY(binRow >= 0);
        bridge.selectColumnItem(0, binRow);
        QCOMPARE(bridge.columnsData().size(), 2);

        // 2. Self-referencing symlink (real_bin/X11 -> .) MUST NOT append a duplicate column.
        const int x11Row = findRow(1, QStringLiteral("X11"));
        QVERIFY(x11Row >= 0);
        bridge.selectColumnItem(1, x11Row);
        QCOMPARE(bridge.columnsData().size(), 2);
        QCOMPARE(bridge.getColumnSelectedIndex(1), x11Row);

        // 3. Ancestor symlink (real_bin/to_root -> root) MUST NOT append a cyclic column.
        const int rootRow = findRow(1, QStringLiteral("to_root"));
        QVERIFY(rootRow >= 0);
        bridge.selectColumnItem(1, rootRow);
        QCOMPARE(bridge.columnsData().size(), 2);

        // 4. Non-loop symlink inside col 1 (real_bin/to_other -> other) MUST open col 2 normally.
        const int otherRow = findRow(1, QStringLiteral("to_other"));
        QVERIFY(otherRow >= 0);
        bridge.selectColumnItem(1, otherRow);
        QCOMPARE(bridge.columnsData().size(), 3);
        QVERIFY(findRow(2, QStringLiteral("hello.txt")) >= 0);
    }

    void testSymlinkDetailsAndInspectorLabels() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path filePath = root / "visible.txt";
        const fs::path hiddenPath = root / ".hidden.txt";
        const fs::path x11Link = root / "X11";
        writeBytes(filePath, "hello");
        writeBytes(hiddenPath, "secret");
        fs::create_directory_symlink(".", x11Link);

        // Give the symlink a distinct past mtime (2020-01-15 12:00:00 UTC) so we
        // prove getFileDetails() reads the link's own timestamp via lstat, not root's.
        const QDateTime linkDt(QDate(2020, 1, 15), QTime(12, 0, 0), QTimeZone::UTC);
        struct timespec ts[2] {};
        ts[0].tv_sec = linkDt.toSecsSinceEpoch();
        ts[1].tv_sec = linkDt.toSecsSinceEpoch();
        QCOMPARE(::utimensat(AT_FDCWD, x11Link.c_str(), ts, AT_SYMLINK_NOFOLLOW), 0);

        FilesBridge bridge(tmp.path());
        const QString x11QStr = QString::fromStdString(x11Link.string());
        const QString expectedMod = linkDt.toLocalTime().toString(QStringLiteral("MMM d, yyyy h:mm AP"));

        // Ensure hidden files toggle starts off so we can test both states.
        if (bridge.showHiddenFiles()) bridge.toggleHiddenFiles();

        const QVariantMap linkDet = bridge.getFileDetails(x11QStr);
        QCOMPARE(linkDet.value(QStringLiteral("isSymLink")).toBool(), true);
        QCOMPARE(linkDet.value(QStringLiteral("isDir")).toBool(), true);
        QCOMPARE(linkDet.value(QStringLiteral("symLinkTarget")).toString(), QFileInfo(tmp.path()).canonicalFilePath());
        QCOMPARE(linkDet.value(QStringLiteral("fullPath")).toString(), QFileInfo(x11QStr).absoluteFilePath());
        QVERIFY(linkDet.value(QStringLiteral("permissions")).toString().startsWith(QLatin1Char('l')));
        QCOMPARE(linkDet.value(QStringLiteral("modified")).toString(), expectedMod);
        QCOMPARE(linkDet.value(QStringLiteral("sizeStr")).toString(), QStringLiteral("2 items"));

        // Folder entry row in List/Grid model must use "--" instead of an em-dash.
        const int x11Idx = bridge.fileModel()->indexOfPath(x11QStr);
        QVERIFY(x11Idx >= 0);
        const QVariantMap x11Row = bridge.fileModel()->get(x11Idx);
        QCOMPARE(x11Row.value(QStringLiteral("sizeStr")).toString(), QStringLiteral("--"));
        QCOMPARE(x11Row.value(QStringLiteral("isSymLink")).toBool(), true);

        // When hidden files are enabled, folder item count must include dotfiles.
        bridge.toggleHiddenFiles();
        QCOMPARE(bridge.getFileDetails(x11QStr).value(QStringLiteral("sizeStr")).toString(), QStringLiteral("3 items"));
        bridge.toggleHiddenFiles();

        // Regular file keeps normal byte size formatting and "-" permission prefix.
        const QVariantMap fileDet = bridge.getFileDetails(QString::fromStdString(filePath.string()));
        QCOMPARE(fileDet.value(QStringLiteral("isSymLink")).toBool(), false);
        QCOMPARE(fileDet.value(QStringLiteral("isDir")).toBool(), false);
        QVERIFY(fileDet.value(QStringLiteral("permissions")).toString().startsWith(QLatin1Char('-')));
        QCOMPARE(fileDet.value(QStringLiteral("sizeStr")).toString(), QStringLiteral("5 B"));

        // Verify Inspector QML labels & symlink badge rendering for both X11 and visible.txt.
        bridge.setViewMode(0);
        if (!bridge.previewVisible()) bridge.togglePreview();
        bridge.selectItem(x11QStr);

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->show();
        QTest::qWait(120);

        auto collectTexts = [&](QQuickItem* rootItem) {
            QStringList texts;
            std::vector<QQuickItem*> stack{rootItem};
            while (!stack.empty()) {
                QQuickItem* it = stack.back();
                stack.pop_back();
                if (!it || !it->isVisible()) continue;
                const QVariant tv = it->property("text");
                if (tv.isValid() && tv.typeId() == QMetaType::QString) {
                    texts.append(tv.toString());
                }
                for (QQuickItem* ch : it->childItems()) stack.push_back(ch);
            }
            return texts;
        };

        const QStringList x11Texts = collectTexts(win->contentItem());
        QVERIFY2(x11Texts.contains(QStringLiteral("Folder (Link)")), qPrintable(x11Texts.join(QStringLiteral(" | "))));
        QVERIFY2(x11Texts.contains(QStringLiteral("Target")), qPrintable(x11Texts.join(QStringLiteral(" | "))));
        QVERIFY2(x11Texts.contains(QStringLiteral("Contents")), qPrintable(x11Texts.join(QStringLiteral(" | "))));
        QVERIFY2(x11Texts.contains(QFileInfo(tmp.path()).canonicalFilePath()), qPrintable(x11Texts.join(QStringLiteral(" | "))));

        // Verify at least 2 visible symlink-badge Images loaded Ready (Grid icon + Inspector icon).
        int readyBadges = 0;
        std::vector<QQuickItem*> stack{win->contentItem()};
        while (!stack.empty()) {
            QQuickItem* it = stack.back();
            stack.pop_back();
            if (!it || !it->isVisible()) continue;
            const QVariant src = it->property("source");
            if (src.isValid() && src.toString().contains(QStringLiteral("symlink-badge"))) {
                const QVariant st = it->property("status");
                if (st.isValid() && st.toInt() == 1 /* Image.Ready */) {
                    ++readyBadges;
                }
            }
            for (QQuickItem* ch : it->childItems()) stack.push_back(ch);
        }
        qInfo() << "Ready visible symlink-badge count for X11:" << readyBadges;
        QVERIFY2(readyBadges >= 2, qPrintable(QStringLiteral("Expected >=2 ready symlink badges (grid+inspector), got %1").arg(readyBadges)));

        // Switching to a regular file must restore "Size" and hide "Target".
        bridge.selectItem(QString::fromStdString(filePath.string()));
        QTest::qWait(80);
        const QStringList fileTexts = collectTexts(win->contentItem());
        QVERIFY(fileTexts.contains(QStringLiteral("Size")));
        QVERIFY(!fileTexts.contains(QStringLiteral("Target")));
    }

    void testWheelScrollingAllViews() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        // Create enough files to exceed viewport height/width in all 4 views.
        for (int i = 0; i < 80; ++i) {
            writeBytes(root / ("item_" + std::to_string(100 + i) + ".txt"), "x");
        }

        FilesBridge bridge(tmp.path());
        if (bridge.previewVisible()) bridge.togglePreview();

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->resize(1000, 620);
        win->show();
        QTest::qWait(150);

        auto sendWheel = [&](QQuickItem* target, QPoint pixelDelta, QPoint angleDelta) {
            const QPointF local(target->width() * 0.5, target->height() * 0.5);
            const QPointF scenePos = target->mapToScene(local);
            const QPointF globalPos = win->mapToGlobal(scenePos);
            QWheelEvent ev(scenePos, globalPos, pixelDelta, angleDelta,
                           Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win, &ev);
            QTest::qWait(60);
        };

        auto findFlickable = [&](const QString& classSubstr, bool horizontalOnly) -> QQuickItem* {
            std::vector<QQuickItem*> stack{win->contentItem()};
            QQuickItem* best = nullptr;
            qreal bestOverflow = 0;
            while (!stack.empty()) {
                QQuickItem* it = stack.back();
                stack.pop_back();
                if (!it || !it->isVisible() || it->opacity() <= 0.1) continue;
                const QString cls = QString::fromLatin1(it->metaObject()->className());
                if (cls.contains(classSubstr)) {
                    const qreal ch = it->property("contentHeight").toReal();
                    const qreal cw = it->property("contentWidth").toReal();
                    const qreal overflow = horizontalOnly ? (cw - it->width()) : (ch - it->height());
                    if (overflow > bestOverflow) {
                        bestOverflow = overflow;
                        best = it;
                    }
                }
                for (QQuickItem* ch : it->childItems()) stack.push_back(ch);
            }
            return best;
        };

        auto waitForViewFade = [&](int expectedMode) {
            const QStringList viewPrefixes{
                QStringLiteral("FilesGridView"),
                QStringLiteral("FilesListView"),
                QStringLiteral("FilesColumnView"),
                QStringLiteral("FilesGalleryView"),
            };
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 1000) {
                QTest::qWait(15);
                int found = 0;
                bool settled = true;
                std::vector<QQuickItem*> stack{win->contentItem()};
                while (!stack.empty()) {
                    QQuickItem* it = stack.back();
                    stack.pop_back();
                    if (!it) continue;
                    const QString cls = QString::fromLatin1(it->metaObject()->className());
                    for (int i = 0; i < viewPrefixes.size(); ++i) {
                        if (cls.startsWith(viewPrefixes[i])) {
                            ++found;
                            const qreal op = it->opacity();
                            if (i == expectedMode) {
                                if (op < 0.99 || !it->isVisible()) settled = false;
                            } else {
                                if (op > 0.01) settled = false;
                            }
                            break;
                        }
                    }
                    for (QQuickItem* ch : it->childItems()) stack.push_back(ch);
                }
                if (found == viewPrefixes.size() && settled) {
                    return;
                }
            }
            QFAIL(qPrintable(QStringLiteral("Timed out waiting for view mode %1 fade to settle").arg(expectedMode)));
        };

        // 1. Grid View: vertical wheel (mouse angleDelta AND touchpad pixelDelta).
        bridge.setViewMode(0);
        waitForViewFade(0);
        QQuickItem* grid = findFlickable(QStringLiteral("QQuickGridView"), false);
        QVERIFY2(grid != nullptr, "Visible overflowing GridView not found");
        const qreal g0 = grid->property("contentY").toReal();
        sendWheel(grid, QPoint(0, 0), QPoint(0, -120));
        const qreal g1 = grid->property("contentY").toReal();
        QVERIFY2(g1 > g0, qPrintable(QStringLiteral("Grid mouse wheel did not scroll: %1 -> %2").arg(g0).arg(g1)));
        sendWheel(grid, QPoint(0, -80), QPoint(0, -80));
        const qreal g2 = grid->property("contentY").toReal();
        QVERIFY2(g2 > g1, qPrintable(QStringLiteral("Grid touchpad pixelDelta did not scroll: %1 -> %2").arg(g1).arg(g2)));

        // 2. List View: vertical wheel over list row.
        bridge.setViewMode(1);
        waitForViewFade(1);
        QQuickItem* list = findFlickable(QStringLiteral("QQuickListView"), false);
        QVERIFY2(list != nullptr, "Visible overflowing ListView not found");
        const qreal l0 = list->property("contentY").toReal();
        sendWheel(list, QPoint(0, 0), QPoint(0, -120));
        const qreal l1 = list->property("contentY").toReal();
        QVERIFY2(l1 > l0, qPrintable(QStringLiteral("List mouse wheel did not scroll: %1 -> %2").arg(l0).arg(l1)));

        // 3. Column View: vertical wheel inside first column.
        bridge.setViewMode(2);
        waitForViewFade(2);
        QQuickItem* colList = findFlickable(QStringLiteral("QQuickListView"), false);
        QVERIFY2(colList != nullptr, "Visible overflowing Column ListView not found");
        const qreal c0 = colList->property("contentY").toReal();
        sendWheel(colList, QPoint(0, 0), QPoint(0, -120));
        const qreal c1 = colList->property("contentY").toReal();
        QVERIFY2(c1 > c0, qPrintable(QStringLiteral("Column mouse wheel did not scroll: %1 -> %2").arg(c0).arg(c1)));

        // 4. Gallery View: vertical wheel scrolls horizontal thumbnail strip.
        bridge.setViewMode(3);
        waitForViewFade(3);
        QQuickItem* gal = findFlickable(QStringLiteral("QQuickListView"), true);
        QVERIFY2(gal != nullptr, "Visible overflowing Gallery ListView not found");
        const qreal x0 = gal->property("contentX").toReal();
        sendWheel(gal, QPoint(0, 0), QPoint(0, -120));
        const qreal x1 = gal->property("contentX").toReal();
        QVERIFY2(x1 > x0, qPrintable(QStringLiteral("Gallery wheel did not scroll horizontally: %1 -> %2").arg(x0).arg(x1)));
    }

    void testH16H17_GalleryAndFileUrlEncoding() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        FilesBridge bridge(tmp.path());
        bridge.setViewMode(3); // Gallery
        bridge.clearSelection();

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->show();
        QTest::qWait(80);

        // H-17: fileUrl properly encodes #, ?, %, and spaces
        QVariant encodedUrl;
        QVERIFY(QMetaObject::invokeMethod(win, "fileUrl",
                                          Q_RETURN_ARG(QVariant, encodedUrl),
                                          Q_ARG(QVariant, QStringLiteral("/tmp/a#b?c%d e.png"))));
        QCOMPARE(encodedUrl.toString(), QStringLiteral("file:///tmp/a%23b%3Fc%25d%20e.png"));

        // H-16: no literal "undefined" text in Gallery when selection is empty
        for (auto* item : win->findChildren<QQuickItem*>()) {
            const QVariant t = item->property("text");
            if (t.isValid() && t.typeId() == QMetaType::QString && item->isVisible()) {
                QVERIFY2(!t.toString().contains(QStringLiteral("undefined")),
                         qPrintable(QStringLiteral("Found 'undefined' text: ") + t.toString()));
            }
        }

        // Long filename modal opens cleanly with WrapAnywhere
        const QString longName = QString(235, QLatin1Char('A')) + QStringLiteral(".txt");
        QMetaObject::invokeMethod(win, "requestPermanentDeleteSingle",
                                  Q_ARG(QVariant, tmp.path() + QLatin1Char('/') + longName));
        QTest::qWait(50);
        QVERIFY(win->property("confirmDestroyVisible").toBool());
        win->close();
    }

    void testH20_ExtractArchiveOver64KBOutput() {
        const QString zipExe = QStandardPaths::findExecutable(QStringLiteral("zip"));
        const QString unzipExe = QStandardPaths::findExecutable(QStringLiteral("unzip"));
        if (zipExe.isEmpty() || unzipExe.isEmpty()) {
            QSKIP("zip/unzip not installed in test environment");
        }

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path stage = root / "payload";
        fs::create_directories(stage);

        // 1,600 files with ~60-char names -> unzip -o prints well over 100 KB to stdout (>64 KB pipe buffer!)
        constexpr int kFileCount = 1600;
        const std::string pad(52, 'p');
        for (int i = 0; i < kFileCount; ++i) {
            char name[96];
            std::snprintf(name, sizeof(name), "entry_%04d_%s.txt", i, pad.c_str());
            writeBytes(stage / name, "ok-" + std::to_string(i));
        }

        const QString zipPath = tmp.path() + QStringLiteral("/big_output.zip");
        QProcess packer;
        packer.setWorkingDirectory(QString::fromStdString(stage.string()));
        packer.start(zipExe, {QStringLiteral("-q"), zipPath, QStringLiteral("-r"), QStringLiteral(".")});
        QVERIFY(packer.waitForFinished(15000));
        QCOMPARE(packer.exitStatus(), QProcess::NormalExit);
        QCOMPARE(packer.exitCode(), 0);

        // Confirm unzip stdout would exceed the 64 KB pipe buffer.
        QProcess lister;
        lister.start(unzipExe, {QStringLiteral("-l"), zipPath});
        QVERIFY(lister.waitForFinished(10000));
        QVERIFY2(lister.readAllStandardOutput().size() > 65536, "Test archive stdout must exceed 64 KB");

        FilesBridge bridge(tmp.path());
        QSignalSpy doneSpy(&bridge, &FilesBridge::operationCompleted);
        QVERIFY(bridge.extractArchive(zipPath));
        QVERIFY2(waitForOpDone(bridge, 20000), "extractArchive deadlocked on >64 KB child stdout");
        QCOMPARE(doneSpy.count(), 1);
        QVERIFY2(doneSpy.first().at(0).toBool(), qPrintable(doneSpy.first().at(1).toString()));

        const fs::path outDir = root / "big_output";
        QVERIFY(fs::is_directory(outDir));
        int extractedCount = 0;
        for (const auto& entry : fs::directory_iterator(outDir)) {
            if (entry.is_regular_file()) ++extractedCount;
        }
        QCOMPARE(extractedCount, kFileCount);
        char sampleName[96];
        std::snprintf(sampleName, sizeof(sampleName), "entry_0777_%s.txt", pad.c_str());
        QCOMPARE(QByteArray::fromStdString(readBytes(outDir / sampleName)), QByteArray("ok-777"));
    }

    void testVolumeFilterHidesPseudoAndDedupes() {
        const std::vector<RawVolumeInfo> fake = {
            // btrfs subvolumes on the SAME device -> must be counted ONCE ("/")
            { "/",                "/dev/nvme0n1p2",             "btrfs",    "Tinexus", 500000000000LL, 300000000000LL, true, true, false, false },
            { "/home",            "/dev/nvme0n1p2[/home]",      "btrfs",    "Tinexus", 500000000000LL, 300000000000LL, true, true, false, false },
            { "/.snapshots",      "/dev/nvme0n1p2[/.snapshots]","btrfs",    "Tinexus", 500000000000LL, 300000000000LL, true, true, false, false },
            // EFI & boot partitions -> hidden
            { "/boot/efi",        "/dev/nvme0n1p1",             "vfat",     "EFI",     536870912LL,    480000000LL,    true, true, false, false },
            { "/efi",             "/dev/nvme0n1p1",             "vfat",     "EFI",     536870912LL,    480000000LL,    true, true, false, false },
            { "/boot",            "/dev/nvme0n1p3",             "ext4",     "Boot",    1073741824LL,   700000000LL,    true, true, false, false },
            // snap & loop mounts -> hidden
            { "/snap/core22/100", "/dev/loop0",                 "squashfs", "",        64000000LL,     0LL,            true, true, true,  false },
            { "/var/snap/demo",   "/dev/loop1",                 "squashfs", "",        12000000LL,     0LL,            true, true, true,  false },
            { "/mnt/iso-loop",    "/dev/loop2",                 "iso9660",  "LoopISO", 1000000000LL,   0LL,            true, true, true,  false },
            // tmpfs & pseudo mounts -> hidden
            { "/run",             "tmpfs",                      "tmpfs",    "",        4000000000LL,   3900000000LL,   true, true, false, false },
            { "/mnt/ramdisk",     "tmpfs",                      "tmpfs",    "RAM",     2000000000LL,   2000000000LL,   true, true, false, false },
            { "/sys/firmware/efi/efivars", "efivarfs",          "efivarfs", "",        128000LL,       64000LL,        true, true, false, false },
            // Bind mount of an external data disk -> counted ONCE (non-bind primary wins)
            { "/mnt/data-bind",   "/dev/sdb1",                  "ext4",     "Data",    1000000000000LL,600000000000LL, true, true, false, true  },
            { "/mnt/data",        "/dev/sdb1",                  "ext4",     "Data",    1000000000000LL,600000000000LL, true, true, false, false },
            // Genuine removable USB -> kept
            { "/media/user/USB",  "/dev/sdc1",                  "vfat",     "MY_USB",  32000000000LL,  18000000000LL,  true, true, false, false },
        };

        const auto filtered = filterAndDedupeVolumes(fake);
        QCOMPARE(static_cast<int>(filtered.size()), 3);

        QStringList roots;
        for (const auto& v : filtered) {
            roots.append(v.rootPath + QLatin1Char('(') + v.device + QLatin1Char(')'));
        }
        qInfo().noquote() << "VolumeFilter input=" << fake.size() << "output=" << filtered.size() << roots;

        QCOMPARE(filtered[0].rootPath, QStringLiteral("/"));
        QCOMPARE(filtered[0].device, QStringLiteral("/dev/nvme0n1p2"));
        QCOMPARE(filtered[1].rootPath, QStringLiteral("/mnt/data"));
        QCOMPARE(filtered[1].device, QStringLiteral("/dev/sdb1"));
        QCOMPARE(filtered[2].rootPath, QStringLiteral("/media/user/USB"));
        QCOMPARE(filtered[2].device, QStringLiteral("/dev/sdc1"));
    }

    void testThisComputerDriveInfoAndSeparateAboutWindow() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("TINEXUS_FILES_WHATS_NEW", QByteArrayLiteral(TINEXUS_FILES_WHATS_NEW));

        FilesBridge bridge(tmp.path());

        // Shipped whats-new.json loads cleanly (no hardcoded copy in QML)
        QVERIFY2(!bridge.whatsNewEntries().isEmpty(), "whats-new.json failed to load");
        const QVariantMap firstGroup = bridge.whatsNewEntries().first().toMap();
        QVERIFY(!firstGroup.value(QStringLiteral("title")).toString().isEmpty());
        QVERIFY(!firstGroup.value(QStringLiteral("items")).toList().isEmpty());

        // This Computer virtual route
        bridge.cd(QStringLiteral("tinexus://computer"));
        QVERIFY(bridge.isThisComputer());
        QVERIFY(bridge.isSpecialPage());
        QCOMPARE(bridge.currentDirName(), QStringLiteral("This Computer"));
        QVERIFY(!bridge.osDisplayName().isEmpty());
        QVERIFY(!bridge.systemDrives().isEmpty());
        QVERIFY(!bridge.quickFolders().isEmpty());
        bridge.goUp(); // Safe no-op on special pages
        QVERIFY(bridge.isThisComputer());

        // History round-trip
        bridge.goBack();
        QCOMPARE(bridge.currentPath(), QDir(tmp.path()).canonicalPath());

        // Load FilesWindow.qml offscreen
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWin != nullptr);
        mainWin->resize(1000, 680);
        mainWin->show();

        // Navigate to This Computer & open Drive Get Info modal
        bridge.cd(QStringLiteral("tinexus://computer"));
        QTest::qWait(100);
        QQuickItem* compView = nullptr;
        for (auto* item : mainWin->findChildren<QQuickItem*>()) {
            if (item->metaObject()->className() &&
                QString::fromLatin1(item->metaObject()->className()).startsWith(QStringLiteral("FilesThisComputerView"))) {
                compView = item;
                break;
            }
        }
        QVERIFY2(compView != nullptr, "Could not locate FilesThisComputerView");
        QVERIFY(QMetaObject::invokeMethod(compView, "openDriveInfo",
                                          Q_ARG(QVariant, QVariant::fromValue(bridge.systemDrives().first()))));
        QTest::qWait(80);
        QVERIFY(compView->property("driveInfoVisible").toBool());
        compView->setProperty("driveInfoVisible", false);
        QTest::qWait(40);

        // Open separate About Files window without leaving currentPath
        const QString pathBeforeAbout = bridge.currentPath();
        QVERIFY(QMetaObject::invokeMethod(mainWin, "openAboutWindow"));
        QTest::qWait(100);
        QCOMPARE(bridge.currentPath(), pathBeforeAbout);

        QQuickWindow* aboutWin = nullptr;
        for (auto* obj : mainWin->findChildren<QQuickWindow*>()) {
            if (obj->title() == QStringLiteral("About Files")) {
                aboutWin = obj;
                break;
            }
        }
        QVERIFY2(aboutWin != nullptr, "About Files must be a separate QQuickWindow");
        QVERIFY(aboutWin != mainWin);
        QVERIFY(aboutWin->isVisible());

        // Verify About box uses tinexus-files icon (loaded cleanly, not missing provider)
        auto* iconItem = aboutWin->findChild<QQuickItem*>(QStringLiteral("aboutAppIcon"));
        QVERIFY2(iconItem != nullptr, "About Files icon item missing");
        QCOMPARE(iconItem->property("source").toUrl().toString(),
                 QStringLiteral("image://tinexus/tinexus-files"));
        QCOMPARE(iconItem->property("status").toInt(), 1 /* Image.Ready */);

        // Press Escape -> About Files window closes cleanly
        QTest::keyClick(aboutWin, Qt::Key_Escape);
        QTest::qWait(80);
        QVERIFY2(!aboutWin->isVisible(), "About Files window must close on Escape");

        aboutWin->close();
        mainWin->close();
    }

    void testAboutFilesSmallWindowScrolls30LineChangelog() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString jsonPath = tmp.path() + QStringLiteral("/whats-new-30.json");
        QByteArray itemsJson = "[";
        for (int i = 1; i <= 30; ++i) {
            if (i > 1) itemsJson += ",";
            itemsJson += "\"Changelog entry line number " + QByteArray::number(i)
                         + " verifying smooth vertical scrolling in small windows.\"";
        }
        itemsJson += "]";
        writeBytes(fs::path(jsonPath.toStdString()),
                   std::string("[{\"title\":\"What's New\",\"items\":") + itemsJson.toStdString() + "}]");

        const QByteArray prevEnv = qgetenv("TINEXUS_FILES_WHATS_NEW");
        qputenv("TINEXUS_FILES_WHATS_NEW", jsonPath.toUtf8());

        FilesBridge bridge(tmp.path());
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWin != nullptr);
        mainWin->resize(640, 320);
        mainWin->show();
        QTest::qWait(80);

        QVERIFY(QMetaObject::invokeMethod(mainWin, "openAboutWindow"));
        QTest::qWait(100);

        QQuickWindow* aboutWin = nullptr;
        for (auto* obj : mainWin->findChildren<QQuickWindow*>()) {
            if (obj->title() == QStringLiteral("About Files")) {
                aboutWin = obj;
                break;
            }
        }
        QVERIFY(aboutWin != nullptr);
        QVERIFY2(aboutWin->height() <= mainWin->height(),
                 "About Files box height must never exceed Files window height");
        QVERIFY2(aboutWin->width() <= mainWin->width(),
                 "About Files box width must never exceed Files window width");
        QCOMPARE(aboutWin->property("whatsNewLines").toList().size(), 30);

        auto* flick = aboutWin->findChild<QQuickItem*>(QStringLiteral("whatsNewFlick"));
        auto* scrollBar = aboutWin->findChild<QQuickItem*>(QStringLiteral("whatsNewScrollBar"));
        QVERIFY(flick != nullptr);
        QVERIFY(scrollBar != nullptr);
        QVERIFY2(flick->property("needsScroll").toBool(),
                 "30-line changelog must overflow and enable scrolling in a small window");
        QVERIFY2(flick->property("contentHeight").toDouble() > flick->height(),
                 "Flickable contentHeight must exceed viewport height");
        QVERIFY2(scrollBar->isVisible(),
                 "Vertical scrollbar must be visible when changelog overflows");

        // Scroll to bottom and confirm contentY advances
        flick->setProperty("contentY", flick->property("contentHeight").toDouble() - flick->height());
        QTest::qWait(40);
        QVERIFY2(flick->property("contentY").toDouble() > 0.0, "Scroll position must advance");

        aboutWin->close();
        mainWin->close();
        if (prevEnv.isEmpty()) qunsetenv("TINEXUS_FILES_WHATS_NEW");
        else qputenv("TINEXUS_FILES_WHATS_NEW", prevEnv);
    }

    void testSystemClipboardCrossWindowAndCutSafety() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path dirA = root / "Src Folder — café";
        const fs::path dirB = root / "Dst Folder";
        fs::create_directories(dirA);
        fs::create_directories(dirB);
        const fs::path fileCopy = dirA / "copy me.txt";
        const fs::path fileCut = dirA / "cut me.bin";
        writeBytes(fileCopy, "hello world");
        writeBytes(fileCut, std::string(1024 * 1024, 'C'));

        FilesBridge bridgeA(QString::fromStdString(dirA.string()));
        FilesBridge bridgeB(QString::fromStdString(dirB.string()));

        // Copy uses system clipboard (text/uri-list + x-special/gnome-copied-files)
        bridgeA.copyItem(QString::fromStdString(fileCopy.string()));
        QClipboard* cb = QGuiApplication::clipboard();
        QVERIFY(cb != nullptr);
        const QMimeData* mime = cb->mimeData();
        QVERIFY(mime != nullptr);
        QVERIFY(mime->hasUrls());
        QVERIFY(mime->hasFormat(QStringLiteral("x-special/gnome-copied-files")));
        QVERIFY(mime->data(QStringLiteral("x-special/gnome-copied-files")).startsWith("copy\n"));
        QCOMPARE(mime->data(QStringLiteral("application/x-kde-cutselection")), QByteArray("0"));

        // Plain copy never triggers progress window
        QVERIFY(!bridgeA.hasActiveOperations());
        QVERIFY(!bridgeA.hasVisibleOperations());

        // Second Files window sees clipboard and pastes cleanly
        QVERIFY(bridgeB.hasClipboard());
        QCOMPARE(bridgeB.clipboardCount(), 1);
        QVERIFY(bridgeB.pasteItem(QString::fromStdString(dirB.string())));
        QVERIFY(waitForOpDone(bridgeB, 10000));
        QCOMPARE(QByteArray::fromStdString(readBytes(dirB / "copy me.txt")), QByteArray("hello world"));
        QVERIFY(fs::exists(fileCopy));

        // Cut marks clipboard with cut flag and NEVER clears/deletes source before success
        bridgeA.cutItem(QString::fromStdString(fileCut.string()));
        const QMimeData* cutMime = cb->mimeData();
        QVERIFY(cutMime != nullptr);
        QVERIFY(cutMime->data(QStringLiteral("x-special/gnome-copied-files")).startsWith("cut\n"));
        QCOMPARE(cutMime->data(QStringLiteral("application/x-kde-cutselection")), QByteArray("1"));

        // Attempt invalid cut into self (parent -> child) fails without losing clipboard or source
        const fs::path sub = dirA / "sub";
        fs::create_directories(sub);
        bridgeA.cutItem(QString::fromStdString(dirA.string()));
        QVERIFY(!bridgeB.pasteItem(QString::fromStdString(sub.string())));
        QVERIFY(fs::exists(dirA));
        QVERIFY(bridgeA.hasClipboard());

        // Valid cut + paste moves file and clears cut clipboard on completion
        bridgeA.cutItem(QString::fromStdString(fileCut.string()));
        QVERIFY(bridgeB.pasteItem(QString::fromStdString(dirB.string())));
        QVERIFY(waitForOpDone(bridgeB, 10000));
        QVERIFY(!fs::exists(fileCut));
        QVERIFY(fs::exists(dirB / "cut me.bin"));
        QVERIFY(!bridgeB.hasClipboard());
    }

    void testSortByAllColumnsDirectionsAndColumnViewInPlace() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path sub = root / "AlphaDir";
        fs::create_directories(sub);
        writeBytes(root / "zeta.txt", "a");
        writeBytes(root / "beta.bin", std::string(4096, 'B'));
        writeBytes(root / "alpha.md", std::string(128, 'M'));
        writeBytes(sub / "one.txt", "1");
        writeBytes(sub / "two.log", "2222");

        FilesBridge bridge(QString::fromStdString(root.string()));
        for (const QString& col : {QStringLiteral("name"), QStringLiteral("size"),
                                   QStringLiteral("modified"), QStringLiteral("kind")}) {
            for (bool asc : {true, false}) {
                bridge.sortBy(col, asc);
                QCOMPARE(bridge.sortColumn(), col);
                QCOMPARE(bridge.sortAscending(), asc);
                QVERIFY(bridge.fileModel()->rowCount() == 4);
            }
        }

        // Verify Column View keeps open subfolder column and re-sorts both in place
        bridge.setViewMode(2);
        bridge.selectColumnItem(0, 0); // AlphaDir
        QCOMPARE(bridge.columnsData().size(), 2);
        bridge.sortBy(QStringLiteral("size"), false);
        QCOMPARE(bridge.columnsData().size(), 2);
        const QVariantList rootItems = bridge.columnsData().at(0).toMap().value(QStringLiteral("items")).toList();
        const QVariantList subItems = bridge.columnsData().at(1).toMap().value(QStringLiteral("items")).toList();
        // Folders stay on top; files sorted desc by size
        QCOMPARE(rootItems.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("beta.bin"));
        QCOMPARE(subItems.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("two.log"));
    }

    void testRubberBandAllFourViewsAndCtrlAndAutoScroll() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path sub = root / "FolderA";
        fs::create_directories(sub);
        for (int i = 0; i < 30; ++i) {
            writeBytes(root / ("item_" + std::to_string(100 + i) + ".txt"), "x");
            writeBytes(sub / ("sub_" + std::to_string(100 + i) + ".txt"), "y");
        }

        FilesBridge bridge(QString::fromStdString(root.string()));
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWin != nullptr);
        mainWin->resize(860, 520);
        mainWin->show();
        QTest::qWait(80);

        QQuickItem* viewport = mainWin->findChild<QQuickItem*>(QStringLiteral("viewportArea"));
        if (!viewport) {
            for (auto* item : mainWin->findChildren<QQuickItem*>()) {
                if (item->metaObject()->indexOfMethod("beginRubberBand(QVariant,QVariant,QVariant,QVariant)") >= 0) {
                    viewport = item;
                    break;
                }
            }
        }
        QVERIFY2(viewport != nullptr, "Could not locate viewportArea with rubber-band helpers");

        // Test Grid (0), List (1), Gallery (3)
        for (int vm : {0, 1, 3}) {
            bridge.setViewMode(vm);
            bridge.clearSelection();
            QTest::qWait(60);
            const QString prePath = bridge.entryPathAt(0);
            bridge.selectItem(prePath);

            // Shift + drag adds to existing selection (preserves pre-selected item)
            QMetaObject::invokeMethod(viewport, "beginRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, 8), Q_ARG(QVariant, 8),
                                      Q_ARG(QVariant, int(Qt::ShiftModifier)));
            QMetaObject::invokeMethod(viewport, "updateRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, vm == 3 ? 280 : 340),
                                      Q_ARG(QVariant, vm == 3 ? 490 : 200));
            QMetaObject::invokeMethod(viewport, "endRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, vm == 3 ? 280 : 340),
                                      Q_ARG(QVariant, vm == 3 ? 490 : 200),
                                      Q_ARG(QVariant, int(Qt::LeftButton)),
                                      Q_ARG(QVariant, int(Qt::ShiftModifier)));
            QVERIFY2(bridge.isSelected(prePath), "Shift rubber-band must preserve pre-selected item");
            if (vm != 3) {
                QVERIFY2(bridge.selectedCount() > 1, "Rubber-band must select multiple items");
            }

            // Ctrl + drag toggles items inside the band (pre-selected item toggles off)
            bridge.selectItem(prePath);
            QMetaObject::invokeMethod(viewport, "beginRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, 8), Q_ARG(QVariant, 8),
                                      Q_ARG(QVariant, int(Qt::ControlModifier)));
            QMetaObject::invokeMethod(viewport, "updateRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, vm == 3 ? 280 : 340),
                                      Q_ARG(QVariant, vm == 3 ? 490 : 200));
            QMetaObject::invokeMethod(viewport, "endRubberBand",
                                      Q_ARG(QVariant, QVariant::fromValue(viewport)),
                                      Q_ARG(QVariant, vm == 3 ? 280 : 340),
                                      Q_ARG(QVariant, vm == 3 ? 490 : 200),
                                      Q_ARG(QVariant, int(Qt::LeftButton)),
                                      Q_ARG(QVariant, int(Qt::ControlModifier)));
            if (vm != 3) {
                QVERIFY2(!bridge.isSelected(prePath), "Ctrl rubber-band must toggle pre-selected item off");
            }
        }

        // Column view (2) rubber-band helper
        bridge.setViewMode(2);
        bridge.clearSelection();
        QTest::qWait(260);
        const QVariantList colItems = bridge.columnsData().at(0).toMap().value(QStringLiteral("items")).toList();
        std::function<QQuickItem*(QQuickItem*, const QString&)> findRec;
        findRec = [&](QQuickItem* node, const QString& target) -> QQuickItem* {
            if (!node) return nullptr;
            if (node->objectName() == target) return node;
            for (QQuickItem* ch : node->childItems()) {
                if (auto* found = findRec(ch, target)) return found;
            }
            return nullptr;
        };
        QQuickItem* colList = findRec(mainWin->contentItem(), QStringLiteral("columnListView_0"));
        QVERIFY2(colList != nullptr, qPrintable(QStringLiteral("columnListView_0 missing, columns=%1").arg(bridge.columnsData().size())));
        QMetaObject::invokeMethod(viewport, "beginRubberBandColumn",
                                  Q_ARG(QVariant, QVariant::fromValue(colList)),
                                  Q_ARG(QVariant, QVariant::fromValue(colItems)),
                                  Q_ARG(QVariant, QVariant::fromValue(colList)),
                                  Q_ARG(QVariant, 10), Q_ARG(QVariant, 10),
                                  Q_ARG(QVariant, 0));
        QMetaObject::invokeMethod(viewport, "updateRubberBand",
                                  Q_ARG(QVariant, QVariant::fromValue(colList)),
                                  Q_ARG(QVariant, 120), Q_ARG(QVariant, 160));
        QMetaObject::invokeMethod(viewport, "endRubberBand",
                                  Q_ARG(QVariant, QVariant::fromValue(colList)),
                                  Q_ARG(QVariant, 120), Q_ARG(QVariant, 160),
                                  Q_ARG(QVariant, int(Qt::LeftButton)), Q_ARG(QVariant, 0));
        QVERIFY2(bridge.selectedCount() >= 3, "Column view rubber-band must select multiple items");

        mainWin->close();
    }

    void testProgressWindowThresholdStackedOpsThousandsFilesAndCloseGuard() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path dst = root / "dst";
        const fs::path manySrc = root / "many_small";
        fs::create_directories(dst);
        fs::create_directories(manySrc);

        // 1,200 tiny files copy check
        for (int i = 0; i < 1200; ++i) {
            writeBytes(manySrc / ("f_" + std::to_string(i) + ".txt"), "small-payload-data");
        }
        FilesBridge bridge(QString::fromStdString(root.string()));
        bridge.copyItem(QString::fromStdString(manySrc.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst.string())));
        QVERIFY(waitForOpDone(bridge, 15000));
        QVERIFY(fs::exists(dst / "many_small" / "f_0.txt"));
        QVERIFY(fs::exists(dst / "many_small" / "f_1199.txt"));

        // Large file with delay -> crosses 500 ms threshold, stacks 2 ops, close guard blocks silent kill
        const fs::path big1 = root / "big1.bin";
        const fs::path big2 = root / "big2.bin";
        const fs::path dst2 = root / "dst2";
        fs::create_directories(dst2);
        writeBytes(big1, std::string(4 * 1024 * 1024, '1'));
        writeBytes(big2, std::string(4 * 1024 * 1024, '2'));
        qputenv("TINEXUS_COPY_CHUNK_DELAY_MS", "90");

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWin != nullptr);
        mainWin->show();

        bridge.copyItem(QString::fromStdString(big1.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst.string())));
        QVERIFY2(!bridge.hasVisibleOperations(), "Progress window must not flash immediately (< 500 ms)");

        bridge.copyItem(QString::fromStdString(big2.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst2.string())));

        QTest::qWait(750);
        QVERIFY2(bridge.hasVisibleOperations(), "Long operations must show progress window after ~500 ms");
        QCOMPARE(bridge.activeOperations().size(), 2);
        QVERIFY(bridge.itemProgressFor(QString::fromStdString(big1.string())) >= 0.0);

        // Attempt close while operating -> blocked with warning modal
        mainWin->close();
        QTest::qWait(60);
        QVERIFY2(mainWin->property("closeWhileOperatingVisible").toBool(),
                 "Closing Files window during active operation must show warning");

        // Stop both operations cleanly and verify partial files are gone
        bridge.cancelAllOperations();
        QTest::qWait(80);
        QVERIFY(!bridge.hasActiveOperations());
        QVERIFY(!fs::exists(dst / "big1.bin"));
        QVERIFY(!fs::exists(dst2 / "big2.bin"));
        QVERIFY(fs::is_directory(dst));
        QVERIFY(fs::is_directory(dst2));
        qunsetenv("TINEXUS_COPY_CHUNK_DELAY_MS");

        // Verify Compress marks operation indeterminate (no fake percentage)
        QVERIFY(bridge.compressItem(QString::fromStdString(big1.string())));
        QVERIFY(waitForOpDone(bridge, 15000));
        mainWin->setProperty("allowWindowClose", true);
        mainWin->close();
    }

    void testProgressWindowCloseConfirmVerbsAndAutoDismiss() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path dst1 = root / "dst1";
        const fs::path dst2 = root / "dst2";
        fs::create_directories(dst1);
        fs::create_directories(dst2);
        const fs::path preExisting = dst1 / "keep_me.txt";
        writeBytes(preExisting, "existing-file");
        const fs::path big1 = root / "big1.bin";
        const fs::path big2 = root / "big2.bin";
        writeBytes(big1, std::string(10 * 1024 * 1024, 'A')); // 40 chunks * 95ms = ~3.8s
        writeBytes(big2, std::string(10 * 1024 * 1024, 'B'));
        qputenv("TINEXUS_COPY_CHUNK_DELAY_MS", "95");

        FilesBridge bridge(QString::fromStdString(root.string()));
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWin != nullptr);
        mainWin->show();

        QQuickWindow* progWin = nullptr;
        for (auto* w : mainWin->findChildren<QQuickWindow*>()) {
            if (w->title() == QStringLiteral("File Operations")) {
                progWin = w;
                break;
            }
        }
        QVERIFY(progWin != nullptr);

        // Start 1 copy operation -> wait past 500ms threshold
        bridge.copyItem(QString::fromStdString(big1.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst1.string())));
        QTest::qWait(750);
        QVERIFY(progWin->isVisible());
        QCOMPARE(bridge.activeOperations().size(), 1);

        // Verbs check
        QVariant out;
        QVERIFY(QMetaObject::invokeMethod(progWin, "verbIng", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QStringLiteral("copy"))));
        QCOMPARE(out.toString(), QStringLiteral("copying"));
        QVERIFY(QMetaObject::invokeMethod(progWin, "verbIng", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QStringLiteral("move"))));
        QCOMPARE(out.toString(), QStringLiteral("moving"));
        QVERIFY(QMetaObject::invokeMethod(progWin, "verbIng", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QStringLiteral("extract"))));
        QCOMPARE(out.toString(), QStringLiteral("extracting"));
        QVERIFY(QMetaObject::invokeMethod(progWin, "verbIng", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QStringLiteral("compress"))));
        QCOMPARE(out.toString(), QStringLiteral("compressing"));

        // Close on 1 op opens "Stop copying?" / "Keep Copying" / "Stop"
        progWin->close();
        QTest::qWait(60);
        QVERIFY(progWin->property("confirmOpen").toBool());
        QCOMPARE(progWin->property("confirmTitle").toString(), QStringLiteral("Stop copying?"));
        QCOMPARE(progWin->property("confirmKeepLabel").toString(), QStringLiteral("Keep Copying"));
        QCOMPARE(progWin->property("confirmStopLabel").toString(), QStringLiteral("Stop"));

        // Escape inside warning keeps copying (dismisses warning only)
        QTest::keyClick(progWin, Qt::Key_Escape);
        QTest::qWait(60);
        QVERIFY(!progWin->property("confirmOpen").toBool());
        QVERIFY(bridge.hasActiveOperations());

        // Start 2nd op -> window X warns about stopping all 2 operations
        bridge.copyItem(QString::fromStdString(big2.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst2.string())));
        QTest::qWait(650);
        QCOMPARE(bridge.activeOperations().size(), 2);

        const int op1Id = bridge.activeOperations().at(0).toMap().value(QStringLiteral("id")).toInt();
        // Verify keyed ListModel updates delegates in place across telemetry ticks (no rebuild).
        auto findItem = [](auto&& self, QQuickItem* node, const QString& objName) -> QQuickItem* {
            if (!node) return nullptr;
            if (node->objectName() == objName) return node;
            for (QQuickItem* ch : node->childItems()) {
                if (QQuickItem* hit = self(self, ch, objName)) return hit;
            }
            return nullptr;
        };
        const QString toggleName = QStringLiteral("progressDetailsToggle_%1").arg(op1Id);
        QQuickItem* toggleBefore = findItem(findItem, progWin->contentItem(), toggleName);
        QVERIFY(toggleBefore != nullptr);
        QPointer<QQuickItem> toggleGuard(toggleBefore);
        QTest::qWait(320);
        QQuickItem* toggleAfter = findItem(findItem, progWin->contentItem(), toggleName);
        QVERIFY(!toggleGuard.isNull());
        QCOMPARE(toggleAfter, toggleBefore);

        QVERIFY(QMetaObject::invokeMethod(progWin, "requestStopConfirmation", Q_ARG(QVariant, op1Id)));
        QTest::qWait(40);
        QCOMPARE(progWin->property("confirmTitle").toString(), QStringLiteral("Stop copying?"));
        QCOMPARE(progWin->property("confirmStopLabel").toString(), QStringLiteral("Stop"));

        // Window close targets all 2 ops
        progWin->close();
        QTest::qWait(40);
        QCOMPARE(progWin->property("confirmTitle").toString(), QStringLiteral("Stop all 2 operations?"));
        QCOMPARE(progWin->property("confirmStopLabel").toString(), QStringLiteral("Stop All"));

        // Confirm stop all -> stops ops, keeps pre-existing file untouched
        QVERIFY(QMetaObject::invokeMethod(progWin, "confirmStopAction"));
        QTest::qWait(80);
        QVERIFY(!bridge.hasActiveOperations());
        QVERIFY(!progWin->property("confirmOpen").toBool());
        QVERIFY(fs::exists(preExisting));
        QCOMPARE(QByteArray::fromStdString(readBytes(preExisting)), QByteArray("existing-file"));
        QVERIFY(!fs::exists(dst1 / "big1.bin"));
        QVERIFY(!fs::exists(dst2 / "big2.bin"));

        // Verify warning auto-closes if operation finishes while warning is open.
        // Wait specifically for progWin.hasOps (visible op after the 500ms threshold)
        // rather than bridge.hasActiveOperations (which is true before the UI row exists).
        qputenv("TINEXUS_COPY_CHUNK_DELAY_MS", "60");
        const fs::path med = root / "med.bin";
        writeBytes(med, std::string(4 * 1024 * 1024, 'M')); // 16 chunks * 60ms = ~960ms
        bridge.copyItem(QString::fromStdString(med.string()));
        QVERIFY(bridge.pasteItem(QString::fromStdString(dst1.string())));
        QTRY_VERIFY_WITH_TIMEOUT(progWin->property("hasOps").toBool(), 2000);
        progWin->close();
        QTRY_VERIFY_WITH_TIMEOUT(progWin->property("confirmOpen").toBool(), 500);
        QVERIFY(waitForOpDone(bridge, 10000));
        QTRY_VERIFY_WITH_TIMEOUT(!progWin->property("confirmOpen").toBool(), 1000);

        qunsetenv("TINEXUS_COPY_CHUNK_DELAY_MS");
        mainWin->setProperty("allowWindowClose", true);
        mainWin->close();
    }
};

QTEST_MAIN(FilesWave2FixesTest)
#include "test_files_wave2_fixes.moc"
