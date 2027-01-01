// SPDX-License-Identifier: GPL-2.0-or-later
#include "FilesBridge.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

using tinexus::files::FilesBridge;

namespace {

bool writeExecutable(const QString& path, const QByteArray& content) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (f.write(content) != content.size()) return false;
    f.close();
    return f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                            QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                            QFileDevice::ReadOther | QFileDevice::ExeOther);
}

struct ExtractOutcome {
    bool finished = false;
    bool ok = false;
    QString err;
};

ExtractOutcome runExtract(FilesBridge& bridge, const QString& archivePath, int timeoutMs = 10000) {
    ExtractOutcome out;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&bridge, &FilesBridge::operationCompleted, &loop,
                     [&](bool success, const QString& msg) {
                         out.finished = true;
                         out.ok = success;
                         out.err = msg;
                         loop.quit();
                     });
    if (!bridge.extractArchive(archivePath)) {
        out.finished = true;
        out.ok = false;
        return out;
    }
    timer.start(timeoutMs);
    loop.exec();
    return out;
}

bool createDummyFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write("dummy");
    f.close();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        std::fprintf(stderr, "FAIL: temp dir unavailable\n");
        return 1;
    }

    const QString binDir = tmp.filePath(QStringLiteral("bin"));
    const QString workDir = tmp.filePath(QStringLiteral("work"));
    QDir().mkpath(binDir);
    QDir().mkpath(workDir);

    const QString marker = workDir + QStringLiteral("/extracted.marker");

    // Fake unzip: mode chosen by archive filename
    const QByteArray fakeUnzip = R"SH(#!/bin/sh
if [ "$1" = "-Z1" ]; then
    ARCH="$2"
    case "$ARCH" in
        *nonzero.zip)
            exit 2
            ;;
        *large_unsafe.zip)
            i=0
            while [ "$i" -lt 4000 ]; do
                echo "safe/directory/file_${i}_padding_padding_padding.txt"
                i=$((i + 1))
            done
            echo "../escape.txt"
            exit 0
            ;;
        *clean.zip)
            echo "safe/ok.txt"
            exit 0
            ;;
    esac
    exit 0
fi
# Extract step: write marker so test detects if preflight allowed extraction
echo "EXTRACTED" > "$TINEXUS_TEST_MARKER"
exit 0
)SH";

    // Fake tar: mode chosen by archive filename
    const QByteArray fakeTar = R"SH(#!/bin/sh
if [ "$1" = "-tf" ]; then
    ARCH="$2"
    case "$ARCH" in
        *timeout.tar)
            sleep 10
            exit 0
            ;;
        *crash.tar)
            kill -9 $$
            ;;
        *clean.tar)
            echo "safe/ok.txt"
            exit 0
            ;;
    esac
    exit 0
fi
echo "EXTRACTED" > "$TINEXUS_TEST_MARKER"
exit 0
)SH";

    // Fake 7z: supports l -slt -ba listing
    const QByteArray fake7z = R"SH(#!/bin/sh
if [ "$1" = "l" ]; then
    case "$4" in
        *unsafe.7z)
            printf "Path = safe/a.txt\nSize = 1\n\nPath = ../evil.txt\nSize = 1\n"
            exit 0
            ;;
        *abs.7z)
            printf "Path = /etc/passwd\nSize = 1\n"
            exit 0
            ;;
        *nonzero.7z)
            exit 3
            ;;
        *clean.7z)
            printf "Path = safe/ok.txt\nSize = 5\n"
            exit 0
            ;;
    esac
    exit 0
fi
echo "EXTRACTED" > "$TINEXUS_TEST_MARKER"
exit 0
)SH";

    if (!writeExecutable(binDir + QStringLiteral("/unzip"), fakeUnzip) ||
        !writeExecutable(binDir + QStringLiteral("/tar"), fakeTar) ||
        !writeExecutable(binDir + QStringLiteral("/7z"), fake7z)) {
        std::fprintf(stderr, "FAIL: could not create fake archive helpers\n");
        return 1;
    }

    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
    qputenv("TINEXUS_TEST_MARKER", marker.toUtf8());

    FilesBridge bridge;
    int failures = 0;

    auto expectFail = [&](const QString& name) {
        QFile::remove(marker);
        const QString path = workDir + QLatin1Char('/') + name;
        createDummyFile(path);
        const ExtractOutcome out = runExtract(bridge, path, 10000);
        if (!out.finished || out.ok || QFileInfo::exists(marker)) {
            std::fprintf(stderr, "FAIL [%s]: finished=%d ok=%d marker=%d err=%s\n",
                         qPrintable(name), out.finished, out.ok, QFileInfo::exists(marker),
                         qPrintable(out.err));
            ++failures;
        } else {
            std::printf("OK blocked [%s]: %s\n", qPrintable(name), qPrintable(out.err));
        }
    };

    auto expectPass = [&](const QString& name) {
        QFile::remove(marker);
        const QString path = workDir + QLatin1Char('/') + name;
        createDummyFile(path);
        const ExtractOutcome out = runExtract(bridge, path, 10000);
        if (!out.finished || !out.ok || !QFileInfo::exists(marker)) {
            std::fprintf(stderr, "FAIL [%s]: finished=%d ok=%d marker=%d err=%s\n",
                         qPrintable(name), out.finished, out.ok, QFileInfo::exists(marker),
                         qPrintable(out.err));
            ++failures;
        } else {
            std::printf("OK allowed [%s]\n", qPrintable(name));
        }
    };

    expectFail(QStringLiteral("nonzero.zip"));
    expectFail(QStringLiteral("large_unsafe.zip"));
    expectFail(QStringLiteral("timeout.tar"));
    expectFail(QStringLiteral("crash.tar"));
    expectFail(QStringLiteral("unsafe.7z"));
    expectFail(QStringLiteral("abs.7z"));
    expectFail(QStringLiteral("nonzero.7z"));

    expectPass(QStringLiteral("clean.zip"));
    expectPass(QStringLiteral("clean.tar"));
    expectPass(QStringLiteral("clean.7z"));

    if (failures > 0) {
        std::fprintf(stderr, "FAIL: %d archive preflight checks failed\n", failures);
        return 1;
    }
    std::printf("PASS: test-files-archive-preflight\n");
    return 0;
}
