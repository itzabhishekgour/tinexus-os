// SPDX-License-Identifier: GPL-2.0-or-later
#include "FilesBridge.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <files/FileClipboard.hpp>
#include <files/file_model.hpp>
#include <files/file_operations.hpp>
#include <files/trash_manager.hpp>

#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtQuick/QQuickImageResponse>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <vector>

using namespace tinexus::files;

class TestFilesSafetyBatch1 : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_tmp;
    QString m_home;
    QString m_xdgConfig;
    QString m_xdgData;
    QString m_xdgCache;

private slots:
    void initTestCase() {
        QVERIFY(m_tmp.isValid());
        m_home = m_tmp.path() + QStringLiteral("/home");
        m_xdgConfig = m_tmp.path() + QStringLiteral("/config");
        m_xdgData = m_tmp.path() + QStringLiteral("/data");
        m_xdgCache = m_tmp.path() + QStringLiteral("/cache");
        QVERIFY(QDir().mkpath(m_home));
        QVERIFY(QDir().mkpath(m_xdgConfig));
        QVERIFY(QDir().mkpath(m_xdgData));
        QVERIFY(QDir().mkpath(m_xdgCache));
        qputenv("HOME", m_home.toUtf8());
        qputenv("XDG_CONFIG_HOME", m_xdgConfig.toUtf8());
        qputenv("XDG_DATA_HOME", m_xdgData.toUtf8());
        qputenv("XDG_CACHE_HOME", m_xdgCache.toUtf8());
        qputenv("TINEXUS_NO_DETACHED_LAUNCH", "1");
    }

    void sortItemsStrictWeakOrdering() {
        std::vector<FileItem> items;
        for (int i = 0; i < 40; ++i) {
            FileItem f;
            f.name = "same.txt";
            f.type = FileType::RegularFile;
            f.size_bytes = 123;
            f.mime_type = "text/plain";
            items.push_back(f);
        }
        FileModel::sort_items(items, SortCriteria::Name, SortDirection::Descending);
        FileModel::sort_items(items, SortCriteria::Size, SortDirection::Descending);
        FileModel::sort_items(items, SortCriteria::DateModified, SortDirection::Descending);
        FileModel::sort_items(items, SortCriteria::Kind, SortDirection::Descending);
        QCOMPARE(items.size(), size_t{40});
    }

    void loadDirectoryDoesNotCreateMissingDir() {
        const QString startDir = m_tmp.path() + QStringLiteral("/start");
        const QString missingDir = m_tmp.path() + QStringLiteral("/does_not_exist_phantom");
        QVERIFY(QDir().mkpath(startDir));
        FilesBridge bridge(startDir);
        bridge.cd(missingDir);
        QVERIFY(!QDir(missingDir).exists());
        QVERIFY(bridge.operationError().contains(QStringLiteral("does not exist")));
    }

    void openWithAppRejectsInjectionAndUnverifiedExec() {
        const QString work = m_tmp.path() + QStringLiteral("/ow");
        QVERIFY(QDir().mkpath(work));
        const QString sample = work + QStringLiteral("/a.txt");
        QFile f(sample);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
        f.close();

        FilesBridge bridge(work);
        QVERIFY(!bridge.openWithApp(sample, QStringLiteral("/bin/true"),
                                    QStringLiteral("bad.desktop\n[Default Applications]\nfoo=bar"), true));
        QVERIFY(!bridge.openWithApp(sample, QStringLiteral("/bin/true"),
                                    QStringLiteral("bad;evil.desktop"), true));
        QVERIFY(!bridge.openWithApp(sample, QStringLiteral("/bin/true"),
                                    QStringLiteral("../evil.desktop"), true));

        const QByteArray savedNoLaunch = qgetenv("TINEXUS_NO_DETACHED_LAUNCH");
        qunsetenv("TINEXUS_NO_DETACHED_LAUNCH");
        QVERIFY(!bridge.openWithApp(sample, QStringLiteral("/bin/sh -c id"), QString(), false));
        QVERIFY(!bridge.openWithApp(sample, QStringLiteral("/bin/sh -c id"),
                                    QStringLiteral("nonexistent-app-xyz.desktop"), false));
        qputenv("TINEXUS_NO_DETACHED_LAUNCH", savedNoLaunch);
    }

    void setPermissionsRefusesSymlink() {
        const QString work = m_tmp.path() + QStringLiteral("/perm");
        QVERIFY(QDir().mkpath(work));
        const QString target = work + QStringLiteral("/real.txt");
        const QString link = work + QStringLiteral("/link.txt");
        QFile f(target);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("secret");
        f.close();
        QCOMPARE(::chmod(target.toUtf8().constData(), 0600), 0);
        QCOMPARE(::symlink(target.toUtf8().constData(), link.toUtf8().constData()), 0);

        FilesBridge bridge(work);
        QVERIFY(!bridge.setPermissions(link, true, true, true, true, true, true, true, true, true));
        struct stat st{};
        QCOMPARE(::lstat(target.toUtf8().constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, mode_t{0600});
    }

    void trashHandlesTrailingSlashAndRejectsDotDotRestore() {
        const QString folder = m_tmp.path() + QStringLiteral("/MyFolder");
        QVERIFY(QDir().mkpath(folder));
        std::filesystem::path trashed;
        QVERIFY(TrashManager::instance().move_to_trash(
            std::filesystem::path(folder.toStdString() + "/"), &trashed));
        QCOMPARE(QString::fromStdString(trashed.filename().string()), QStringLiteral("MyFolder"));

        // Inject malicious .trashinfo with ".." segment
        const QString infoPath = m_xdgData + QStringLiteral("/Trash/info/escape.trashinfo");
        const QString filesPath = m_xdgData + QStringLiteral("/Trash/files/escape");
        QVERIFY(QDir().mkpath(m_xdgData + QStringLiteral("/Trash/info")));
        QVERIFY(QDir().mkpath(m_xdgData + QStringLiteral("/Trash/files")));
        {
            QFile pf(filesPath);
            QVERIFY(pf.open(QIODevice::WriteOnly));
            pf.write("x");
        }
        {
            QFile inf(infoPath);
            QVERIFY(inf.open(QIODevice::WriteOnly));
            inf.write("[Trash Info]\nPath=/tmp/a/../b/escape\nDeletionDate=2026-12-30T10:00:00\n");
        }
        QVERIFY(!TrashManager::instance().restore_from_trash("escape"));
        QVERIFY(QFile::exists(filesPath));
    }

    void innerTypeMismatchReplaceRollsBackOnAbort() {
        const QString srcRoot = m_tmp.path() + QStringLiteral("/tm_src");
        const QString dstRoot = m_tmp.path() + QStringLiteral("/tm_dst");
        QVERIFY(QDir().mkpath(srcRoot + QStringLiteral("/pkg/sub")));
        QVERIFY(QDir().mkpath(dstRoot + QStringLiteral("/pkg")));
        {
            std::ofstream ofs((srcRoot + QStringLiteral("/pkg/sub/data.txt")).toStdString());
            ofs << "new-dir-content";
        }
        {
            std::ofstream ofs((srcRoot + QStringLiteral("/pkg/z_abort.txt")).toStdString());
            ofs << "new-abort";
        }
        {
            std::ofstream ofs((dstRoot + QStringLiteral("/pkg/z_abort.txt")).toStdString());
            ofs << "old-abort";
        }
        const QString existingFile = dstRoot + QStringLiteral("/pkg/sub");
        {
            std::ofstream ofs(existingFile.toStdString());
            ofs << "precious-original";
        }
        // Make a child file inside srcRoot/pkg/sub unreadable (when non-root) so copy fails
        // AFTER sub is staged aside; rollback_inner_backups() must restore precious-original.
        const QString unreadableChild = srcRoot + QStringLiteral("/pkg/sub/data.txt");
        QCOMPARE(::chmod(unreadableChild.toUtf8().constData(), 0000), 0);

        bool seenTypeMismatch = false;
        auto cb = [&](const ConflictInfo& info, std::stop_token) -> ConflictResolution {
            if (info.is_type_mismatch) {
                seenTypeMismatch = true;
                return ConflictResolution::Replace;
            }
            return seenTypeMismatch ? ConflictResolution::Abort : ConflictResolution::Skip;
        };
        std::stop_source ss;
        auto res = FileOperations::copy_path_streaming(
            srcRoot.toStdString() + "/pkg", dstRoot.toStdString(), ss.get_token(),
            nullptr, cb);
        ::chmod(unreadableChild.toUtf8().constData(), 0644);
        QVERIFY(seenTypeMismatch);
        QVERIFY(!res.success);
        QFile orig(existingFile);
        QVERIFY(orig.open(QIODevice::ReadOnly));
        QCOMPARE(orig.readAll(), QByteArray("precious-original"));
    }

    void concurrentConflictsAreIsolatedPerOperation() {
        const QString s1 = m_tmp.path() + QStringLiteral("/cc_s1");
        const QString s2 = m_tmp.path() + QStringLiteral("/cc_s2");
        const QString d1 = m_tmp.path() + QStringLiteral("/cc_d1");
        const QString d2 = m_tmp.path() + QStringLiteral("/cc_d2");
        for (const QString& d : {s1, s2, d1, d2}) QVERIFY(QDir().mkpath(d));

        auto writeText = [](const QString& p, const QByteArray& content) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(content);
        };
        writeText(s1 + QStringLiteral("/one.txt"), "NEW1");
        writeText(d1 + QStringLiteral("/one.txt"), "OLD1");
        writeText(s2 + QStringLiteral("/two.txt"), "NEW2");
        writeText(d2 + QStringLiteral("/two.txt"), "OLD2");

        FilesBridge bridge(d1);
        bridge.copyItem(s1 + QStringLiteral("/one.txt"));
        QVERIFY(bridge.pasteItem(d1));
        QSignalSpy spy1(&bridge, &FilesBridge::conflictDialogVisibleChanged);
        if (!bridge.conflictDialogVisible()) QVERIFY(spy1.wait(3000));
        QVERIFY(bridge.conflictDialogVisible());
        const int op1Id = bridge.conflictDetails().value(QStringLiteral("opId")).toInt();
        QVERIFY(op1Id > 0);
        QCOMPARE(bridge.conflictDetails().value(QStringLiteral("fileName")).toString(), QStringLiteral("one.txt"));

        // Start a second conflicting op while op1 is waiting in dialog.
        bridge.copyItem(s2 + QStringLiteral("/two.txt"));
        QVERIFY(bridge.pasteItem(d2));
        QTRY_COMPARE_WITH_TIMEOUT(bridge.activeOperations().size() >= 0, true, 500);
        QTest::qWait(150);

        // Cancel only op1 — op2 must remain queued and prompt for two.txt!
        bridge.cancelOperation(op1Id);
        QTRY_VERIFY_WITH_TIMEOUT(bridge.conflictDialogVisible(), 3000);
        QCOMPARE(bridge.conflictDetails().value(QStringLiteral("fileName")).toString(), QStringLiteral("two.txt"));
        bridge.resolveConflict(static_cast<int>(ConflictResolution::Replace), false);

        QTRY_VERIFY_WITH_TIMEOUT(!bridge.isOperating(), 3000);
        QFile f1(d1 + QStringLiteral("/one.txt"));
        QVERIFY(f1.open(QIODevice::ReadOnly));
        QCOMPARE(f1.readAll(), QByteArray("OLD1"));
        QFile f2(d2 + QStringLiteral("/two.txt"));
        QVERIFY(f2.open(QIODevice::ReadOnly));
        QCOMPARE(f2.readAll(), QByteArray("NEW2"));
    }

    void duplicateBrokenSymlinkWorks() {
        const QString work = m_tmp.path() + QStringLiteral("/dup_sym");
        QVERIFY(QDir().mkpath(work));
        const QString link = work + QStringLiteral("/broken_link");
        QCOMPARE(::symlink("/nonexistent/target/abc", link.toUtf8().constData()), 0);
        FilesBridge bridge(work);
        QVERIFY(bridge.duplicateItem(link));
        const QString dup = work + QStringLiteral("/broken_link copy");
        QVERIFY(QFileInfo(dup).isSymLink());
    }

    void renameAndCreateFolderNoOverwrite() {
        const QString work = m_tmp.path() + QStringLiteral("/rn");
        QVERIFY(QDir().mkpath(work));
        QVERIFY(FileOperations::create_folder(work.toStdString(), "Dir").success);
        const auto second = FileOperations::create_folder(work.toStdString(), "Dir");
        QVERIFY(second.success);
        QVERIFY(second.resulting_path.filename() != "Dir");

        const QString a = work + QStringLiteral("/a.txt");
        const QString b = work + QStringLiteral("/b.txt");
        { QFile f(a); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("A"); }
        { QFile f(b); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("B"); }
        QVERIFY(!FileOperations::rename_path(a.toStdString(), "b.txt").success);
        QFile fb(b);
        QVERIFY(fb.open(QIODevice::ReadOnly));
        QCOMPARE(fb.readAll(), QByteArray("B"));
    }

    void thumbnailProviderRejectsFifo() {
        const QString work = m_tmp.path() + QStringLiteral("/fifo_test");
        QVERIFY(QDir().mkpath(work));
        const QString fifoPath = work + QStringLiteral("/pipe.png");
        QCOMPARE(::mkfifo(fifoPath.toUtf8().constData(), 0600), 0);

        FileThumbnailProvider prov;
        std::unique_ptr<QQuickImageResponse> resp(
            prov.requestImageResponse(QString::fromUtf8(QUrl::toPercentEncoding(fifoPath)), QSize(64, 64)));
        QSignalSpy spy(resp.get(), &QQuickImageResponse::finished);
        QVERIFY(spy.wait(1000));
        QVERIFY(resp->textureFactory() == nullptr);
    }

    void batch2MediumFixes() {
        const QString work = m_tmp.path() + QStringLiteral("/b2");
        QVERIFY(QDir().mkpath(work + QStringLiteral("/d1")));
        QVERIFY(QDir().mkpath(work + QStringLiteral("/d2")));

        // 1. FileModel detects symlinks via symlink_status
        const QString realF = work + QStringLiteral("/d1/real.txt");
        const QString symF = work + QStringLiteral("/d1/sym.txt");
        { QFile f(realF); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("ok"); }
        QCOMPARE(::symlink(realF.toUtf8().constData(), symF.toUtf8().constData()), 0);
        const FileItem item = FileModel::stat_file(symF.toStdString());
        QCOMPARE(item.type, FileType::Symlink);

        // 2. FileClipboard keeps failed cut entries
        FileClipboard::instance().cut_single(std::filesystem::path((work + QStringLiteral("/missing_cut.txt")).toStdString()));
        const auto res = FileClipboard::instance().paste_into(work.toStdString());
        QVERIFY(!res.empty() && !res.front().success);
        QVERIFY(FileClipboard::instance().has_items());
        FileClipboard::instance().clear();

        // 3. compressToZip rejects cross-directory selection instead of silently dropping
        const QString otherF = work + QStringLiteral("/d2/other.txt");
        { QFile f(otherF); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
        FilesBridge bridge(work);
        QSignalSpy opSpy(&bridge, &FilesBridge::operationCompleted);
        QVERIFY(!bridge.compressToZip({realF, otherF}));
        QCOMPARE(opSpy.count(), 1);
        QVERIFY(!opSpy.takeFirst().at(0).toBool());

        // 4. Trash/files and Trash/info permissions enforced to 0700
        struct stat tst{};
        const QString trashFiles = m_xdgData + QStringLiteral("/Trash/files");
        const QString trashInfo = m_xdgData + QStringLiteral("/Trash/info");
        QCOMPARE(::lstat(trashFiles.toUtf8().constData(), &tst), 0);
        QCOMPARE(tst.st_mode & 0777, mode_t{0700});
        QCOMPARE(::lstat(trashInfo.toUtf8().constData(), &tst), 0);
        QCOMPARE(tst.st_mode & 0777, mode_t{0700});
    }
};

QTEST_MAIN(TestFilesSafetyBatch1)
#include "test_files_safety_batch1.moc"
