// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// test_files_live.cpp — Live Filesystem & Navigation Verification for tinexus-files
// ============================================================================
#include "FilesBridge.hpp"
#include <QtGui/QGuiApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <iostream>
#include <cassert>
#include <set>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("test-files-live"));

    std::cout << "=== Tinexus Files Live Filesystem Verification Suite ===" << std::endl;

    // ────────────────────────────────────────────────────────────────────────
    // TEST 1: Real Directory Listing vs Real Filesystem (/etc)
    // ────────────────────────────────────────────────────────────────────────
    std::cout << "\n[TEST 1] Loading directory '/etc' and comparing with filesystem..." << std::endl;
    tinexus::files::FilesBridge bridge(QStringLiteral("/etc"));

    std::cout << "  currentPath: " << bridge.currentPath().toStdString() << std::endl;
    std::cout << "  currentDirName: " << bridge.currentDirName().toStdString() << std::endl;
    assert(bridge.currentPath() == QStringLiteral("/etc"));
    assert(bridge.currentDirName() == QStringLiteral("etc"));

    QVariantList items = bridge.fileList();
    std::cout << "  bridge.itemCount (hidden=false): " << items.size() << std::endl;
    assert(!items.isEmpty());

    // Compare default (hidden=false) with QDir /etc without QDir::Hidden
    QDir actualDir(QStringLiteral("/etc"));
    QStringList visibleEntries = actualDir.entryList(
        QDir::AllEntries | QDir::NoDotAndDotDot,
        QDir::DirsFirst | QDir::Name | QDir::IgnoreCase
    );
    std::cout << "  Visible filesystem entries in /etc: " << visibleEntries.size() << std::endl;
    assert(items.size() == visibleEntries.size());

    // Toggle showHiddenFiles=true and verify hidden entries are included
    bridge.setShowHiddenFiles(true);
    QVariantList allItems = bridge.fileList();
    QStringList actualEntries = actualDir.entryList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden,
        QDir::DirsFirst | QDir::Name | QDir::IgnoreCase
    );
    std::cout << "  Filesystem entries in /etc (hidden=true): " << actualEntries.size() << std::endl;
    assert(allItems.size() == actualEntries.size());
    bridge.setShowHiddenFiles(false);

    // Verify presence of standard entries (e.g. hosts, passwd)
    std::set<std::string> namesInBridge;
    for (const auto& var : items) {
        QVariantMap map = var.toMap();
        namesInBridge.insert(map["name"].toString().toStdString());
    }

    assert(namesInBridge.count("hosts") > 0);
    assert(namesInBridge.count("passwd") > 0);
    std::cout << "  Found standard files in listing: 'hosts', 'passwd'" << std::endl;
    std::cout << "  -> PASS: Listing exactly matched filesystem entries (" << items.size() << " items)" << std::endl;

    // ────────────────────────────────────────────────────────────────────────
    // TEST 2: Navigation (cd, history, goBack, goForward, goUp)
    // ────────────────────────────────────────────────────────────────────────
    std::cout << "\n[TEST 2] Testing Navigation Flow (cd, back, forward, up)..." << std::endl;
    assert(!bridge.canGoBack());
    assert(!bridge.canGoForward());

    std::cout << "  cd('/tmp')..." << std::endl;
    bridge.cd(QStringLiteral("/tmp"));
    assert(bridge.currentPath() == QStringLiteral("/tmp"));
    assert(bridge.canGoBack());
    assert(!bridge.canGoForward());

    std::cout << "  goBack()..." << std::endl;
    bridge.goBack();
    assert(bridge.currentPath() == QStringLiteral("/etc"));
    assert(!bridge.canGoBack());
    assert(bridge.canGoForward());

    std::cout << "  goForward()..." << std::endl;
    bridge.goForward();
    assert(bridge.currentPath() == QStringLiteral("/tmp"));
    assert(bridge.canGoBack());
    assert(!bridge.canGoForward());

    std::cout << "  goUp()..." << std::endl;
    bridge.goUp();
    assert(bridge.currentPath() == QStringLiteral("/"));
    assert(bridge.currentDirName() == QStringLiteral("Root"));
    std::cout << "  -> PASS: Navigation history and directory hierarchy verified." << std::endl;

    // ────────────────────────────────────────────────────────────────────────
    // TEST 3: Item Open Actions (directory navigation & file launch)
    // ────────────────────────────────────────────────────────────────────────
    std::cout << "\n[TEST 3] Testing openItem action..." << std::endl;
    // Open directory via openItem
    bridge.openItem(QStringLiteral("/etc"), true);
    assert(bridge.currentPath() == QStringLiteral("/etc"));
    std::cout << "  openItem('/etc', isDir=true) successfully navigated to /etc" << std::endl;

    // Open file via openItem (calls xdg-open / gio without crash)
    std::cout << "  openItem('/etc/hosts', isDir=false)..." << std::endl;
    bridge.openItem(QStringLiteral("/etc/hosts"), false);
    std::cout << "  -> PASS: File launch action successfully dispatched." << std::endl;

    // ────────────────────────────────────────────────────────────────────────
    // TEST 4: App Installer entry points (package detection + Applications sidebar item)
    // ────────────────────────────────────────────────────────────────────────
    std::cout << "\n[TEST 4] Testing App Installer package detection and Applications sidebar item..." << std::endl;
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tar.gz")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tgz")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tar.xz")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tar.bz2")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tar.zst")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/foo.tar")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/MyApp.AppImage")));
    assert(bridge.isInstallablePackage(QStringLiteral("/tmp/pkg.deb")));
    assert(!bridge.isInstallablePackage(QStringLiteral("/tmp/archive.zip")));
    assert(!bridge.isInstallablePackage(QStringLiteral("/tmp/readme.txt")));
    assert(!bridge.isInstallablePackage(QString()));

    bool foundAppsSidebar = false;
    for (const auto& entry : bridge.sidebarLocations()) {
        const QVariantMap m = entry.toMap();
        if (m.value(QStringLiteral("path")).toString() == QLatin1String("tinexus://applications")) {
            foundAppsSidebar = (m.value(QStringLiteral("label")).toString() == QLatin1String("Applications") &&
                                m.value(QStringLiteral("iconName")).toString() == QLatin1String("sidebar/apps"));
        }
    }
    assert(foundAppsSidebar);
    std::cout << "  -> PASS: Package detection and Applications sidebar entry verified." << std::endl;

    // ────────────────────────────────────────────────────────────────────────
    // TEST 5: Dead /opt/tinexus-apps favorite is removed from defaults and
    //         hidden from old configs only when the folder does not exist.
    // ────────────────────────────────────────────────────────────────────────
    std::cout << "\n[TEST 5] Testing legacy /opt/tinexus-apps favorite handling..." << std::endl;
    const QByteArray origXdgCfg = qgetenv("XDG_CONFIG_HOME");
    {
        QTemporaryDir cfgTmp;
        assert(cfgTmp.isValid());
        qputenv("XDG_CONFIG_HOME", cfgTmp.path().toUtf8());

        // 5a: Fresh default config must not include /opt/tinexus-apps.
        tinexus::files::FilesBridge freshBridge(QStringLiteral("/tmp"));
        for (const auto& entry : freshBridge.sidebarLocations()) {
            assert(entry.toMap().value(QStringLiteral("path")).toString() != QLatin1String("/opt/tinexus-apps"));
        }

        // 5b: Legacy config with missing /opt/tinexus-apps + user favorite keeps user favorite intact.
        QDir(cfgTmp.path()).mkpath(QStringLiteral("tinexus"));
        QTemporaryDir userFavDir;
        assert(userFavDir.isValid());
        const QString favPath = QDir(cfgTmp.path()).filePath(QStringLiteral("tinexus/files_favorites.json"));
        QFile favFile(favPath);
        assert(favFile.open(QIODevice::WriteOnly));
        const QByteArray oldJson = QByteArray(
            "[{\"label\":\"Home\",\"path\":\"/tmp\",\"iconName\":\"sidebar/home\"},"
            "{\"label\":\"MyCustom\",\"path\":\"") + userFavDir.path().toUtf8() +
            QByteArray("\",\"iconName\":\"sidebar/folder\"},"
            "{\"label\":\"Apps\",\"path\":\"/opt/tinexus-apps\",\"iconName\":\"sidebar/apps\"}]");
        favFile.write(oldJson);
        favFile.close();

        tinexus::files::FilesBridge oldCfgBridge(QStringLiteral("/tmp"));
        bool sawCustom = false;
        bool sawDeadApps = false;
        for (const auto& entry : oldCfgBridge.sidebarLocations()) {
            const QString p = entry.toMap().value(QStringLiteral("path")).toString();
            if (p == userFavDir.path()) sawCustom = true;
            if (p == QLatin1String("/opt/tinexus-apps")) sawDeadApps = true;
        }
        assert(sawCustom);
        assert(sawDeadApps == QFileInfo(QStringLiteral("/opt/tinexus-apps")).isDir());
        // Config file itself must not be rewritten on read.
        QFile favCheck(favPath);
        assert(favCheck.open(QIODevice::ReadOnly));
        assert(favCheck.readAll() == oldJson);
    }
    if (origXdgCfg.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
    else qputenv("XDG_CONFIG_HOME", origXdgCfg);
    std::cout << "  -> PASS: Legacy Apps favorite hidden cleanly without touching other favorites." << std::endl;

    std::cout << "\n>>> ALL FILES LIVE VERIFICATIONS PASSED! <<<" << std::endl;
    return 0;
}
