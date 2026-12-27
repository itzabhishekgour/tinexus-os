// SPDX-License-Identifier: GPL-2.0-or-later
#include "EditorBridge.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <cassert>
#include <iostream>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmp;
    assert(tmp.isValid());
    qputenv("HOME", tmp.path().toUtf8());
    qputenv("XDG_RUNTIME_DIR", tmp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
    qputenv("XDG_STATE_HOME", tmp.filePath(QStringLiteral("state")).toUtf8());

    QGuiApplication app(argc, argv);

    const QString docPath = tmp.filePath(QStringLiteral("notes.txt"));
    {
        QFile f(docPath);
        assert(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("original\r\n");
        f.close();
    }

    // 1. Write dirty edit & flush recovery (simulating forced shutdown / SIGTERM)
    {
        tinexus::editor::EditorBridge ed1;
        assert(!ed1.recoveryAvailable());
        assert(ed1.openFile(docPath));
        ed1.updateActiveContent(QStringLiteral("unsaved draft \xC3\xA9\nline 2"));
        assert(ed1.hasDirtyTabs());
        ed1.flushRecoveryNow();
    }

    // 2. Simulate a previous-PID crash record so a new instance detects it as stale
    {
        const QString recDir = tinexus::editor::EditorRecoveryStore::recoveryDirPath();
        const QStringList files = QDir(recDir).entryList({QStringLiteral("*.json")}, QDir::Files);
        assert(files.size() == 1);
        QFile rf(recDir + QLatin1Char('/') + files.first());
        assert(rf.open(QIODevice::ReadOnly));
        QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
        rf.close();
        QJsonObject obj = doc.object();
        obj[QStringLiteral("pid")] = 99999999; // dead/other PID
        assert(rf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        rf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        rf.close();
    }

    // 3. New instance detects and restores unsaved edit verbatim (including CRLF line ending)
    {
        tinexus::editor::EditorBridge ed2;
        assert(ed2.recoveryAvailable());
        assert(ed2.recoveryCount() == 1);
        assert(ed2.restoreRecoveryTabs() == 1);
        assert(!ed2.recoveryAvailable());
        assert(ed2.activeDirty());
        assert(ed2.activeContent() == QStringLiteral("unsaved draft \xC3\xA9\nline 2"));
        assert(ed2.activeLineEndingLabel() == QStringLiteral("CRLF"));
        // Saving must clear the recovery file
        assert(ed2.saveCurrent());
        assert(!ed2.hasDirtyTabs());
        const QString recDir = tinexus::editor::EditorRecoveryStore::recoveryDirPath();
        assert(QDir(recDir).entryList({QStringLiteral("*.json")}, QDir::Files).isEmpty());
    }

    // 4. Discarding a dirty tab must clear its recovery file
    {
        tinexus::editor::EditorBridge ed3;
        ed3.updateActiveContent(QStringLiteral("throwaway"));
        ed3.flushRecoveryNow();
        const QString recDir = tinexus::editor::EditorRecoveryStore::recoveryDirPath();
        assert(QDir(recDir).entryList({QStringLiteral("*.json")}, QDir::Files).size() == 1);
        ed3.forceCloseTab(0);
        assert(QDir(recDir).entryList({QStringLiteral("*.json")}, QDir::Files).isEmpty());
    }

    // 5. Discard recovery API removes stale records without restoring them
    {
        tinexus::editor::RecoveryRecord rec;
        rec.key = QStringLiteral("stale_test_key");
        rec.title = QStringLiteral("Old Draft");
        rec.content = QStringLiteral("hello");
        rec.pid = 88888888;
        assert(tinexus::editor::EditorRecoveryStore::saveRecord(rec));

        tinexus::editor::EditorBridge ed4;
        assert(ed4.recoveryAvailable());
        ed4.discardRecoveryTabs();
        assert(!ed4.recoveryAvailable());
        const QString recDir = tinexus::editor::EditorRecoveryStore::recoveryDirPath();
        assert(QDir(recDir).entryList({QStringLiteral("*.json")}, QDir::Files).isEmpty());
    }

    std::cout << "PASS: unit_test_editor_recovery" << std::endl;
    return 0;
}
