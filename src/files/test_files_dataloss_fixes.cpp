// SPDX-License-Identifier: GPL-2.0-or-later
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include "files/file_operations.hpp"
#include "files/trash_manager.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QtTest>

#include <atomic>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stop_token>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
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

bool areDifferentDevices(const fs::path& a, const fs::path& b) {
    struct stat sa{};
    struct stat sb{};
    if (::stat(a.c_str(), &sa) != 0) return false;
    if (::stat(b.c_str(), &sb) != 0) return false;
    return sa.st_dev != sb.st_dev;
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

struct ScopedTempDir {
    fs::path path;
    explicit ScopedTempDir(const fs::path& base, const char* prefix) {
        std::string tmpl = (base / (std::string(prefix) + "XXXXXX")).string();
        if (::mkdtemp(tmpl.data()) != nullptr) {
            path = tmpl;
        }
    }
    ~ScopedTempDir() {
        if (!path.empty()) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
};

bool hasExe(const char* name) {
    return !QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty();
}

} // namespace

class FilesDataLossFixesTest : public QObject {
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
        qputenv("XDG_STATE_HOME", (home + QStringLiteral("/.local/state")).toUtf8());
        qputenv("TINEXUS_FILE_ICONS_DIR", QByteArrayLiteral(TINEXUS_FILE_ICONS_DIR));
        QDir().mkpath(home + QStringLiteral("/.local/share"));
        QDir().mkpath(home + QStringLiteral("/.config"));
        QDir().mkpath(home + QStringLiteral("/.local/state"));
        QDir().mkpath(home + QStringLiteral("/Desktop"));
    }

    void testC1_CrossFsMoveUnreadableAndSymlinks() {
        const fs::path altRoot("/var/tmp");
        if (!fs::is_directory(altRoot) || !areDifferentDevices(fs::path("/tmp"), altRoot)) {
            QSKIP("No distinct second filesystem available between /tmp and /var/tmp");
        }

        ScopedTempDir srcBase("/tmp", "tx-c1-src-");
        ScopedTempDir dstBase(altRoot, "tx-c1-dst-");
        QVERIFY(!srcBase.path.empty() && !dstBase.path.empty());

        const fs::path srcDir = srcBase.path / "bundle";
        const fs::path goodFile = srcDir / "good.txt";
        const fs::path badFile = srcDir / "unreadable.txt";
        const fs::path validLink = srcDir / "link_ok";
        const fs::path brokenLink = srcDir / "link_broken";
        const fs::path cycleLink = srcDir / "link_cycle";

        writeBytes(goodFile, "hello-good");
        writeBytes(badFile, "secret-must-survive");
        fs::create_symlink("good.txt", validLink);
        fs::create_symlink("does_not_exist.txt", brokenLink);
        fs::create_symlink(".", cycleLink);

        if (::geteuid() != 0) {
            fs::permissions(badFile, fs::perms::none);
            ScopedPermRestore restore{badFile, fs::perms::owner_read | fs::perms::owner_write};

            auto res = FileOperations::move_path(srcDir, dstBase.path);
            QVERIFY2(!res.success, "Cross-fs move with unreadable file must fail");
            QVERIFY2(fs::exists(srcDir), "Source directory must stay intact on failure");
            QVERIFY2(fs::exists(badFile), "Unreadable source file must stay intact");

            std::error_code ec;
            fs::permissions(badFile, fs::perms::owner_read | fs::perms::owner_write, ec);
            QCOMPARE(QByteArray::fromStdString(readBytes(badFile)), QByteArray("secret-must-survive"));
        }

        // Now with all files readable, symlinks (valid, broken, circular) must all be preserved!
        ScopedTempDir dstOk(altRoot, "tx-c1-ok-");
        QVERIFY(!dstOk.path.empty());
        auto okRes = FileOperations::move_path(srcDir, dstOk.path);
        QVERIFY2(okRes.success, okRes.error_message.c_str());
        QVERIFY(!fs::exists(srcDir));

        const fs::path movedDir = dstOk.path / "bundle";
        QVERIFY(fs::symlink_status(movedDir / "link_ok").type() == fs::file_type::symlink);
        QCOMPARE(QString::fromStdString(fs::read_symlink(movedDir / "link_ok").string()), QStringLiteral("good.txt"));
        QVERIFY(fs::symlink_status(movedDir / "link_broken").type() == fs::file_type::symlink);
        QCOMPARE(QString::fromStdString(fs::read_symlink(movedDir / "link_broken").string()), QStringLiteral("does_not_exist.txt"));
        QVERIFY(fs::symlink_status(movedDir / "link_cycle").type() == fs::file_type::symlink);
        QCOMPARE(QString::fromStdString(fs::read_symlink(movedDir / "link_cycle").string()), QStringLiteral("."));
        QCOMPARE(QByteArray::fromStdString(readBytes(movedDir / "good.txt")), QByteArray("hello-good"));
    }

    void testC2_CancelDuringMergeAndNewDir() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());

        const fs::path srcDir = root / "src" / "shared";
        const fs::path dstParent = root / "dst";
        const fs::path existingDir = dstParent / "shared";
        const fs::path precious = existingDir / "existing_precious.txt";

        writeBytes(srcDir / "a.bin", std::string(128 * 1024, 'A'));
        writeBytes(srcDir / "b.bin", std::string(128 * 1024, 'B'));
        writeBytes(precious, "keep-me-forever");

        std::stop_source stopMerge;
        auto mergeRes = FileOperations::copy_path_streaming(
            srcDir, dstParent, stopMerge.get_token(),
            [&](const CopyProgress&) { stopMerge.request_stop(); });
        QVERIFY(!mergeRes.success);
        QVERIFY2(fs::is_directory(existingDir), "Pre-existing destination folder must never be deleted on cancel");
        QVERIFY2(fs::exists(precious), "Pre-existing file inside merged folder must never be deleted on cancel");
        QCOMPARE(QByteArray::fromStdString(readBytes(precious)), QByteArray("keep-me-forever"));

        // Cancel copying into a brand-new folder must clean it up.
        const fs::path freshParent = root / "fresh_dst";
        fs::create_directories(freshParent);
        std::stop_source stopFresh;
        auto freshRes = FileOperations::copy_path_streaming(
            srcDir, freshParent, stopFresh.get_token(),
            [&](const CopyProgress&) { stopFresh.request_stop(); });
        QVERIFY(!freshRes.success);
        QVERIFY2(!fs::exists(freshParent / "shared"), "Newly created folder should be cleaned up on cancel");
    }

    void testC3_ReplaceAndKeepBothPreserveData() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());

        // 3a. Self-copy Replace must never truncate source
        const fs::path selfFile = root / "self.txt";
        writeBytes(selfFile, "original-self-content");
        auto selfRes = FileOperations::copy_path_streaming(
            selfFile, root, {}, nullptr,
            [](const ConflictInfo&, std::stop_token) { return ConflictResolution::Replace; });
        QVERIFY(selfRes.success);
        QCOMPARE(QByteArray::fromStdString(readBytes(selfFile)), QByteArray("original-self-content"));

        if (::geteuid() != 0) {
            // 3b. Copy Replace dir over existing dir with unreadable source file keeps old dest intact
            const fs::path srcBadDir = root / "src_bad" / "proj";
            const fs::path dstKeepParent = root / "dst_keep";
            const fs::path oldKeepFile = dstKeepParent / "proj" / "old.txt";
            writeBytes(srcBadDir / "bad.txt", "x");
            writeBytes(oldKeepFile, "old-dir-data");
            fs::permissions(srcBadDir / "bad.txt", fs::perms::none);
            ScopedPermRestore restore1{srcBadDir / "bad.txt", fs::perms::owner_read | fs::perms::owner_write};

            auto dirRepRes = FileOperations::copy_path_streaming(
                srcBadDir, dstKeepParent, {}, nullptr,
                [](const ConflictInfo&, std::stop_token) { return ConflictResolution::Replace; });
            QVERIFY(!dirRepRes.success);
            QCOMPARE(QByteArray::fromStdString(readBytes(oldKeepFile)), QByteArray("old-dir-data"));

            // 3c. File-over-dir type-mismatch Replace with unreadable source keeps old dest dir intact
            const fs::path srcBadFile = root / "src_tm" / "item";
            const fs::path dstTmParent = root / "dst_tm";
            writeBytes(srcBadFile, "new-file");
            writeBytes(dstTmParent / "item" / "keep.txt", "keep-old-dir");
            fs::permissions(srcBadFile, fs::perms::none);
            ScopedPermRestore restore2{srcBadFile, fs::perms::owner_read | fs::perms::owner_write};

            auto tmRes = FileOperations::copy_path_streaming(
                srcBadFile, dstTmParent, {}, nullptr,
                [](const ConflictInfo&, std::stop_token) { return ConflictResolution::Replace; });
            QVERIFY(!tmRes.success);
            QCOMPARE(QByteArray::fromStdString(readBytes(dstTmParent / "item" / "keep.txt")), QByteArray("keep-old-dir"));
        }

        // 3d. Cross-fs EXDEV KeepBoth must prompt only once and Replace with unreadable src keeps old dest
        const fs::path altRoot("/var/tmp");
        if (fs::is_directory(altRoot) && areDifferentDevices(fs::path("/tmp"), altRoot)) {
            ScopedTempDir srcBase("/tmp", "tx-c3-src-");
            ScopedTempDir dstBase(altRoot, "tx-c3-dst-");
            const fs::path srcKb = srcBase.path / "note.txt";
            const fs::path dstKb = dstBase.path / "note.txt";
            writeBytes(srcKb, "from-src");
            writeBytes(dstKb, "from-dst");

            int promptCount = 0;
            auto kbRes = FileOperations::move_path(
                srcKb, dstBase.path, {}, nullptr,
                [&](const ConflictInfo&, std::stop_token) {
                    ++promptCount;
                    return ConflictResolution::KeepBoth;
                });
            QVERIFY(kbRes.success);
            QCOMPARE(promptCount, 1);
            QVERIFY(!fs::exists(srcKb));
            QCOMPARE(QByteArray::fromStdString(readBytes(dstKb)), QByteArray("from-dst"));
            QVERIFY(fs::exists(kbRes.resulting_path));
            QCOMPARE(QByteArray::fromStdString(readBytes(kbRes.resulting_path)), QByteArray("from-src"));

            if (::geteuid() != 0) {
                const fs::path srcUnr = srcBase.path / "rep.txt";
                const fs::path dstOld = dstBase.path / "rep.txt";
                writeBytes(srcUnr, "unreadable-src");
                writeBytes(dstOld, "keep-old-dest");
                fs::permissions(srcUnr, fs::perms::none);
                ScopedPermRestore restore3{srcUnr, fs::perms::owner_read | fs::perms::owner_write};

                auto exdevRep = FileOperations::move_path(
                    srcUnr, dstBase.path, {}, nullptr,
                    [](const ConflictInfo&, std::stop_token) { return ConflictResolution::Replace; });
                QVERIFY(!exdevRep.success);
                QCOMPARE(QByteArray::fromStdString(readBytes(dstOld)), QByteArray("keep-old-dest"));
                QVERIFY(fs::exists(srcUnr));
            }
        }
    }

    void testC4_PasteCycleRejected() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString base = tmp.path();
        const QString parent = base + QStringLiteral("/parent");
        const QString child = parent + QStringLiteral("/child");
        QDir().mkpath(child);

        FilesBridge bridge(base);
        bridge.selectItem(parent);
        bridge.cutSelected();

        QVERIFY2(!bridge.pasteItem(parent), "Cutting a folder into itself must fail");
        QVERIFY(!bridge.isOperating());
        QVERIFY(!bridge.operationError().isEmpty());

        bridge.selectItem(parent);
        bridge.copySelected();
        QVERIFY2(!bridge.pasteItem(child), "Copying a folder into its own subfolder must fail");
        QVERIFY(!bridge.isOperating());
    }

    void testC5_ApplyToAllResetAndTypeMismatchGuard() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path srcDir = root / "src";
        const fs::path dstDir = root / "dst";
        writeBytes(srcDir / "item", "file-payload");
        writeBytes(dstDir / "item" / "inside.txt", "precious-folder-content");

        FilesBridge bridge(QString::fromStdString(dstDir.string()));

        QSignalSpy applySpy(&bridge, &FilesBridge::applyToAllChanged);
        bridge.setApplyToAll(true);
        QVERIFY(bridge.applyToAll());
        QCOMPARE(applySpy.count(), 1);

        // Start a real conflict via pasteItem (with ReplaceAll pre-set as defense-in-depth).
        bridge.selectItem(QString::fromStdString((srcDir / "item").string()));
        bridge.copySelected();
        bridge.setBatchConflictPolicy(static_cast<int>(BatchConflictPolicy::ReplaceAll));
        bridge.setApplyToAll(true);
        QVERIFY(bridge.pasteItem(QString::fromStdString(dstDir.string())));

        // Starting the transfer must reset applyToAll and emit applyToAllChanged.
        QVERIFY(!bridge.applyToAll());
        QVERIFY(applySpy.count() >= 2);

        // Even after setting ReplaceAll explicitly on the live worker, type-mismatch must still prompt.
        bridge.setBatchConflictPolicy(static_cast<int>(BatchConflictPolicy::ReplaceAll));
        QEventLoop waitDialog;
        QTimer guard;
        guard.setSingleShot(true);
        QObject::connect(&bridge, &FilesBridge::conflictDialogVisibleChanged, &waitDialog, [&]() {
            if (bridge.conflictDialogVisible()) waitDialog.quit();
        });
        QObject::connect(&guard, &QTimer::timeout, &waitDialog, &QEventLoop::quit);
        guard.start(5000);
        if (!bridge.conflictDialogVisible()) waitDialog.exec();

        QVERIFY2(bridge.conflictDialogVisible(), "ReplaceAll must never bypass a file-vs-dir type-mismatch prompt");
        QVERIFY(bridge.conflictDetails().value(QStringLiteral("isTypeMismatch")).toBool());

        // Resolving with applyToAll=true on a type mismatch must NOT turn on ReplaceAll; choose Skip.
        bridge.setApplyToAll(true);
        bridge.resolveConflict(static_cast<int>(ConflictResolution::Skip), true);
        QVERIFY(!bridge.applyToAll());
        QVERIFY(waitForOpDone(bridge));
        QCOMPARE(QByteArray::fromStdString(readBytes(dstDir / "item" / "inside.txt")), QByteArray("precious-folder-content"));
    }

    void testC6_DeletePathsPermanentlySnapshot() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path a = root / "a.txt";
        const fs::path b = root / "b.txt";
        const fs::path c = root / "c.txt";
        writeBytes(a, "A");
        writeBytes(b, "B");
        writeBytes(c, "C");

        FilesBridge bridge(QString::fromStdString(root.string()));
        bridge.selectItem(QString::fromStdString(c.string()));

        const QStringList snapshot{
            QString::fromStdString(a.string()),
            QString::fromStdString(b.string())
        };
        QVERIFY(!bridge.deletePathsPermanently(snapshot, false));
        QVERIFY(fs::exists(a) && fs::exists(b) && fs::exists(c));

        QVERIFY(bridge.deletePathsPermanently(snapshot, true));
        QVERIFY(!fs::exists(a));
        QVERIFY(!fs::exists(b));
        QVERIFY2(fs::exists(c), "Unrelated selected item must NOT be deleted when deleting snapshot paths");
    }

    void testC7_CompressToZipOptionInjection() {
        if (!hasExe("zip") && !hasExe("7z") && !hasExe("7zz")) {
            QSKIP("Neither zip nor 7z installed in test environment");
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path dashFile = root / "-m";
        const fs::path victim = root / "victim.txt";
        writeBytes(dashFile, "dash-content");
        writeBytes(victim, "victim-must-survive");

        FilesBridge bridge(QString::fromStdString(root.string()));
        QVERIFY(bridge.compressToZip({
            QString::fromStdString(dashFile.string()),
            QString::fromStdString(victim.string())
        }));
        QVERIFY(waitForOpDone(bridge, 10000));
        QVERIFY2(fs::exists(dashFile), "File named '-m' must survive compression");
        QVERIFY2(fs::exists(victim), "Sibling file 'victim.txt' must never be deleted by '-m'");
    }

    void testH2_TrashEncodingNameMaxAndBrokenSymlinks() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path trashDir = TrashManager::instance().get_trash_dir();
        QVERIFY(!trashDir.empty());

        // 1. 252-byte filename (NAME_MAX - 3; appending ".trashinfo" would overflow 255!)
        const std::string longName(248, 'x');
        const fs::path longPath = root / (longName + ".txt");
        writeBytes(longPath, "long-data");
        fs::path longTrashed;
        QVERIFY2(TrashManager::instance().move_to_trash(longPath, &longTrashed), "252-byte file must trash without ENAMETOOLONG");
        QVERIFY(!fs::exists(longPath));
        QVERIFY(longTrashed.filename().string().size() <= 245);
        QVERIFY(TrashManager::instance().restore_from_trash(longTrashed.filename().string()));

        // 2. Newline & percent in filename round-trip cleanly via RFC 3986 encoding
        const fs::path specialPath = root / "line1\nline2 100%.txt";
        writeBytes(specialPath, "special-data");
        fs::path specialTrashed;
        QVERIFY(TrashManager::instance().move_to_trash(specialPath, &specialTrashed));
        const std::string infoText = readBytes(trashDir / "info" / (specialTrashed.filename().string() + ".trashinfo"));
        QVERIFY(infoText.find("%0A") != std::string::npos);
        QVERIFY(infoText.find("%20") != std::string::npos);
        QVERIFY(infoText.find("%25") != std::string::npos);
        QVERIFY(TrashManager::instance().restore_from_trash(specialTrashed.filename().string()));
        QCOMPARE(QByteArray::fromStdString(readBytes(specialPath)), QByteArray("special-data"));

        // 3. Broken symlink trashes, collides safely without overwriting, and restores
        const fs::path b1 = root / "dir1" / "broken";
        const fs::path b2 = root / "dir2" / "broken";
        fs::create_directories(b1.parent_path());
        fs::create_directories(b2.parent_path());
        fs::create_symlink("missing_1", b1);
        fs::create_symlink("missing_2", b2);

        fs::path bt1, bt2;
        QVERIFY(TrashManager::instance().move_to_trash(b1, &bt1));
        QVERIFY(TrashManager::instance().move_to_trash(b2, &bt2));
        QVERIFY(bt1 != bt2);
        QVERIFY(fs::symlink_status(bt1).type() == fs::file_type::symlink);
        QVERIFY(fs::symlink_status(bt2).type() == fs::file_type::symlink);
        QVERIFY(TrashManager::instance().restore_from_trash(bt1.filename().string()));
        QVERIFY(fs::symlink_status(b1).type() == fs::file_type::symlink);
        QCOMPARE(QString::fromStdString(fs::read_symlink(b1).string()), QStringLiteral("missing_1"));
        QVERIFY(TrashManager::instance().restore_from_trash(bt2.filename().string()));
        QCOMPARE(QString::fromStdString(fs::read_symlink(b2).string()), QStringLiteral("missing_2"));

        // 4. Reject invalid trash item names
        QVERIFY(!TrashManager::instance().restore_from_trash(""));
        QVERIFY(!TrashManager::instance().restore_from_trash("."));
        QVERIFY(!TrashManager::instance().restore_from_trash(".."));
        QVERIFY(!TrashManager::instance().restore_from_trash("a/b"));

        // 5. No .lock sidecars polluting Trash/info/
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(trashDir / "info", ec)) {
            QVERIFY2(entry.path().extension() != ".lock", "Trash/info must not accumulate .lock files");
        }
    }

    void testH3_DiskFullRlimitLeavesDestIntact() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path src = root / "big.bin";
        const fs::path dstNewDir = root / "new_out";
        const fs::path dstRepDir = root / "rep_out";
        writeBytes(src, std::string(64 * 1024, 'Z'));
        fs::create_directories(dstNewDir);
        writeBytes(dstRepDir / "big.bin", "existing-small-keep");

        const pid_t pid = ::fork();
        QVERIFY(pid >= 0);
        if (pid == 0) {
            std::signal(SIGXFSZ, SIG_IGN);
            struct rlimit rl{};
            rl.rlim_cur = 4096;
            rl.rlim_max = 4096;
            if (::setrlimit(RLIMIT_FSIZE, &rl) != 0) _exit(10);

            auto r1 = FileOperations::copy_path_streaming(src, dstNewDir);
            if (r1.success || fs::exists(dstNewDir / "big.bin")) _exit(11);

            auto r2 = FileOperations::copy_path_streaming(
                src, dstRepDir, {}, nullptr,
                [](const ConflictInfo&, std::stop_token) { return ConflictResolution::Replace; });
            if (r2.success) _exit(12);
            if (readBytes(dstRepDir / "big.bin") != "existing-small-keep") _exit(13);

            // Ensure no stray temp files remain
            for (const auto& e : fs::directory_iterator(dstNewDir)) {
                (void)e;
                _exit(14);
            }
            _exit(0);
        }
        int status = 0;
        QCOMPARE(::waitpid(pid, &status, 0), pid);
        QVERIFY2(WIFEXITED(status), "RLIMIT_FSIZE child exited abnormally");
        QCOMPARE(WEXITSTATUS(status), 0);
    }

    void testH4_DeleteInsideTrashedSubfolderKeepsTopInfo() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path topFile = root / "foo.txt";
        const fs::path subDir = root / "sub";
        writeBytes(topFile, "top");
        writeBytes(subDir / "foo.txt", "nested");

        fs::path topTrashed, subTrashed;
        QVERIFY(TrashManager::instance().move_to_trash(topFile, &topTrashed));
        QVERIFY(TrashManager::instance().move_to_trash(subDir, &subTrashed));

        const fs::path topInfo = TrashManager::instance().get_trash_dir() / "info" /
                                 (topTrashed.filename().string() + ".trashinfo");
        QVERIFY(fs::exists(topInfo));

        FilesBridge bridge(QString::fromStdString(subTrashed.string()));
        QVERIFY(bridge.deleteItem(QString::fromStdString((subTrashed / "foo.txt").string()), true));
        QVERIFY2(fs::exists(topInfo), "Deleting foo.txt inside a trashed subfolder must NOT delete top-level foo.txt.trashinfo");

        // Also test batch deletePathsPermanently from inside a trashed subfolder
        writeBytes(subTrashed / "foo.txt", "nested2");
        QVERIFY(bridge.deletePathsPermanently({QString::fromStdString((subTrashed / "foo.txt").string())}, true));
        QVERIFY2(fs::exists(topInfo), "deletePathsPermanently inside a trashed subfolder must NOT delete top-level foo.txt.trashinfo");

        // Cleanup our trashed entries
        bridge.navigateToPath(QString::fromStdString((TrashManager::instance().get_trash_dir() / "files").string()));
        QVERIFY(bridge.deleteItem(QString::fromStdString(topTrashed.string()), true));
        QVERIFY(!fs::exists(topInfo));
        QVERIFY(bridge.deleteItem(QString::fromStdString(subTrashed.string()), true));
    }

    void testH18_BrokenSymlinkVisibleDetailsAndRename() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        const fs::path link = root / "dangling_link";
        fs::create_symlink("nowhere.txt", link);

        FilesBridge bridge;
        const QVariantList contents = bridge.getFolderContents(QString::fromStdString(root.string()));
        QCOMPARE(contents.size(), 1);
        QCOMPARE(contents.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("dangling_link"));

        const QVariantMap details = bridge.getFileDetails(QString::fromStdString(link.string()));
        QVERIFY(details.value(QStringLiteral("isSymLink")).toBool());
        QCOMPARE(details.value(QStringLiteral("name")).toString(), QStringLiteral("dangling_link"));

        QVERIFY(bridge.renameItem(QString::fromStdString(link.string()), QStringLiteral("dangling_renamed")));
        QVERIFY(fs::symlink_status(root / "dangling_renamed").type() == fs::file_type::symlink);
    }

    void testH1_FilesTabBarVisibilityLatch() {
        FilesBridge bridge;
        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(TINEXUS_COMMON_QML_DIR));
        engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
        engine.addImageProvider(QStringLiteral("fileicon"), new FileIconProvider());
        engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
        engine.load(QUrl::fromLocalFile(QStringLiteral(TINEXUS_FILES_QML_MAIN)));
        QVERIFY2(!engine.rootObjects().isEmpty(), "Failed to load FilesWindow.qml");

        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        win->show();
        QTest::qWait(100);

        QQuickItem* tabBanner = nullptr;
        for (auto* item : win->findChildren<QQuickItem*>()) {
            if (item->property("objectName").toString().isEmpty() &&
                item->metaObject()->className() &&
                QString::fromLatin1(item->metaObject()->className()).startsWith(QStringLiteral("FilesTabBar"))) {
                tabBanner = item;
                break;
            }
        }
        QVERIFY2(tabBanner != nullptr, "Could not locate FilesTabBar instance");
        QCOMPARE(tabBanner->isVisible(), false);
        QCOMPARE(tabBanner->height(), 0.0);

        bridge.createTab();
        QTest::qWait(80);
        QVERIFY2(tabBanner->isVisible(), "FilesTabBar stayed latched invisible after createTab()");
        QVERIFY2(tabBanner->height() >= 32.0, "FilesTabBar height did not expand for second tab");

        bridge.closeTab(1);
        QTest::qWait(80);
        QCOMPARE(tabBanner->isVisible(), false);

        // Trigger operationError and confirm banner expands again
        bridge.createNewFolder(QStringLiteral("bad/name"));
        QTest::qWait(80);
        QVERIFY2(tabBanner->isVisible(), "FilesTabBar stayed latched invisible after operationError");
        QVERIFY2(tabBanner->height() >= 30.0, "FilesTabBar height did not expand for operationError banner");

        win->close();
    }
};

QTEST_MAIN(FilesDataLossFixesTest)
#include "test_files_dataloss_fixes.moc"
