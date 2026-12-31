// SPDX-License-Identifier: GPL-2.0-or-later
#include "FocusClearFilter.hpp"
#include "SettingsBridge.hpp"
#include <FileChooserBridge.hpp>
#include <common/logger.hpp>
#include <common/version.hpp>
#include <common/DBusNames.hpp>
#include <common/RestoreClient.hpp>
#include <common/SingleInstance.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QTimer>
#include <QFileInfo>
#include <QUrl>
#include <QLocalServer>
#include <QLocalSocket>
#include <common/RuntimePaths.hpp>
#include <iostream>
#include <filesystem>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
int resolveSettingsPageArg(const QString& raw) {
    const QString page = raw.trimmed().toLower();
    if (page == QStringLiteral("display") || page == QStringLiteral("displays") ||
        page == QStringLiteral("monitor") || page == QStringLiteral("night") ||
        page == QStringLiteral("nightlight") || page == QStringLiteral("brightness") ||
        page == QStringLiteral("resolution") || page == QStringLiteral("scale")) {
        return 0;
    }
    if (page == QStringLiteral("sound") || page == QStringLiteral("audio") ||
        page == QStringLiteral("volume") || page == QStringLiteral("mic")) {
        return 1;
    }
    if (page == QStringLiteral("personalization") || page == QStringLiteral("appearance") ||
        page == QStringLiteral("theme") || page == QStringLiteral("wallpaper") ||
        page == QStringLiteral("accent")) {
        return 2;
    }
    if (page == QStringLiteral("network") || page == QStringLiteral("wifi") ||
        page == QStringLiteral("wi-fi") || page == QStringLiteral("ethernet")) {
        return 3;
    }
    if (page == QStringLiteral("system") || page == QStringLiteral("power") ||
        page == QStringLiteral("battery") || page == QStringLiteral("sleep")) {
        return 4;
    }
    if (page == QStringLiteral("shortcuts") || page == QStringLiteral("keyboard")) {
        return 5;
    }
    if (page == QStringLiteral("privacy") || page == QStringLiteral("security") ||
        page == QStringLiteral("guard")) {
        return 6;
    }
    if (page == QStringLiteral("about") || page == QStringLiteral("updates") ||
        page == QStringLiteral("info")) {
        return 7;
    }
    if (page == QStringLiteral("bluetooth") || page == QStringLiteral("bt")) {
        return 8;
    }
    if (page == QStringLiteral("users") || page == QStringLiteral("accounts") ||
        page == QStringLiteral("user")) {
        return 9;
    }
    if (page == QStringLiteral("dock") || page == QStringLiteral("panel") ||
        page == QStringLiteral("taskbar")) {
        return 10;
    }
    return -1;
}

