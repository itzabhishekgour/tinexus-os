// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// desktop_main.cpp — tinexus-desktop (Multi-Display ~/Desktop Layer)
// Icons live on the primary output; every output receives the wallpaper-level
// desktop surface and right-click context menu.
// ============================================================================
#include "AsyncThumbnailProvider.hpp"
#include "DesktopBlurClient.hpp"
#include "DesktopMenuOverlay.hpp"
#include "FileIconProvider.hpp"
#include "FilesBridge.hpp"
#include <common/OutputTelemetry.hpp>
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#ifdef TINEXUS_HAS_LAYER_SHELL
#include <LayerShellQt/Window>
#endif
#include <iostream>
#include <vector>

namespace {

void configureDesktopWindow(QQuickWindow* window, QScreen* screen, bool isPrimary) {
    if (!window) return;
    if (screen) {
        window->setScreen(screen);
        window->setGeometry(screen->geometry());
    }
    window->setProperty("isPrimaryScreen", isPrimary);
    window->setProperty("screenName", screen ? screen->name() : QString());
#ifdef TINEXUS_HAS_LAYER_SHELL
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
        if (auto* lsWin = LayerShellQt::Window::get(window)) {
            lsWin->setLayer(LayerShellQt::Window::LayerBottom);
            lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                LayerShellQt::Window::AnchorTop |
                LayerShellQt::Window::AnchorBottom |
                LayerShellQt::Window::AnchorLeft |
                LayerShellQt::Window::AnchorRight));
            // Reserve 0 so compositor delivers usable_area shrunk by top bar / dock exclusive zones.
            lsWin->setExclusiveZone(0);
            lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
            // Dedicated non-blurred scope so the LayerBottom desktop never blurs its own contents.
            // Context menu renders on a separate LayerOverlay surface (scope "tinexus-desktop-menu").
            lsWin->setScope(QStringLiteral("tinexus-desktop"));
            if (screen) {
                lsWin->setScreen(screen);
            }
            tinexus::log::info("[desktop] LayerShellQt configured: screen='{}' primary={} Layer=Bottom ExclusiveZone=0 Scope=tinexus-desktop",
                               screen ? screen->name().toStdString() : "default",
                               isPrimary);
        }
    }
