// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitAgentBridge.hpp"
#include "PolkitIconProvider.hpp"
#include <common/logger.hpp>
#include <common/SingleInstance.hpp>
#include <QtGui/QGuiApplication>
#include <QtGui/QFontDatabase>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <iostream>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("polkit-agent");
    tinexus::log::info("tinexus-polkit-agent starting (Native Wayland Qt6)...");

    tinexus::common::SingleInstance single_instance("tinexus-polkit-agent");
    if (!single_instance.is_primary()) {
        tinexus::log::warn("[PolkitAgent] Another instance is already running; exiting.");
        return 0;
    }

    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QGuiApplication app(argc, argv);
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    app.setApplicationName(QStringLiteral("tinexus-polkit-agent"));
    app.setDesktopFileName(QStringLiteral("tinexus-polkit-agent"));
    app.setQuitOnLastWindowClosed(false);

    const QStringList fontPaths = {
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Regular.ttf"),
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Bold.ttf"),
        QStringLiteral("assets/fonts/Inter-Regular.ttf"),
        QStringLiteral("assets/fonts/Inter-Bold.ttf")
    };
    for (const auto& fp : fontPaths) {
        if (QFileInfo::exists(fp)) {
            QFontDatabase::addApplicationFont(fp);
        }
    }
    QFont defaultFont(QStringLiteral("Inter"));
    defaultFont.setPixelSize(12);
    app.setFont(defaultFont);

    tinexus::polkit::PolkitAgentBridge bridge;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("polkiticon"), new tinexus::polkit::PolkitIconProvider());
    engine.addImageProvider(QStringLiteral("polkitapp"), new tinexus::polkit::PolkitAppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/PolkitAuthDialog.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/polkit-agent/qml/PolkitAuthDialog.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/polkit-agent/qml/PolkitAuthDialog.qml"),
        QStringLiteral("src/polkit-agent/qml/PolkitAuthDialog.qml"),
        QStringLiteral("/usr/share/tinexus/polkit-agent/qml/PolkitAuthDialog.qml"),
        QStringLiteral("/usr/share/tinexus-polkit-agent/qml/PolkitAuthDialog.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate PolkitAuthDialog.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load PolkitAuthDialog.qml" << std::endl;
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window) {
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        if (auto* lsWin = LayerShellQt::Window::get(window)) {
            lsWin->setLayer(LayerShellQt::Window::LayerOverlay);
            lsWin->setAnchors(LayerShellQt::Window::Anchors{
                LayerShellQt::Window::AnchorTop |
                LayerShellQt::Window::AnchorBottom |
                LayerShellQt::Window::AnchorLeft |
                LayerShellQt::Window::AnchorRight
            });
            lsWin->setExclusiveZone(-1);
            lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            lsWin->setScope(QStringLiteral("tinexus-polkit"));
        }
#endif
        bridge.setWindow(window);
    }

    bridge.startRegistration();
    return app.exec();
}
