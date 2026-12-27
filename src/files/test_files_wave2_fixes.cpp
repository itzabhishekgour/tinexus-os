// SPDX-License-Identifier: GPL-2.0-or-later
#include "AsyncThumbnailProvider.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include "files/TagManager.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <QtTest/QtTest>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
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

    void testH16H17_GalleryAndFileUrlEncoding() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        FilesBridge bridge(tmp.path());
        bridge.setViewMode(3); // Gallery
        bridge.clearSelection();

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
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

    void testThisComputerAndAboutFilesPages() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        FilesBridge bridge(tmp.path());

        // This Computer virtual route
        bridge.cd(QStringLiteral("tinexus://computer"));
        QVERIFY(bridge.isThisComputer());
        QVERIFY(bridge.isSpecialPage());
        QVERIFY(!bridge.isAboutPage());
        QCOMPARE(bridge.currentDirName(), QStringLiteral("This Computer"));
        QVERIFY(!bridge.osDisplayName().isEmpty());
        QVERIFY(!bridge.systemDrives().isEmpty());
        QVERIFY(!bridge.quickFolders().isEmpty());
        QCOMPARE(bridge.breadcrumbs().size(), 1);
        QCOMPARE(bridge.breadcrumbs().first().toMap().value(QStringLiteral("label")).toString(),
                 QStringLiteral("This Computer"));
        bridge.goUp(); // Safe no-op on special pages
        QVERIFY(bridge.isThisComputer());

        // About Files virtual route
        bridge.cd(QStringLiteral("tinexus://about"));
        QVERIFY(bridge.isAboutPage());
        QVERIFY(bridge.isSpecialPage());
        QVERIFY(!bridge.isThisComputer());
        QCOMPARE(bridge.currentDirName(), QStringLiteral("About Files"));
        QVERIFY(!bridge.appVersion().isEmpty());
        QVERIFY(!bridge.qtRuntimeVersion().isEmpty());
        QCOMPARE(bridge.breadcrumbs().first().toMap().value(QStringLiteral("label")).toString(),
                 QStringLiteral("About Files"));

        // History round-trip: About -> Back -> This Computer -> Back -> tmp
        bridge.goBack();
        QVERIFY(bridge.isThisComputer());
        bridge.goBack();
        QCOMPARE(bridge.currentPath(), QDir(tmp.path()).canonicalPath());

        // Render both pages offscreen in FilesWindow.qml with zero errors
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->resize(980, 640);
        win->show();

        bridge.cd(QStringLiteral("tinexus://computer"));
        QTest::qWait(100);
        bool sawComputer = false;
        for (auto* item : win->findChildren<QQuickItem*>()) {
            if (item->property("text").toString() == QStringLiteral("DEVICES & DRIVES") && item->isVisible()) {
                sawComputer = true;
                break;
            }
        }
        QVERIFY2(sawComputer, "This Computer page did not render DEVICES & DRIVES");

        bridge.cd(QStringLiteral("tinexus://about"));
        QTest::qWait(100);
        bool sawWhatsNew = false;
        for (auto* item : win->findChildren<QQuickItem*>()) {
            if (item->property("text").toString() == QStringLiteral("WHAT'S NEW") && item->isVisible()) {
                sawWhatsNew = true;
                break;
            }
        }
        QVERIFY2(sawWhatsNew, "About Files page did not render WHAT'S NEW");

        win->close();
    }
};

QTEST_MAIN(FilesWave2FixesTest)
#include "test_files_wave2_fixes.moc"