#endif
    window->show();
}

} // namespace

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("desktop");
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
        qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    }
    tinexus::log::info("Starting tinexus-desktop (multi-display ~/Desktop layer)...");

    QGuiApplication app(argc, argv);
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    app.setApplicationName(QStringLiteral("tinexus-desktop"));
    app.setDesktopFileName(QStringLiteral("tinexus-desktop"));

    QString home = qEnvironmentVariable("HOME");
    if (home.isEmpty()) home = QDir::homePath();
    const QString desktopDir = home + QStringLiteral("/Desktop");
    QDir().mkpath(desktopDir);

    tinexus::files::FilesBridge bridge(desktopDir);
    bridge.setDesktopMode(true);
    bridge.setViewMode(0);

    tinexus::files::DesktopBlurClient blurClient;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("fileicon"), new tinexus::files::FileIconProvider());
    engine.addImageProvider(QStringLiteral("thumb"), new tinexus::files::FileThumbnailProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("blurClient"), &blurClient);

    QString qmlPath;
    if (qEnvironmentVariableIsSet("TINEXUS_DESKTOP_QML")) {
        qmlPath = qEnvironmentVariable("TINEXUS_DESKTOP_QML");
    } else {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            appDir + QStringLiteral("/qml/DesktopWindow.qml"),
            appDir + QStringLiteral("/../share/tinexus/files/qml/DesktopWindow.qml"),
            QStringLiteral("/usr/share/tinexus/files/qml/DesktopWindow.qml"),
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
            appDir + QStringLiteral("/../src/files/qml/DesktopWindow.qml"),
            appDir + QStringLiteral("/../../src/files/qml/DesktopWindow.qml"),
            QStringLiteral("src/files/qml/DesktopWindow.qml"),
#endif
        };
        for (const auto& cand : candidates) {
            if (QFileInfo::exists(cand)) {
                qmlPath = cand;
                break;
            }
        }
    }

    if (qmlPath.isEmpty() || !QFileInfo::exists(qmlPath)) {
        tinexus::log::error("[desktop] Fatal: Could not locate DesktopWindow.qml");
        std::cerr << "FAIL: Could not locate DesktopWindow.qml\n";
        return 1;
    }

    const QString menuQmlPath = QFileInfo(qmlPath).absolutePath() + QStringLiteral("/DesktopMenuWindow.qml");
    tinexus::files::DesktopMenuOverlay menuOverlay(&engine, &blurClient, menuQmlPath);
    if (menuOverlay.init()) {
        engine.rootContext()->setContextProperty(QStringLiteral("desktopMenuHost"), &menuOverlay);
    } else {
        tinexus::log::warn("[desktop] Falling back to in-window context menu (DesktopMenuWindow.qml unavailable)");
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[desktop] Fatal: Failed to load DesktopWindow.qml");
        return 1;
    }

    QPointer<QQuickWindow> primaryWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    QScreen* primaryScreen = QGuiApplication::primaryScreen();
    configureDesktopWindow(primaryWin, primaryScreen, true);

    std::vector<QPointer<QQuickWindow>> secondaryWindows;
    QQmlComponent secondaryComp(&engine, QUrl::fromLocalFile(qmlPath));
    auto syncScreens = [&]() {
        const auto mirrored = tinexus::common::read_mirrored_outputs();
        const QList<QScreen*> screens = QGuiApplication::screens();
        QScreen* curPrimary = QGuiApplication::primaryScreen();
        if (primaryWin && curPrimary && primaryWin->screen() != curPrimary) {
            primaryWin->setScreen(curPrimary);
            primaryWin->setGeometry(curPrimary->geometry());
            primaryWin->setProperty("screenName", curPrimary->name());
        }
        // Close windows whose screens disappeared, became primary, or are mirrored.
        for (auto it = secondaryWindows.begin(); it != secondaryWindows.end(); ) {
            QQuickWindow* w = it->data();
            const bool isMirrored = w && w->screen() && mirrored.contains(w->screen()->name().toStdString());
            if (!w || !w->screen() || !screens.contains(w->screen()) || w->screen() == curPrimary || isMirrored) {
                if (w) w->deleteLater();
                it = secondaryWindows.erase(it);
            } else {
                ++it;
            }
        }
        // Spawn a menu-only desktop surface on every non-primary, non-mirrored screen.
        for (QScreen* sc : screens) {
            if (!sc || sc == curPrimary) continue;
            if (mirrored.contains(sc->name().toStdString())) continue;
            bool exists = false;
            for (const auto& wp : secondaryWindows) {
                QQuickWindow* w = wp.data();
                if (w && w->screen() == sc) { exists = true; break; }
            }
            if (exists) continue;
            if (!secondaryComp.isReady()) continue;
            auto* obj = secondaryComp.create(engine.rootContext());
            auto* win = qobject_cast<QQuickWindow*>(obj);
            if (win) {
                configureDesktopWindow(win, sc, false);
                secondaryWindows.emplace_back(win);
            } else if (obj) {
                obj->deleteLater();
            }
        }
    };

    const QString outputsPath = QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs");
    QFileSystemWatcher outputsWatcher;
    if (!qEnvironmentVariableIsSet("TINEXUS_DESKTOP_QML")) {
        syncScreens();
        QObject::connect(&app, &QGuiApplication::screenAdded, &app, [&]() { syncScreens(); });
        QObject::connect(&app, &QGuiApplication::screenRemoved, &app, [&]() { syncScreens(); });
        QObject::connect(&app, &QGuiApplication::primaryScreenChanged, &app, [&]() { syncScreens(); });
        if (QFileInfo::exists(outputsPath)) {
            outputsWatcher.addPath(outputsPath);
        }
        QObject::connect(&outputsWatcher, &QFileSystemWatcher::fileChanged, &app, [&]() {
            if (QFileInfo::exists(outputsPath) && !outputsWatcher.files().contains(outputsPath)) {
                outputsWatcher.addPath(outputsPath);
            }
            syncScreens();
        });
    }

    return app.exec();
}
