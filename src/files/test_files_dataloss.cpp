// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_dataloss.cpp — Data-Loss Safety: Data-Loss Safety Verification
//
// Verification checks (all inside isolated throwaway directory):
//   DATA-1: New File never truncates/overwrites existing file (unique suffix)
//   DATA-2: Invalid file names ("", ".", "..", "sub/name") safely rejected
//   DATA-3: Unconfirmed deleteItem / deleteSelected inside Trash is refused
//   DATA-4: Unconfirmed emptyTrash() is refused; confirmed emptyTrash(true) clears Trash
//   DATA-5: Confirmed single & batch permanent delete remove files + .trashinfo
// ============================================================================

#include "FilesBridge.hpp"
#include <files/file_operations.hpp>
#include <files/trash_manager.hpp>
#include <QtGui/QGuiApplication>
#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

namespace {

static void fail(const std::string& msg) {
    std::cerr << "\n[FAIL] " << msg << std::endl;
    std::abort();
}

static void pass(const std::string& msg) {
    std::cout << "  [PASS] " << msg << std::endl;
}

struct TempHomeGuard {
    QString dir;
    QByteArray prevHome;
    bool hadHome{false};

    TempHomeGuard() {
        char tmpl[] = "/tmp/tinexus_p05_dataloss_XXXXXX";
        char* created = ::mkdtemp(tmpl);
        if (!created) fail("mkdtemp failed");
        dir = QString::fromUtf8(created);
        hadHome = qEnvironmentVariableIsSet("HOME");
        if (hadHome) prevHome = qgetenv("HOME");
        qputenv("HOME", dir.toUtf8());
        qputenv("XDG_DATA_HOME", (dir + "/.local/share").toUtf8());
        qputenv("XDG_CONFIG_HOME", (dir + "/.config").toUtf8());
        QDir().mkpath(dir + "/work");
        QDir().mkpath(dir + "/.config/tinexus");
        QDir().mkpath(dir + "/.local/share/Trash/files");
        QDir().mkpath(dir + "/.local/share/Trash/info");
    }

    ~TempHomeGuard() {
        if (hadHome) qputenv("HOME", prevHome);
        else qunsetenv("HOME");
        QDir(dir).removeRecursively();
    }
};

static QByteArray read_all(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) fail("Cannot read file: " + path.toStdString());
    return f.readAll();
}

static void write_bytes(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) fail("Cannot write file: " + path.toStdString());
    if (f.write(data) != data.size()) fail("Short write: " + path.toStdString());
    f.close();
}

} // namespace

