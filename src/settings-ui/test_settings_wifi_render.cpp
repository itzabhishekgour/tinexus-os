// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsBridge.hpp"
#include "settings/WifiManager.hpp"
#include <common/logger.hpp>
#include <common/version.hpp>
#include <common/DBusNames.hpp>
#include <common/RuntimePaths.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QFileInfo>
#include <QUrl>
#include <QImage>
#include <iostream>
#include <unistd.h>

int main(int argc, char* argv[]) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
        qputenv("QSG_RHI_BACKEND", "software");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-wifi-render"));
    app.setDesktopFileName(tinexus::common::dbus::qapp_id::Settings());

    std::cout << "[Visual Test (Qt6)] Initializing Wi-Fi Render Test..." << std::endl;

    tinexus::settings_ui::SettingsBridge bridge;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    if (qEnvironmentVariableIsSet("TINEXUS_SETTINGS_QML")) {
        qmlPath = qEnvironmentVariable("TINEXUS_SETTINGS_QML");
    } else {
        QString appDir = QCoreApplication::applicationDirPath();
        QStringList candidates = {
            appDir + QStringLiteral("/../src/settings-ui/qml/MainWindow.qml"),
            appDir + QStringLiteral("/../../src/settings-ui/qml/MainWindow.qml"),
            appDir + QStringLiteral("/../../../src/settings-ui/qml/MainWindow.qml"),
            appDir + QStringLiteral("/qml/MainWindow.qml"),
            QStringLiteral("/usr/share/tinexus/settings-ui/qml/MainWindow.qml"),
            QStringLiteral("src/settings-ui/qml/MainWindow.qml")
        };
        for (const auto& cand : candidates) {
            if (QFileInfo::exists(cand)) {
                qmlPath = cand;
                break;
            }
        }
    }

    if (qmlPath.isEmpty() || !QFileInfo::exists(qmlPath)) {
        std::cerr << "FAIL: Could not locate MainWindow.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object" << std::endl;
        return 1;
    }

    auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) {
        std::cerr << "FAIL: Root object is not a QQuickWindow" << std::endl;
        return 1;
    }

    window->show();

    const std::string outDir = tinexus::common::RuntimePaths::get_render_out_dir();
    if (outDir.empty()) {
        std::cerr << "FAIL: Could not prepare render output directory (set TINEXUS_RENDER_OUT_DIR or XDG_RUNTIME_DIR)" << std::endl;
        return 1;
    }

    auto grab_and_save = [&](const std::string& filename) -> bool {
        for (int i = 0; i < 8; ++i) {
            app.processEvents();
            usleep(25000);
        }
        QImage img = window->grabWindow();
        if (!img.isNull()) {
            const std::string outPath = outDir + "/" + filename;
            img.save(QString::fromStdString(outPath));
            std::cout << "[Visual Test (Qt6)] Successfully saved " << outPath
                      << " (" << img.width() << "x" << img.height() << ")" << std::endl;
            return true;
        } else {
            std::cerr << "FAIL: grabWindow returned null for " << filename << std::endl;
            return false;
        }
    };

    // 1. Render Network / Wi-Fi Page
    bridge.selectPage(3);
    bridge.triggerWifiScan();
    if (!grab_and_save("wifi_settings_network_page.png")) return 1;

    // 2. Render Wi-Fi Password Modal Dialog
    bridge.openWifiModal(QStringLiteral("Tinexus-TestNet-5G"));
    if (!grab_and_save("wifi_settings_modal_dialog.png")) return 1;
    bridge.closeWifiModal();

    // 3. Render Wi-Fi Details Popup showing live Protocol, band/channel & RX/TX link speed (KI-026)
    bridge.refreshNetworkInterfaces();
    for (int i = 0; i < 40; ++i) {
        app.processEvents();
        if (!bridge.wifiDetails().value(QStringLiteral("protocol")).toString().isEmpty()) {
            break;
        }
        usleep(50000);
    }
    if (auto* netPage = window->findChild<QQuickItem*>(QStringLiteral("networkPage"))) {
        const QVariantMap d = bridge.wifiDetails();
        const QString ssid = d.value(QStringLiteral("ssid")).toString().isEmpty()
            ? QStringLiteral("Connected Wi-Fi")
            : d.value(QStringLiteral("ssid")).toString();
        const QString sec = d.value(QStringLiteral("security")).toString();
        QMetaObject::invokeMethod(netPage, "openWifiDetails",
                                  Q_ARG(QVariant, ssid),
                                  Q_ARG(QVariant, sec),
                                  Q_ARG(QVariant, QString()),
                                  Q_ARG(QVariant, true),
                                  Q_ARG(QVariant, true));
        for (int i = 0; i < 16; ++i) {
            app.processEvents();
            usleep(25000);
        }
        if (!grab_and_save("wifi_settings_details_popup.png")) return 1;
    }

    std::cout << "=== Wi-Fi UI visual tests completed successfully! ===" << std::endl;
    return 0;
}
