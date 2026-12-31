// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-monitor (Qt6 / QML)
// ============================================================================
#include "MonitorBridge.hpp"
#include "MonitorIconProvider.hpp"
#include "SparklineItem.hpp"
#include <common/logger.hpp>
#include <common/RestoreClient.hpp>
#include <common/SingleInstance.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <iostream>

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("monitor");
    tinexus::log::info("Starting tinexus-monitor (Qt6)...");

    tinexus::common::SingleInstance singleInstance("tinexus-monitor");
    if (!singleInstance.is_primary()) {
        if (!tinexus::common::try_restore_app_via_compositor("tinexus-monitor")) {
            tinexus::common::SingleInstance::focus_app("tinexus-monitor");
        }
        return 0;
    }

    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-monitor"));
    app.setDesktopFileName(QStringLiteral("tinexus-monitor"));

    tinexus::monitor::MonitorBridge monitorBridge;

    QQmlApplicationEngine engine;
    qmlRegisterType<tinexus::monitor::SparklineItem>("TinexusMonitor", 1, 0, "SparklineGraph");
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("monitoricon"), new tinexus::monitor::MonitorIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("monitorBridge"), &monitorBridge);

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/MonitorWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/monitor/qml/MonitorWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/monitor/qml/MonitorWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../src/monitor/qml/MonitorWindow.qml"),
        QStringLiteral("src/monitor/qml/MonitorWindow.qml"),
        QStringLiteral("/usr/share/tinexus/monitor/qml/MonitorWindow.qml"),
        QStringLiteral("/usr/share/tinexus-monitor/qml/MonitorWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate MonitorWindow.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object for monitor" << std::endl;
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window) {
        window->show();
    }

    return app.exec();
}
