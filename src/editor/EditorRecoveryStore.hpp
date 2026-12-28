// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>
#include <vector>
#include <unistd.h>

namespace tinexus::editor {

struct RecoveryRecord {
    QString key;
    QString title;
    QString filePath;
    QString content;
    int encoding{0};
    int lineEnding{0};
    bool existsOnDisk{false};
    int cursorPosition{0};
    qint64 savedAtMs{0};
    qint64 pid{0};
};

class EditorRecoveryStore {
public:
    static QString recoveryDirPath() {
        QByteArray xdg = qgetenv("XDG_STATE_HOME");
        if (!xdg.isEmpty()) {
            return QString::fromUtf8(xdg) + QStringLiteral("/tinexus-edit/recovery");
        }
        const QString home = QDir::homePath();
        if (home.isEmpty()) return {};
        return home + QStringLiteral("/.local/state/tinexus-edit/recovery");
    }

    static bool ensureDir() {
        const QString dir = recoveryDirPath();
        if (dir.isEmpty()) return false;
        QDir d(dir);
        if (!d.exists()) {
            if (!QDir().mkpath(dir)) return false;
        }
        // Restrict recovery directory to owning user (0700) — never world-readable.
        QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        return true;
    }

    static QString recordKeyForTab(int tabId, const QString& filePath, qint64 sessionPid) {
        const QString raw = !filePath.isEmpty()
            ? (QStringLiteral("path:") + filePath)
            : (QStringLiteral("untitled:%1:%2").arg(sessionPid).arg(tabId));
        return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    }

    static QString recordPath(const QString& key) {
        const QString dir = recoveryDirPath();
        if (dir.isEmpty() || key.isEmpty()) return {};
        return dir + QLatin1Char('/') + key + QStringLiteral(".json");
    }

    static bool saveRecord(const RecoveryRecord& rec) {
        if (rec.key.isEmpty() || !ensureDir()) return false;
        const QString path = recordPath(rec.key);
        if (path.isEmpty()) return false;

        QJsonObject obj;
        obj[QStringLiteral("key")] = rec.key;
        obj[QStringLiteral("title")] = rec.title;
        obj[QStringLiteral("filePath")] = rec.filePath;
        obj[QStringLiteral("content")] = rec.content;
        obj[QStringLiteral("encoding")] = rec.encoding;
        obj[QStringLiteral("lineEnding")] = rec.lineEnding;
        obj[QStringLiteral("existsOnDisk")] = rec.existsOnDisk;
        obj[QStringLiteral("cursorPosition")] = rec.cursorPosition;
        obj[QStringLiteral("savedAtMs")] = rec.savedAtMs > 0 ? rec.savedAtMs : QDateTime::currentMSecsSinceEpoch();
        obj[QStringLiteral("pid")] = rec.pid > 0 ? rec.pid : static_cast<qint64>(::getpid());

        QSaveFile sf(path);
        sf.setDirectWriteFallback(false);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        const QByteArray data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        if (sf.write(data) != data.size()) {
            sf.cancelWriting();
            return false;
        }
        if (!sf.commit()) {
            return false;
        }
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        return true;
    }

    static void removeRecord(const QString& key) {
        const QString path = recordPath(key);
        if (!path.isEmpty() && QFile::exists(path)) {
            QFile::remove(path);
        }
    }

    static std::vector<RecoveryRecord> loadStaleRecords(qint64 currentPid) {
        std::vector<RecoveryRecord> out;
        const QString dir = recoveryDirPath();
        if (dir.isEmpty()) return out;
        QDir d(dir);
        if (!d.exists()) return out;
        const QStringList files = d.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Time);
        for (const QString& name : files) {
            QFile f(d.filePath(name));
            if (!f.open(QIODevice::ReadOnly)) continue;
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject()) continue;
            const QJsonObject obj = doc.object();
            const qint64 recPid = obj.value(QStringLiteral("pid")).toInteger(0);
            if (recPid > 0 && recPid == currentPid) continue;
            RecoveryRecord rec;
            rec.key = obj.value(QStringLiteral("key")).toString(name.chopped(5));
            rec.title = obj.value(QStringLiteral("title")).toString(QStringLiteral("Recovered"));
            rec.filePath = obj.value(QStringLiteral("filePath")).toString();
            rec.content = obj.value(QStringLiteral("content")).toString();
            rec.encoding = obj.value(QStringLiteral("encoding")).toInt(0);
            rec.lineEnding = obj.value(QStringLiteral("lineEnding")).toInt(0);
            rec.existsOnDisk = obj.value(QStringLiteral("existsOnDisk")).toBool(false);
            rec.cursorPosition = obj.value(QStringLiteral("cursorPosition")).toInt(0);
            rec.savedAtMs = obj.value(QStringLiteral("savedAtMs")).toInteger(0);
            rec.pid = recPid;
            out.push_back(std::move(rec));
        }
        return out;
    }
};

} // namespace tinexus::editor
