// SPDX-License-Identifier: GPL-2.0-or-later
// Unit test: Launcher apps come strictly from valid .desktop files, deduplicated by desktop file ID.
#include "LauncherBridge.hpp"
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileSystemWatcher>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtCore/QTemporaryDir>
#include <cassert>
#include <iostream>
#include <unordered_set>

static void writeDesktopFile(const QString& path, const QByteArray& content) {
    QFile f(path);
    const bool ok = f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    assert(ok);
    f.write(content);
    f.close();
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmp;
    assert(tmp.isValid());

    const QString dataHome = tmp.filePath(QStringLiteral("data"));
    const QString appsDir = dataHome + QStringLiteral("/applications");
    const QString sysDir = tmp.filePath(QStringLiteral("sysdata"));
    const QString sysAppsDir = sysDir + QStringLiteral("/applications");
    assert(QDir().mkpath(appsDir));
    assert(QDir().mkpath(sysAppsDir));

    // Override XDG dirs strictly inside temp dir so host /usr/share/applications is isolated.
    qputenv("HOME", tmp.path().toUtf8());
    qputenv("XDG_RUNTIME_DIR", tmp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
    qputenv("XDG_DATA_HOME", dataHome.toUtf8());
    qputenv("XDG_DATA_DIRS", sysDir.toUtf8());

    // System entry: valid app (should appear exactly once, overridden by user dir)
    writeDesktopFile(sysAppsDir + QStringLiteral("/tinexus-files.desktop"),
        "[Desktop Entry]\nType=Application\nName=Files Old\nExec=/bin/true\nIcon=tinexus-files\n");
    // User override: same desktop file ID -> must win & deduplicate
    writeDesktopFile(appsDir + QStringLiteral("/tinexus-files.desktop"),
        "[Desktop Entry]\nType=Application\nName=Files\nExec=/bin/true\nIcon=tinexus-files\nComment=File Manager\n");
    // Valid terminal entry
    writeDesktopFile(sysAppsDir + QStringLiteral("/tinexus-terminal.desktop"),
        "[Desktop Entry]\nType=Application\nName=Tinexus Terminal\nExec=/bin/true\nIcon=utilities-terminal\nTerminal=false\n");
    // Uninstalled apps (missing Exec binary) -> MUST NOT appear even though Foot/Firefox used to be hardcoded
    writeDesktopFile(sysAppsDir + QStringLiteral("/foot.desktop"),
        "[Desktop Entry]\nType=Application\nName=Foot\nExec=/nonexistent/tinexus-test-foot-missing\n");
    writeDesktopFile(sysAppsDir + QStringLiteral("/firefox.desktop"),
        "[Desktop Entry]\nType=Application\nName=Firefox\nExec=/nonexistent/tinexus-test-firefox-missing\n");

    QGuiApplication app(argc, argv);
    tinexus::launcher::LauncherBridge bridge;

    // Search for "files": must return Files exactly once (override name, not "Files Old")
    bridge.setQuery(QStringLiteral("files"));
    int filesCount = 0;
    for (const auto& v : bridge.resultsList()) {
        const auto m = v.toMap();
        if (m.value(QStringLiteral("kind")).toString() == QLatin1String("App") &&
            m.value(QStringLiteral("desktopId")).toString() == QLatin1String("tinexus-files.desktop")) {
            ++filesCount;
            assert(m.value(QStringLiteral("name")).toString() == QLatin1String("Files"));
        }
    }
    assert(filesCount == 1);

    // Search for "terminal": must return Tinexus Terminal exactly once, zero Foot
    bridge.setQuery(QStringLiteral("terminal"));
    int termCount = 0;
    for (const auto& v : bridge.resultsList()) {
        const auto m = v.toMap();
        if (m.value(QStringLiteral("kind")).toString() == QLatin1String("App")) {
            assert(m.value(QStringLiteral("name")).toString() != QLatin1String("Foot Terminal"));
            assert(m.value(QStringLiteral("name")).toString() != QLatin1String("Foot"));
            if (m.value(QStringLiteral("desktopId")).toString() == QLatin1String("tinexus-terminal.desktop")) {
                ++termCount;
            }
        }
    }
    assert(termCount == 1);

    // Search for "foot": zero App hits
    bridge.setQuery(QStringLiteral("foot"));
    for (const auto& v : bridge.resultsList()) {
        assert(v.toMap().value(QStringLiteral("kind")).toString() != QLatin1String("App"));
    }

    // Search for "firefox": zero App hits
    bridge.setQuery(QStringLiteral("firefox"));
    for (const auto& v : bridge.resultsList()) {
        assert(v.toMap().value(QStringLiteral("kind")).toString() != QLatin1String("App"));
    }

    // Real system actions must still be present
    bridge.setQuery(QStringLiteral("lock"));
    assert(!bridge.resultsList().isEmpty());
    assert(bridge.resultsList().first().toMap().value(QStringLiteral("name")).toString() == QLatin1String("Lock Screen"));
    assert(bridge.resultsList().first().toMap().value(QStringLiteral("kind")).toString() == QLatin1String("System"));

    // Calculator still works
    bridge.setQuery(QStringLiteral("6*7"));
    assert(!bridge.resultsList().isEmpty());
    assert(bridge.resultsList().first().toMap().value(QStringLiteral("name")).toString() == QLatin1String("42"));
    assert(bridge.resultsList().first().toMap().value(QStringLiteral("kind")).toString() == QLatin1String("Calculator"));

    // XDG_DATA_HOME watcher + recursive hicolor icon resolution without logout
    assert(tinexus::common::ui::AppIconProvider::userDataHome() == QDir::cleanPath(dataHome));
    const QString userIconDir = dataHome + QStringLiteral("/icons/hicolor/256x256/apps");
    assert(QDir().mkpath(userIconDir));
    QFileSystemWatcher watcher;
    tinexus::common::ui::AppIconProvider::populateDesktopAndIconWatcher(watcher);
    const QStringList watchedDirs = watcher.directories();
    assert(watchedDirs.contains(QDir::cleanPath(appsDir)));
    assert(watchedDirs.contains(QDir::cleanPath(userIconDir)));

    QImage img(16, 16, QImage::Format_ARGB32);
    img.fill(Qt::cyan);
    assert(img.save(userIconDir + QStringLiteral("/tinexus-user-demoapp.png"), "PNG"));
    writeDesktopFile(appsDir + QStringLiteral("/tinexus-user-demoapp.desktop"),
        "[Desktop Entry]\nType=Application\nName=Demo Installed App\nExec=/bin/true\nIcon=tinexus-user-demoapp\n");
    tinexus::common::ui::AppIconProvider iconProvider;
    bridge.setAppIconProvider(&iconProvider);
    QMetaObject::invokeMethod(&bridge, "reloadAppsAndIcons", Qt::DirectConnection);
    QSize resolvedSz;
    const QPixmap resolvedPm = iconProvider.requestPixmap(QStringLiteral("tinexus-user-demoapp"), &resolvedSz, QSize(16, 16));
    assert(!resolvedPm.isNull());
    assert(resolvedPm.toImage().pixelColor(8, 8) == QColor(Qt::cyan));
    bridge.setQuery(QStringLiteral("demo installed"));
    bool foundDemo = false;
    for (const auto& v : bridge.resultsList()) {
        const auto m = v.toMap();
        if (m.value(QStringLiteral("desktopId")).toString() == QLatin1String("tinexus-user-demoapp.desktop")) {
            foundDemo = (m.value(QStringLiteral("name")).toString() == QLatin1String("Demo Installed App"));
        }
    }
    assert(foundDemo);

    // Manifest-gated Uninstall check: only apps with a manifest under $XDG_DATA_HOME/tinexus/app-installer/manifests/
    assert(!bridge.canUninstallIndex(0)); // demoapp has no manifest yet
    const QString manifestDir = dataHome + QStringLiteral("/tinexus/app-installer/manifests");
    assert(QDir().mkpath(manifestDir));
    writeDesktopFile(manifestDir + QStringLiteral("/demoapp.json"),
        "{\"app_id\":\"demoapp\",\"name\":\"Demo Installed App\",\"kind\":\"tar\","
        "\"desktop_file\":\"" + (appsDir + QStringLiteral("/tinexus-user-demoapp.desktop")).toUtf8() + "\"}\n");
    assert(bridge.canUninstallIndex(0));

    // Built-in / foreign apps (no manifest) must NOT offer Uninstall
    bridge.setQuery(QStringLiteral("files"));
    assert(!bridge.resultsList().isEmpty());
    assert(!bridge.canUninstallIndex(0));

    // System actions must NOT offer Uninstall
    bridge.setQuery(QStringLiteral("lock"));
    assert(!bridge.resultsList().isEmpty());
    assert(!bridge.canUninstallIndex(0));

    std::cout << "PASS: test_launcher_dedup (desktop-only, ID dedup, no uninstalled Foot/Firefox, system actions intact, XDG icon watcher, manifest-gated uninstall)" << std::endl;
    return 0;
}