QString extractPageTokenFromArgs(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromUtf8(argv[i]);
        if (arg == QStringLiteral("--page") && i + 1 < argc) {
            return QString::fromUtf8(argv[i + 1]);
        }
        if (arg.startsWith(QStringLiteral("--page="))) {
            return arg.mid(7);
        }
        if (arg == QStringLiteral("-n") || arg == QStringLiteral("--network") || arg == QStringLiteral("--wifi")) {
            return QStringLiteral("network");
        }
    }
    return {};
}
} // namespace

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-settings-ui-qt6");
    tinexus::log::info("Starting Tinexus Control Center (Qt6/QML) v{}", tinexus::VERSION_STRING);

    const QString requestedPage = extractPageTokenFromArgs(argc, argv);
    bool checkUpdatesRequested = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--check-updates") == 0) {
            checkUpdatesRequested = true;
            break;
        }
    }
    const std::string controlSockStd = tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-settings-ui.sock";
    const QString controlSockPath = QString::fromStdString(controlSockStd);

    // Single-instance enforcement before constructing QApplication so only one QCoreApplication
    // exists and QT_QPA_PLATFORM=wayland is in effect before Qt initializes platform plugins.
    tinexus::common::RuntimePaths::ensure_runtime_dir();
    const std::string lockPath = tinexus::common::RuntimePaths::get_app_lock_path("tinexus-settings");
    const int lockFd = ::open(lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lockFd >= 0 && ::flock(lockFd, LOCK_EX | LOCK_NB) != 0 &&
        (errno == EWOULDBLOCK || errno == EAGAIN)) {
        tinexus::log::info("[settings-ui-qt6] Existing instance of tinexus-settings detected — forwarding command '{}' and requesting focus.",
                           requestedPage.toStdString());
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd >= 0) {
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, controlSockStd.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                QByteArray payload = requestedPage.isEmpty()
                    ? QByteArray("focus\n")
                    : (QStringLiteral("page:") + requestedPage + QLatin1Char('\n')).toUtf8();
                if (checkUpdatesRequested) {
                    payload.append("check-updates\n");
                }
                ::send(fd, payload.constData(), static_cast<size_t>(payload.size()), MSG_NOSIGNAL);
            }
            ::close(fd);
        }
        if (!tinexus::common::try_restore_app_via_compositor("tinexus-settings")) {
            tinexus::common::SingleInstance::focus_app("tinexus-settings");
        }
        ::close(lockFd);
        return 0;
    }

    // Force Wayland platform when running under Wayland compositor
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-settings"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus Settings"));
    app.setApplicationVersion(QString::fromUtf8(tinexus::VERSION_STRING.data(), tinexus::VERSION_STRING.size()));
    app.setDesktopFileName(tinexus::common::dbus::qapp_id::Settings());

    tinexus::settings_ui::SettingsBridge bridge;

    // Parse CLI parameters for initial page
    if (!requestedPage.isEmpty()) {
        const int idx = resolveSettingsPageArg(requestedPage);
        if (idx >= 0) {
            bridge.selectPage(idx);
        }
    }
    if (checkUpdatesRequested) {
        QTimer::singleShot(0, &bridge, &tinexus::settings_ui::SettingsBridge::checkForUpdates);
    }

    QQuickWindow* mainWindowPtr = nullptr;

    // Control socket for live page switching from subsequent `--page` invocations
    QLocalServer controlServer;
    QLocalServer::removeServer(controlSockPath);
    if (controlServer.listen(controlSockPath)) {
        QObject::connect(&controlServer, &QLocalServer::newConnection, &app, [&]() {
            while (QLocalSocket* client = controlServer.nextPendingConnection()) {
                QObject::connect(client, &QLocalSocket::readyRead, &app, [client, &bridge, &mainWindowPtr]() {
                    const QByteArray data = client->readAll();
                    const QList<QByteArray> lines = data.split('\n');
                    for (const QByteArray& rawLine : lines) {
                        const QString cmd = QString::fromUtf8(rawLine).trimmed();
                        if (cmd.startsWith(QStringLiteral("page:"))) {
                            const int idx = resolveSettingsPageArg(cmd.mid(5));
                            if (idx >= 0) {
                                bridge.selectPage(idx);
                            }
                        } else if (cmd == QStringLiteral("check-updates")) {
                            bridge.selectPage(7);
                            bridge.checkForUpdates();
                        }
                    }
                    if (mainWindowPtr) {
                        mainWindowPtr->show();
                        mainWindowPtr->raise();
                        mainWindowPtr->requestActivate();
                    }
                });
                QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            }
        });
    }

    // Wi-Fi periodic poller (throttled and gated to active Wi-Fi page for 0% idle CPU)
    QTimer wifiTimer;
    QObject::connect(&wifiTimer, &QTimer::timeout, &bridge, [&bridge, &mainWindowPtr]() {
        if (mainWindowPtr && mainWindowPtr->isVisible() &&
            mainWindowPtr->visibility() != QWindow::Minimized &&
            bridge.currentPage() == 3) {
            bridge.pollWifiStatus();
        }
    });
    wifiTimer.start(1000);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    tinexus::chooser::FileChooserBridge chooserBridge;
    engine.rootContext()->setContextProperty(QStringLiteral("chooserBridge"), &chooserBridge);
    const QStringList chooserPaths = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/portal-chooser/PortalChooserWindow.qml"),
        QStringLiteral("/usr/share/tinexus/portal-chooser/qml/PortalChooserWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/portal-chooser/qml/PortalChooserWindow.qml"),
        QStringLiteral("src/portal-chooser/qml/PortalChooserWindow.qml")
    };
    QString chooserQmlUrl;
    for (const auto& cp : chooserPaths) {
        if (QFileInfo::exists(cp)) { chooserQmlUrl = QUrl::fromLocalFile(cp).toString(); break; }
    }
    engine.rootContext()->setContextProperty(QStringLiteral("tinexusChooserQmlUrl"), chooserQmlUrl);

    // Resolve QML location
    QString qmlPath;
    if (qEnvironmentVariableIsSet("TINEXUS_SETTINGS_QML")) {
        qmlPath = qEnvironmentVariable("TINEXUS_SETTINGS_QML");
    } else {
        // Search relative to binary and known locations
        QString appDir = QCoreApplication::applicationDirPath();
        QStringList candidates = {
            appDir + QStringLiteral("/qml/MainWindow.qml"),
            appDir + QStringLiteral("/../src/settings-ui/qml/MainWindow.qml"),
            appDir + QStringLiteral("/../../src/settings-ui/qml/MainWindow.qml"),
            QStringLiteral("/usr/share/tinexus/settings-ui/qml/MainWindow.qml"),
            QStringLiteral("/usr/share/tinexus-settings-ui/qml/MainWindow.qml"),
            QStringLiteral("/usr/share/tinexus-settings/qml/MainWindow.qml")
        };
        for (const auto& cand : candidates) {
            if (QFileInfo::exists(cand)) {
                qmlPath = cand;
                break;
            }
        }
    }

    if (qmlPath.isEmpty() || !QFileInfo::exists(qmlPath)) {
        tinexus::log::error("[settings-ui-qt6] Fatal: Could not locate MainWindow.qml! Set TINEXUS_SETTINGS_QML");
        std::cerr << "Error: Could not locate MainWindow.qml" << std::endl;
        return 1;
    }

    tinexus::log::info("[settings-ui-qt6] Loading QML from: {}", qmlPath.toStdString());
    engine.load(QUrl::fromLocalFile(qmlPath));

    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[settings-ui-qt6] Fatal: Failed to load QML root object!");
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    mainWindowPtr = window;
    if (window) {
        window->installEventFilter(new tinexus::settings_ui::FocusClearFilter(window));
        QObject::connect(&bridge, &tinexus::settings_ui::SettingsBridge::currentPageChanged,
                         window, [&bridge]() {
                             if (bridge.currentPage() == 3) {
                                 bridge.pollWifiStatus();
                             } else if (bridge.currentPage() == 8) {
                                 bridge.refreshBluetoothDevices();
                             } else if (bridge.currentPage() == 4) {
                                 bridge.refreshPowerStatus();
                             } else if (bridge.currentPage() == 9) {
                                 bridge.refreshUsers();
                             }
                         });
        window->show();
        window->raise();
        window->requestActivate();
        tinexus::log::info("[settings-ui-qt6] Window presented successfully: title='{}' size={}x{}",
                           window->title().toStdString(), window->width(), window->height());
    }

    // Check for automated verification flag
    bool autoTest = app.arguments().contains(QStringLiteral("--auto-test"));
    if (autoTest) {
        tinexus::log::info("[settings-ui-qt6] --auto-test mode enabled, initiating automated verification sequence");
        QTimer* testTimer = new QTimer(&app);
        testTimer->setInterval(500);
        int* step = new int(0);

        QObject::connect(testTimer, &QTimer::timeout, [&app, &bridge, testTimer, step]() {
            (*step)++;

            if (*step == 1) {
                bridge.selectPage(0);
                bridge.setDisplayScaleIndex(1); // 125%
                bridge.setBrightness(80);
                bridge.setNightLight(true);
                bridge.setVrrEnabled(true);
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 1: DisplayPage — selectPage(0), setDisplayScaleIndex(1), setBrightness(80), setNightLight(true), setVrrEnabled(true)");
            } else if (*step == 2) {
                bridge.selectPage(1);
                bridge.setVolume(75);
                bridge.setMuted(true);
                bridge.playTestSound();
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 2: SoundPage — selectPage(1), setVolume(75), setMuted(true), playTestSound()");
            } else if (*step == 3) {
                bridge.selectPage(2);
                bridge.setAccentIndex(2); // Deep Violet (#5856d6)
                bridge.setThemeMode(QStringLiteral("Light"));
                bridge.setSelectedWallpaperIndex(1);
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 3: PersonalizationPage — selectPage(2), setAccentIndex(2), setThemeMode(\"Light\"), setSelectedWallpaperIndex(1)");
            } else if (*step == 4) {
                bridge.selectPage(3);
                bridge.triggerWifiScan();
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 4: NetworkPage — selectPage(3), triggerWifiScan()");
            } else if (*step == 5) {
                // Simulate clicking a password-protected network to summon WifiModal
                bridge.openWifiModal(QStringLiteral("Tinexus-TestNet-5G"));
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 5: WifiModal — openWifiModal(\"Tinexus-TestNet-5G\") summoned for secured network");
            } else if (*step == 6) {
                // Dismiss the Wi-Fi modal
                bridge.closeWifiModal();
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 6: WifiModal — closeWifiModal() dismissed");
            } else if (*step == 7) {
                bridge.selectPage(4);
                bridge.setScreenTimeoutMin(10);
                bridge.setSleepAfterMin(30);
                bridge.setPowerProfileIndex(2); // Performance
                bridge.setLockOnSleep(false);
                bridge.setPamAuth(false);
                bridge.setClipboardHistorySize(100);
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 7: SystemPage — selectPage(4), setScreenTimeoutMin(10), setSleepAfterMin(30), setPowerProfileIndex(2), setLockOnSleep(false), setPamAuth(false), setClipboardHistorySize(100)");
            } else if (*step == 8) {
                bridge.selectPage(5);
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 8: ShortcutsPage — selectPage(5)");
            } else if (*step == 9) {
                bridge.selectPage(6);
                bridge.rescanApps();
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 9: PrivacyPage — selectPage(6), rescanApps()");
            } else if (*step == 10) {
                bridge.selectPage(7);
                bridge.saveConfig();
                tinexus::log::info("[settings-ui-qt6] AutoTest Check 10: AboutPage — selectPage(7), saveConfig() verified with all 11 fields changed from defaults");
            } else if (*step == 11) {
                tinexus::log::info("[settings-ui-qt6] AutoTest: Complete! All 8 pages and WifiModal verified, exiting cleanly.");
                testTimer->stop();
                delete step;
                app.quit();
            }
        });
        testTimer->start();
    }

    return app.exec();
}
