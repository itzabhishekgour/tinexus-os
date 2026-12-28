// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"
#include <FileChooserBridge.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <cassert>
#include <iostream>

using namespace tinexus::app_installer;

static void pumpEvents(int ms = 30) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static void sendKey(QQuickWindow* win, Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QKeyEvent press(QEvent::KeyPress, key, mods);
    QCoreApplication::sendEvent(win, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods);
    QCoreApplication::sendEvent(win, &release);
    pumpEvents(15);
}

static QString focusedButtonText(QQuickWindow* win) {
    QQuickItem* it = win->activeFocusItem();
    if (!it) return {};
    return it->property("text").toString();
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmpHome;
    assert(tmpHome.isValid());
    qputenv("HOME", tmpHome.path().toUtf8());
    qputenv("XDG_DATA_HOME", tmpHome.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_CONFIG_HOME", tmpHome.filePath(QStringLiteral("cfg")).toUtf8());

    QGuiApplication app(argc, argv);

    InstallerBridge bridge;
    bridge.setSyncOtherAppsRefreshForTest(true);
    bridge.setOtherAppsProvider([](const std::vector<InstalledAppRecord>&) -> std::vector<OtherAppRecord> {
        OtherAppRecord safe;
        safe.desktop_id = "safe-app.desktop";
        safe.name = "Safe App";
        safe.source_kind = "deb";
        safe.deb_package = "safe-app";
        safe.can_open = true;
        safe.can_uninstall = true;

        OtherAppRecord manual;
        manual.desktop_id = "manual-tool.desktop";
        manual.name = "Manual Tool";
        manual.source_kind = "manual";
        manual.can_open = true;
        manual.can_uninstall = false;

        OtherAppRecord sys;
        sys.desktop_id = "tinexus-files.desktop";
        sys.name = "Files";
        sys.source_kind = "deb";
        sys.deb_package = "tinexus-apps";
        sys.is_protected = true;
        sys.protected_reason = "Tinexus platform package";
        sys.can_open = true;
        sys.can_uninstall = false;
        return {safe, manual, sys};
    });
    bridge.setDebProtectionChecker([](const std::string&) -> ProtectionVerdict {
        return {false, {}};
    });
    bridge.setDebSimulationRunner([](const std::string& pkg) -> RemovalSimulationResult {
        return {true, false, {pkg}, {}, {}};
    });
    bridge.applyPreviewState(QStringLiteral("apps"), true);
    bridge.refreshInstalledApps();

    QQmlApplicationEngine engine;
    const QString appDir = QCoreApplication::applicationDirPath();
    auto* iconProv = new tinexus::common::ui::AppIconProvider();
    engine.addImageProvider(QStringLiteral("tinexus"), iconProv);
    for (const QString& p : {
             appDir + QStringLiteral("/qml"),
             QDir::currentPath() + QStringLiteral("/src/common/qml"),
         }) {
        if (QFileInfo(p).isDir()) engine.addImportPath(p);
    }
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    tinexus::chooser::FileChooserBridge chooserBridge;
    engine.rootContext()->setContextProperty(QStringLiteral("chooserBridge"), &chooserBridge);
    const QString chooserQml = appDir + QStringLiteral("/qml/portal-chooser/PortalChooserWindow.qml");
    engine.rootContext()->setContextProperty(
        QStringLiteral("tinexusChooserQmlUrl"),
        QFileInfo::exists(chooserQml) ? QUrl::fromLocalFile(chooserQml).toString() : QString());

    const QString qmlPath = appDir + QStringLiteral("/qml/app-installer/InstallerWindow.qml");
    assert(QFileInfo::exists(qmlPath));
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const auto& w : warnings) std::cerr << "QML WARN: " << w.toString().toStdString() << "\n";
    });
    engine.load(QUrl::fromLocalFile(qmlPath));
    assert(!engine.rootObjects().isEmpty());

    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    assert(win != nullptr);
    win->show();
    win->requestActivate();
    pumpEvents(60);

    // 0. Live theme & accent reload via XDG_CONFIG_HOME/tinexus/settings.toml
    {
        const QString cfgDir = tmpHome.filePath(QStringLiteral("cfg/tinexus"));
        QDir().mkpath(cfgDir);
        const QString tomlPath = cfgDir + QStringLiteral("/settings.toml");
        QFile f(tomlPath);
        assert(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("[appearance]\ntheme_mode = \"light\"\naccent_index = 1\n");
        f.close();
        bridge.reloadAppearance();
        pumpEvents(30);
        assert(!bridge.darkMode());
        assert(bridge.accentIndex() == 1);
        assert(win->property("dark").toBool() == false);
        assert(win->property("accentIndex").toInt() == 1);

        QFile f2(tomlPath);
        assert(f2.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f2.write("[appearance]\ntheme_mode = \"dark\"\naccent_index = 0\n");
        f2.close();
        bridge.reloadAppearance();
        pumpEvents(30);
        assert(bridge.darkMode());
        assert(bridge.accentIndex() == 0);
        assert(win->property("dark").toBool() == true);
        assert(win->property("accentIndex").toInt() == 0);
    }

    // 1. Applications page initial focus on Install File…, split sections & collapsible header toggle
    assert(focusedButtonText(win) == QStringLiteral("Install File…"));
    assert(win->property("installedSectionExpanded").toBool() == true);
    assert(win->property("systemSectionExpanded").toBool() == false);
    assert(win->property("installedSectionItems").toList().size() == 2); // Safe App + Manual Tool
    assert(win->property("systemSectionItems").toList().size() == 1);    // Files (protected)

    // Down arrow moves from Install File… -> search box -> Installed Apps header; Space collapses and restores it
    sendKey(win, Qt::Key_Down);
    sendKey(win, Qt::Key_Down);
    assert(win->activeFocusItem() != nullptr);
    assert(win->activeFocusItem()->property("title").toString() == QLatin1String("Installed Apps"));
    sendKey(win, Qt::Key_Space);
    assert(win->property("installedSectionExpanded").toBool() == false);
    // Down from collapsed Installed Apps jumps straight to System & Built-in header
    sendKey(win, Qt::Key_Down);
    assert(win->activeFocusItem()->property("title").toString() == QLatin1String("System & Built-in"));
    sendKey(win, Qt::Key_Return);
    assert(win->property("systemSectionExpanded").toBool() == true);
    sendKey(win, Qt::Key_Space);
    assert(win->property("systemSectionExpanded").toBool() == false);
    // Up back to Installed Apps, expand it, then Down to first row button, Up through search back to Install File…
    sendKey(win, Qt::Key_Up);
    sendKey(win, Qt::Key_Return);
    assert(win->property("installedSectionExpanded").toBool() == true);
    sendKey(win, Qt::Key_Down);
    const QString firstRowBtn = focusedButtonText(win);
    assert(firstRowBtn == QLatin1String("Open") || firstRowBtn == QLatin1String("Uninstall"));
    sendKey(win, Qt::Key_Up);
    sendKey(win, Qt::Key_Up);
    sendKey(win, Qt::Key_Up);
    assert(focusedButtonText(win) == QStringLiteral("Install File…"));

    // 1b. Search across both sections + auto-expand + restore collapsed state when cleared
    assert(win->property("systemSectionExpanded").toBool() == false);
    win->setProperty("searchQuery", QStringLiteral("files"));
    pumpEvents(25);
    assert(win->property("filteredInstalledItems").toList().isEmpty());
    assert(win->property("filteredSystemItems").toList().size() == 1);
    assert(win->property("effectiveSystemExpanded").toBool() == true);
    // Clear via Escape restores System & Built-in to collapsed without closing window
    sendKey(win, Qt::Key_Escape);
    assert(win->property("searchActive").toBool() == false);
    assert(win->property("systemSectionExpanded").toBool() == false);
    assert(win->property("effectiveSystemExpanded").toBool() == false);
    assert(win->isVisible());

    // 2. Open uninstall modal for a removable Other .deb app -> focus MUST start on Cancel
    bridge.requestOtherDebUninstall(QStringLiteral("safe-app.desktop"));
    pumpEvents(40);
    assert(bridge.confirmUninstallId() == QLatin1String("safe-app.desktop"));
    assert(focusedButtonText(win) == QLatin1String("Cancel"));

    // Right -> Uninstall, Left -> Cancel
    sendKey(win, Qt::Key_Right);
    assert(focusedButtonText(win) == QLatin1String("Uninstall"));
    sendKey(win, Qt::Key_Left);
    assert(focusedButtonText(win) == QLatin1String("Cancel"));

    // Tab cycles inside modal and stays trapped
    sendKey(win, Qt::Key_Tab);
    assert(focusedButtonText(win) == QLatin1String("Uninstall"));
    sendKey(win, Qt::Key_Tab);
    assert(focusedButtonText(win) == QLatin1String("Cancel"));

    // Return on Cancel closes the uninstall modal cleanly
    sendKey(win, Qt::Key_Return);
    assert(bridge.confirmUninstallId().isEmpty());
    assert(focusedButtonText(win) == QStringLiteral("Install File…"));

    // Reopen and verify Escape closes uninstall modal without calling PackageKit
    bridge.requestOtherDebUninstall(QStringLiteral("safe-app.desktop"));
    pumpEvents(40);
    assert(focusedButtonText(win) == QLatin1String("Cancel"));
    sendKey(win, Qt::Key_Escape);
    assert(bridge.confirmUninstallId().isEmpty());
    assert(focusedButtonText(win) == QStringLiteral("Install File…"));

    // 3. Confirm state: Left / Right switches between Install and Cancel
    bridge.applyPreviewState(QStringLiteral("confirm"), true);
    pumpEvents(40);
    assert(focusedButtonText(win) == QLatin1String("Install"));
    sendKey(win, Qt::Key_Left);
    assert(focusedButtonText(win) == QLatin1String("Cancel"));
    sendKey(win, Qt::Key_Right);
    assert(focusedButtonText(win) == QLatin1String("Install"));

    // Verify Tab moves focus cleanly
    sendKey(win, Qt::Key_Tab);
    assert(win->activeFocusItem() != nullptr);

    // 4. Not-an-app state: Down/Up navigates candidate executables
    bridge.applyPreviewState(QStringLiteral("not_app"), true);
    pumpEvents(40);
    assert(bridge.selectedExec() == QLatin1String("bin/sample-studio"));
    sendKey(win, Qt::Key_Down);
    assert(bridge.selectedExec() == QLatin1String("bin/sample-cli"));
    sendKey(win, Qt::Key_Up);
    assert(bridge.selectedExec() == QLatin1String("bin/sample-studio"));

    // 5. Drag-and-drop validation (multiple files, folder, unsupported, single valid package stays untouched)
    {
        QTemporaryDir dropTmp;
        assert(dropTmp.isValid());
        const QString dirPath = dropTmp.filePath(QStringLiteral("some_folder"));
        QDir().mkpath(dirPath);
        const QString txtPath = dropTmp.filePath(QStringLiteral("readme.txt"));
        {
            QFile tf(txtPath);
            assert(tf.open(QIODevice::WriteOnly));
            tf.write("hello");
        }
        const QString pkgPath = dropTmp.filePath(QStringLiteral("sample.tar.gz"));
        {
            QFile pf(pkgPath);
            assert(pf.open(QIODevice::WriteOnly));
            pf.write("not-a-real-tar");
        }

        // Multiple files -> notice error, stays on apps
        assert(!bridge.handleDroppedUrls({QUrl::fromLocalFile(pkgPath), QUrl::fromLocalFile(txtPath)}));
        assert(bridge.dropNoticeError());
        assert(bridge.dropNoticeText().contains(QLatin1String("one package"), Qt::CaseInsensitive));

        // Folder -> notice error
        assert(!bridge.handleDroppedUrls({QUrl::fromLocalFile(dirPath)}));
        assert(bridge.dropNoticeError());
        assert(bridge.dropNoticeText().contains(QLatin1String("folder"), Qt::CaseInsensitive));

        // Unsupported file -> notice error
        assert(!bridge.handleDroppedUrls({QUrl::fromLocalFile(txtPath)}));
        assert(bridge.dropNoticeError());
        assert(bridge.dropNoticeText().contains(QLatin1String("unsupported"), Qt::CaseInsensitive));

        // Single valid extension -> clears notice, begins read, and NEVER deletes/moves original file
        assert(bridge.handleDroppedUrls({QUrl::fromLocalFile(pkgPath)}));
        assert(bridge.dropNoticeText().isEmpty());
        pumpEvents(80);
        assert(QFileInfo::exists(pkgPath));
        assert(QFileInfo::exists(txtPath));
        assert(QFileInfo::exists(dirPath));
    }

    // 6. .deb confirm states: already installed (Open + Close, no Install), long refusal (Close only, fits in window)
    {
        bridge.applyPreviewState(QStringLiteral("deb_already_installed"), true);
        pumpEvents(40);
        assert(bridge.debAlreadyInstalled());
        assert(!bridge.debPlanBlocked());
        assert(focusedButtonText(win) == QLatin1String("Open"));
        sendKey(win, Qt::Key_Left);
        assert(focusedButtonText(win) == QLatin1String("Close"));

        bridge.applyPreviewState(QStringLiteral("deb_refused_long"), true);
        pumpEvents(40);
        assert(bridge.debPlanBlocked());
        assert(bridge.debPlanRemove().size() == 28);
        assert(focusedButtonText(win) == QLatin1String("Close"));
        auto* closeItem = win->activeFocusItem();
        assert(closeItem != nullptr);
        const QPointF bottomRight = closeItem->mapToScene(QPointF(closeItem->width(), closeItem->height()));
        assert(bottomRight.y() <= win->height() + 0.5);
        // Pressing Tab on refusal must NOT find any disabled/hidden Install button
        sendKey(win, Qt::Key_Tab);
        assert(focusedButtonText(win) != QLatin1String("Install"));
    }

    std::cout << "PASS: test_installer_qml_keys (theme live reload, sections, search+restore, drop validation, Cancel default focus, modal trap, arrows, Tab, Return, Escape, ListView, deb states)\n";
    return 0;
}
