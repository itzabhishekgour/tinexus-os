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
    // Force offscreen and software RHI for reliable headless rendering in container/CI
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
        qputenv("QSG_RHI_BACKEND", "software");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-settings-render"));
    app.setDesktopFileName(tinexus::common::dbus::qapp_id::Settings());

    std::cout << "=== Tinexus Settings UI Visual Test Suite (Qt6) ===" << std::endl;

    tinexus::settings_ui::SettingsBridge bridge;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    // Locate QML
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

    auto save_page = [&](const std::string& name1, const std::string& name2) -> bool {
        for (int i = 0; i < 8; ++i) {
            app.processEvents();
            usleep(25000); // 25ms settling per step
        }
        QImage img = window->grabWindow();
        if (!img.isNull()) {
            const std::string outPath1 = outDir + "/" + name1;
            const std::string outPath2 = outDir + "/" + name2;
            img.save(QString::fromStdString(outPath1));
            img.save(QString::fromStdString(outPath2));
            std::cout << "[Visual Test (Qt6)] Successfully saved " << outPath1 << " and " << outPath2
                      << " (" << img.width() << "x" << img.height() << ")" << std::endl;
            return true;
        } else {
            std::cerr << "FAIL: grabWindow returned null for " << name1 << std::endl;
            return false;
        }
    };

    // 1. Display Page (Current Theme + Light/Compact checks if requested)
    if (qEnvironmentVariableIsSet("TINEXUS_RENDER_PROXY")) {
        auto* netPage = window->findChild<QObject*>(QStringLiteral("networkPage"));
        if (!netPage) {
            bridge.selectPage(3);
            for (int i = 0; i < 20; ++i) { app.processEvents(); usleep(25000); }
            netPage = window->findChild<QObject*>(QStringLiteral("networkPage"));
        }
        if (!netPage) {
            std::cerr << "FAIL: Could not find networkPage" << std::endl;
            return 1;
        }
        auto settleProxy = [&]() {
            for (int i = 0; i < 30; ++i) { app.processEvents(); usleep(25000); }
        };

        bridge.selectPage(3);
        bridge.setThemeMode(QStringLiteral("dark"));
        settleProxy();
        if (!save_page("settings_network_proxy_root_dark.png", "settings_network_proxy_root_dark_copy.png")) return 1;

        QMetaObject::invokeMethod(netPage, "openProxySubPage");
        settleProxy();
        if (QObject* manualBtn = window->findChild<QObject*>(QStringLiteral("proxyModeManualBtn"))) {
            Q_UNUSED(manualBtn);
        }
        if (!save_page("settings_proxy_subpage_off_dark.png", "settings_proxy_subpage_off_dark_copy.png")) return 1;

        // Scroll to bottom & switch to Manual via draftMode property on StackView currentItem
        if (auto* stack = netPage->findChild<QObject*>(QString(), Qt::FindDirectChildrenOnly)) {
            Q_UNUSED(stack);
        }
        for (QObject* obj : netPage->findChildren<QObject*>()) {
            if (obj->property("draftMode").isValid()) {
                obj->setProperty("draftMode", QStringLiteral("manual"));
                obj->setProperty("draftHttpHost", QStringLiteral("proxy.campus.edu"));
                obj->setProperty("draftHttpPort", QStringLiteral("3128"));
                obj->setProperty("draftHttpsHost", QStringLiteral("proxy.campus.edu"));
                obj->setProperty("draftHttpsPort", QStringLiteral("3128"));
                obj->setProperty("draftBypass", QStringLiteral("localhost,127.0.0.1,::1"));
                break;
            }
        }
        settleProxy();
        if (!save_page("settings_proxy_subpage_manual_dark.png", "settings_proxy_subpage_manual_dark_copy.png")) return 1;

        bridge.setThemeMode(QStringLiteral("light"));
        settleProxy();
        if (!save_page("settings_proxy_subpage_manual_light.png", "settings_proxy_subpage_manual_light_copy.png")) return 1;

        // Capture scrolled-down view of notes in light mode
        for (QObject* obj : netPage->findChildren<QObject*>()) {
            if (obj->property("draftMode").isValid()) {
                if (QObject* flickObj = obj->property("contentItem").value<QObject*>()) {
                    flickObj->setProperty("contentY", 360);
                }
                break;
            }
        }
        settleProxy();
        if (!save_page("settings_proxy_subpage_notes_light.png", "settings_proxy_subpage_notes_light_copy.png")) return 1;

        std::cout << "=== Proxy visual test suite completed! ===" << std::endl;
        return 0;
    }

    if (qEnvironmentVariableIsSet("TINEXUS_RENDER_DATETIME")) {
        auto* dt = bridge.dateTimeController();
        auto* dtPage = window->findChild<QObject*>(QStringLiteral("dateTimePage"));
        if (!dt || !dtPage) {
            std::cerr << "FAIL: Could not find dateTimeController or dateTimePage" << std::endl;
            return 1;
        }
        bridge.selectPage(11);
        bridge.setThemeMode(QStringLiteral("dark"));
        for (int i = 0; i < 65; ++i) { app.processEvents(); usleep(50000); }

        auto settleDt = [&]() {
            for (int i = 0; i < 30; ++i) { app.processEvents(); usleep(25000); }
        };

        // 1) Automatic ON (synchronized, 12-hour format)
        dt->applyRenderTestState(QStringLiteral("Asia/Kolkata"), true, true,
                                 QStringLiteral("Dec 24, 2026 6:05:10 PM"),
                                 QStringLiteral("ntp.ubuntu.com"),
                                 QString(), false, QString());
        dtPage->setProperty("timezonePickerOpen", false);
        settleDt();
        if (!save_page("datetime_auto_on.png", "datetime_auto_on_copy.png")) return 1;

        // 2) Automatic OFF (manual controls enabled, 24-hour format)
        dt->applyRenderTestState(QStringLiteral("Asia/Kolkata"), false, false,
                                 QStringLiteral("Dec 24, 2026 18:05:10"),
                                 QString(), QString(), true, QString());
        dtPage->setProperty("timezonePickerOpen", false);
        settleDt();
        if (!save_page("datetime_auto_off.png", "datetime_auto_off_copy.png")) return 1;

        // 3) Timezone picker open & searched
        dt->applyRenderTestState(QStringLiteral("Etc/UTC"), true, true,
                                 QStringLiteral("Dec 24, 2026 12:35:10 PM"),
                                 QStringLiteral("ntp.ubuntu.com"),
                                 QString(), false, QStringLiteral("Kolkata"));
        dtPage->setProperty("timezonePickerOpen", true);
        settleDt();
        // Scroll down slightly so the open timezone picker is clearly visible
        if (auto* flick = dtPage->findChild<QObject*>(QStringLiteral("contentItem"))) {
            Q_UNUSED(flick);
        }
        if (QObject* flickObj = dtPage->property("contentItem").value<QObject*>()) {
            flickObj->setProperty("contentY", 170);
        }
        settleDt();
        if (!save_page("datetime_tz_picker.png", "datetime_tz_picker_copy.png")) return 1;

        // 4) Sync error / offline state (Dark)
        dt->applyRenderTestState(QStringLiteral("Asia/Kolkata"), true, false,
                                 QStringLiteral("Not yet synced"),
                                 QString(),
                                 QStringLiteral("Offline — connect to a network to synchronize the clock."),
                                 false, QString());
        dtPage->setProperty("timezonePickerOpen", false);
        if (QObject* flickObj = dtPage->property("contentItem").value<QObject*>()) {
            flickObj->setProperty("contentY", 0);
        }
        settleDt();
        if (!save_page("datetime_sync_error.png", "datetime_sync_error_copy.png")) return 1;

        // 5) Automatic ON (Light theme check)
        bridge.setThemeMode(QStringLiteral("light"));
        for (int i = 0; i < 65; ++i) { app.processEvents(); usleep(50000); }
        dt->applyRenderTestState(QStringLiteral("Asia/Kolkata"), true, true,
                                 QStringLiteral("Dec 24, 2026 18:05:10"),
                                 QStringLiteral("ntp.ubuntu.com"),
                                 QString(), true, QString());
        settleDt();
        if (!save_page("datetime_auto_on_light.png", "datetime_auto_on_light_copy.png")) return 1;

        std::cout << "=== Date & Time visual test suite completed! ===" << std::endl;
        return 0;
    }

    bridge.selectPage(0);
    if (!save_page("settings_display_page.png", "setting_display_page.png")) return 1;

    if (qEnvironmentVariableIsSet("TINEXUS_RENDER_VARIANTS")) {
        const bool origDark = bridge.darkMode();
        auto settleToastAndCapture = [&](const std::string& n1, const std::string& n2) -> bool {
            for (int i = 0; i < 65; ++i) {
                app.processEvents();
                usleep(50000);
            }
            return save_page(n1, n2);
        };

        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_display_light.png", "setting_display_light.png")) return 1;

        if (QObject* combo = window->findChild<QObject*>(QStringLiteral("resolutionComboBox"))) {
            if (QObject* popupObj = combo->property("popup").value<QObject*>()) {
                QMetaObject::invokeMethod(popupObj, "open");
                if (!save_page("settings_display_dropdown.png", "setting_display_dropdown.png")) return 1;
                QMetaObject::invokeMethod(popupObj, "close");
            }
        }

        window->resize(740, 480);
        if (!save_page("settings_display_compact.png", "setting_display_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_display_dark.png", "setting_display_dark.png")) return 1;

        // 2b. Appearance Variants (Light, Dark, Compact, Wallpaper Picker Modal)
        bridge.selectPage(2);
        if (!settleToastAndCapture("settings_appearance_dark.png", "setting_appearance_dark.png")) return 1;

        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_appearance_light.png", "setting_appearance_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_appearance_compact.png", "setting_appearance_compact.png")) return 1;

        window->resize(880, 560);
        bridge.pickWallpaperFile();
        if (!save_page("settings_appearance_picker.png", "setting_appearance_picker.png")) return 1;
        bridge.closeWallpaperPicker();

        // 2c. Sound Variants (Light, Dark, Compact)
        bridge.selectPage(1);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_sound_light.png", "setting_sound_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_sound_compact.png", "setting_sound_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_sound_dark.png", "setting_sound_dark.png")) return 1;

        // 2d. RestInTray Variants (Light, Dark, Compact)
        bridge.selectPage(10);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_restintray_light.png", "setting_restintray_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_restintray_compact.png", "setting_restintray_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_restintray_dark.png", "setting_restintray_dark.png")) return 1;

        // 2e. Battery & Power Variants (Light, Dark, Compact)
        bridge.selectPage(4);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_power_light.png", "setting_power_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_power_compact.png", "setting_power_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_power_dark.png", "setting_power_dark.png")) return 1;

        // 2f. Keyboard Shortcuts Variants (Light, Dark, Compact)
        bridge.selectPage(5);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_keyboard_light.png", "setting_keyboard_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_keyboard_compact.png", "setting_keyboard_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_keyboard_dark.png", "setting_keyboard_dark.png")) return 1;

        // 2g. Network Variants (Wi-Fi Slot 0 Left + Ethernet Slot 1 Right in Light, Dark, Compact)
        bridge.selectPage(3);
        bridge.setThemeMode(QStringLiteral("light"));
        if (QObject* netPage = window->findChild<QObject*>(QStringLiteral("networkPage"))) {
            QMetaObject::invokeMethod(netPage, "setNetworkSlot", Q_ARG(QVariant, 0));
        }
        if (!settleToastAndCapture("settings_network_wifi_light.png", "setting_network_wifi_light.png")) return 1;

        if (QObject* netPage = window->findChild<QObject*>(QStringLiteral("networkPage"))) {
            QMetaObject::invokeMethod(netPage, "setNetworkSlot", Q_ARG(QVariant, 1));
            if (!save_page("settings_network_eth_light.png", "setting_network_eth_light.png")) return 1;
        }

        window->resize(740, 480);
        if (!save_page("settings_network_eth_compact.png", "setting_network_eth_compact.png")) return 1;
        if (QObject* netPage = window->findChild<QObject*>(QStringLiteral("networkPage"))) {
            QMetaObject::invokeMethod(netPage, "setNetworkSlot", Q_ARG(QVariant, 0));
            if (!save_page("settings_network_wifi_compact.png", "setting_network_wifi_compact.png")) return 1;
        }

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_network_wifi_dark.png", "setting_network_wifi_dark.png")) return 1;
        if (QObject* netPage = window->findChild<QObject*>(QStringLiteral("networkPage"))) {
            QMetaObject::invokeMethod(netPage, "setNetworkSlot", Q_ARG(QVariant, 1));
            if (!save_page("settings_network_eth_dark.png", "setting_network_eth_dark.png")) return 1;
            const auto eths = bridge.ethernetDevices();
            if (!eths.isEmpty()) {
                QMetaObject::invokeMethod(netPage, "openEthernetDetails", Q_ARG(QVariant, eths.first()));
                if (!save_page("settings_network_properties_modal.png", "setting_network_properties_modal.png")) return 1;
                QMetaObject::invokeMethod(netPage, "closeDetailsPopup");
            }
            QMetaObject::invokeMethod(netPage, "setNetworkSlot", Q_ARG(QVariant, 0));
        }

        // 2h. Bluetooth Variants (Light, Dark, Compact)
        bridge.selectPage(8);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_bluetooth_light.png", "setting_bluetooth_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_bluetooth_compact.png", "setting_bluetooth_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_bluetooth_dark.png", "setting_bluetooth_dark.png")) return 1;

        // 2i. Users & Accounts Variants (Light, Dark, Compact)
        bridge.selectPage(9);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_users_light.png", "setting_users_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_users_compact.png", "setting_users_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_users_dark.png", "setting_users_dark.png")) return 1;

        // 2j. Privacy & Security Variants (Light, Dark, Compact)
        bridge.selectPage(6);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_privacy_light.png", "setting_privacy_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_privacy_compact.png", "setting_privacy_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_privacy_dark.png", "setting_privacy_dark.png")) return 1;

        // 2k. General / About Variants (Light, Dark, Compact)
        bridge.selectPage(7);
        bridge.setThemeMode(QStringLiteral("light"));
        if (!settleToastAndCapture("settings_general_light.png", "setting_general_light.png")) return 1;

        window->resize(740, 480);
        if (!save_page("settings_general_compact.png", "setting_general_compact.png")) return 1;

        window->resize(880, 560);
        bridge.setThemeMode(QStringLiteral("dark"));
        if (!settleToastAndCapture("settings_general_dark.png", "setting_general_dark.png")) return 1;

        bridge.setThemeMode(origDark ? QStringLiteral("dark") : QStringLiteral("light"));
        bridge.selectPage(0);
    }

    // 1b. Sound Page
    bridge.selectPage(1);
    if (!save_page("settings_sound_page.png", "setting_sound_page.png")) return 1;

    // 2. Personalization Page
    bridge.selectPage(2);
    if (!save_page("settings_personalization_page.png", "setting_personalization_page.png")) return 1;

    // 3. Network / Wi-Fi Page
    bridge.selectPage(3);
    bridge.triggerWifiScan();
    if (!save_page("settings_network_wifi_page.png", "setting_network_wifi_page.png")) return 1;

    // 4. Wi-Fi Password Modal Dialog
    bridge.openWifiModal(QStringLiteral("Tinexus-5G-Ultra"));
    if (!save_page("settings_wifi_modal_open.png", "setting_wifi_modal_open.png")) return 1;
    bridge.closeWifiModal();

    // 5. System & Power Page
    bridge.selectPage(4);
    if (!save_page("settings_system_page.png", "setting_system_page.png")) return 1;

    // 6. Keyboard Shortcuts Page
    bridge.selectPage(5);
    if (!save_page("settings_shortcuts_page.png", "setting_shortcuts_page.png")) return 1;

    // 7. Privacy & Security Page
    bridge.selectPage(6);
    if (!save_page("settings_privacy_page.png", "setting_privacy_page.png")) return 1;

    // 8. About Page
    bridge.selectPage(7);
    if (!save_page("settings_about_page.png", "setting_about_page.png")) return 1;

    std::cout << "=== All 8 Settings UI visual tests completed successfully! ===" << std::endl;
    return 0;
}