int main(int argc, char* argv[]) {
    TempHomeGuard guard;
    QGuiApplication app(argc, argv);

    const QString workDir = guard.dir + QStringLiteral("/work");
    const QString trashFilesDir = guard.dir + QStringLiteral("/.local/share/Trash/files");
    const QString trashInfoDir = guard.dir + QStringLiteral("/.local/share/Trash/info");

    std::cout << "\n===========================================================\n";
    std::cout << "  Tinexus Platform: Data-Loss Safety Suite        \n";
    std::cout << "===========================================================\n\n";

    // DATA-1: New File never truncates existing file
    std::cout << "[CHECK 1/5] DATA-1: createNewFile non-truncation...\n";
    const QString origPath = workDir + QStringLiteral("/Untitled.txt");
    const QByteArray sentinel("KEEP_THIS_IMPORTANT_DATA_2026");
    write_bytes(origPath, sentinel);

    tinexus::files::FilesBridge bridge(workDir);
    if (!bridge.createNewFile(QStringLiteral("Untitled.txt"))) {
        fail("DATA-1: createNewFile('Untitled.txt') returned false");
    }
    if (read_all(origPath) != sentinel) {
        fail("DATA-1: existing Untitled.txt was truncated or modified!");
    }
    const QString copy1 = workDir + QStringLiteral("/Untitled (1).txt");
    if (!QFile::exists(copy1)) {
        fail("DATA-1: expected unique sibling 'Untitled (1).txt' was not created");
    }
    if (!bridge.createNewFile(QStringLiteral("Untitled.txt")) ||
        !QFile::exists(workDir + QStringLiteral("/Untitled (2).txt"))) {
        fail("DATA-1: second collision did not create 'Untitled (2).txt'");
    }
    pass("DATA-1: createNewFile preserves existing file and creates unique siblings");

    // DATA-2: Invalid filenames rejected cleanly
    std::cout << "[CHECK 2/5] DATA-2: invalid filename rejection...\n";
    if (bridge.createNewFile(QStringLiteral("")) ||
        bridge.createNewFile(QStringLiteral(".")) ||
        bridge.createNewFile(QStringLiteral("..")) ||
        bridge.createNewFile(QStringLiteral("sub/bad.txt"))) {
        fail("DATA-2: invalid filename accepted by createNewFile");
    }
    pass("DATA-2: invalid file names rejected without filesystem side effects");

    // DATA-3: Unconfirmed permanent delete in Trash refused
    std::cout << "[CHECK 3/5] DATA-3: unconfirmed permanent delete refusal...\n";
    const QString f1 = workDir + QStringLiteral("/trash_one.txt");
    const QString f2 = workDir + QStringLiteral("/trash_two.txt");
    const QString f3 = workDir + QStringLiteral("/trash_three.txt");
    write_bytes(f1, "payload-1");
    write_bytes(f2, "payload-2");
    write_bytes(f3, "payload-3");
    if (!bridge.deleteItem(f1) || !bridge.deleteItem(f2) || !bridge.deleteItem(f3)) {
        fail("DATA-3: failed moving test files to Trash");
    }
    bridge.cd(trashFilesDir);
    if (!bridge.isInTrash()) fail("DATA-3: bridge not recognized as Trash");

    const QString t1 = trashFilesDir + QStringLiteral("/trash_one.txt");
    const QString t2 = trashFilesDir + QStringLiteral("/trash_two.txt");
    const QString t3 = trashFilesDir + QStringLiteral("/trash_three.txt");
    if (!QFile::exists(t1) || !QFile::exists(t2) || !QFile::exists(t3)) {
        fail("DATA-3: trashed files missing from Trash/files");
    }

    if (bridge.deleteItem(t1)) {
        fail("DATA-3: unconfirmed deleteItem inside Trash succeeded when it must refuse!");
    }
    bridge.setSelectedPaths({t1, t2});
    if (bridge.deleteSelected()) {
        fail("DATA-3: unconfirmed deleteSelected inside Trash succeeded when it must refuse!");
    }
    if (!QFile::exists(t1) || !QFile::exists(t2)) {
        fail("DATA-3: Trash files removed despite unconfirmed refusal");
    }
    pass("DATA-3: unconfirmed single and batch permanent delete refused with files intact");

    // DATA-4: Unconfirmed emptyTrash refused; confirmed emptyTrash clears Trash
    std::cout << "[CHECK 4/5] DATA-4: emptyTrash confirmation guard...\n";
    if (bridge.emptyTrash()) {
        fail("DATA-4: unconfirmed emptyTrash() succeeded when it must refuse!");
    }
    if (!QFile::exists(t1) || !QFile::exists(t2) || !QFile::exists(t3)) {
        fail("DATA-4: Trash wiped despite unconfirmed refusal");
    }
    pass("DATA-4: unconfirmed emptyTrash() refused without data loss");

    // DATA-5: Confirmed single, batch, and emptyTrash remove items & .trashinfo
    std::cout << "[CHECK 5/5] DATA-5: confirmed permanent delete & emptyTrash...\n";
    if (!bridge.deleteItem(t1, true) || QFile::exists(t1) ||
        QFile::exists(trashInfoDir + QStringLiteral("/trash_one.txt.trashinfo"))) {
        fail("DATA-5: confirmed deleteItem(t1, true) did not remove item + .trashinfo");
    }
    bridge.selectItem(t2);
    if (!bridge.deleteSelected(true) || QFile::exists(t2) ||
        QFile::exists(trashInfoDir + QStringLiteral("/trash_two.txt.trashinfo"))) {
        fail("DATA-5: confirmed deleteSelected(true) did not remove item + .trashinfo");
    }
    if (!bridge.emptyTrash(true) || QFile::exists(t3) ||
        QFile::exists(trashInfoDir + QStringLiteral("/trash_three.txt.trashinfo"))) {
        fail("DATA-5: confirmed emptyTrash(true) did not clear remaining item + .trashinfo");
    }
    pass("DATA-5: confirmed permanent delete and emptyTrash removed target + .trashinfo cleanly");

    std::cout << "\n===========================================================\n";
    std::cout << "  [ALL PHASE 0.5 CHECKS PASSED: DATA-1 TO DATA-5 OK]        \n";
    std::cout << "===========================================================\n\n";
    return 0;
}
