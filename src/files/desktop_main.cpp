// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// desktop_main.cpp — tinexus-desktop (~/Desktop Icons Layer on LayerBottom)
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include "AsyncThumbnailProvider.hpp"
#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#ifdef TINEXUS_HAS_LAYER_SHELL
#include <LayerShellQt/Window>
#endif
#include <iostream>

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("desktop");
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
        qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    }
    tinexus::log::info("Starting tinexus-desktop (~/Desktop layer)...");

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

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("fileicon"), new tinexus::files::FileIconProvider());
    engine.addImageProvider(QStringLiteral("thumb"), new tinexus::files::FileThumbnailProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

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

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[desktop] Fatal: Failed to load DesktopWindow.qml");
        return 1;
    }

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
#ifdef TINEXUS_HAS_LAYER_SHELL
        if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
            if (auto* lsWin = LayerShellQt::Window::get(window)) {
                lsWin->setLayer(LayerShellQt::Window::LayerBottom);
                lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                    LayerShellQt::Window::AnchorTop |
                    LayerShellQt::Window::AnchorBottom |
                    LayerShellQt::Window::AnchorLeft |
                    LayerShellQt::Window::AnchorRight));
                lsWin->setExclusiveZone(-1);
                lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
                lsWin->setScope(QStringLiteral("tinexus-desktop"));
                tinexus::log::info("[desktop] LayerShellQt configured: Layer=Bottom, ExclusiveZone=-1, Scope=tinexus-desktop");
            }
        }
#endif
        window->show();
    }

    return app.exec();
}
