// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-lock (Qt6 / Layer-shell / PAM)
// ============================================================================
#include "LockBridge.hpp"
#include "ExtSessionLockClient.hpp"
#include <common/logger.hpp>
#include <common/RuntimePaths.hpp>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtCore/QFileInfo>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <memory>
#include <vector>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("lock");
    tinexus::log::info("tinexus-lock starting (Qt6)...");

    const bool greeterMode = !qEnvironmentVariable("GREETD_SOCK").trimmed().isEmpty();
    for (int i = 1; i < argc; ++i) {
        if (QString::fromUtf8(argv[i]) == QStringLiteral("--greeter")) {
            tinexus::log::info("[lock] Launching in greetd greeter mode");
        }
    }

    // Single-instance guard (skip lock contention in dedicated greetd greeter session)
    tinexus::common::RuntimePaths::ensure_runtime_dir();
    int lock_fd = -1;
    if (!greeterMode) {
        std::string lock_path = tinexus::common::RuntimePaths::get_app_lock_path("tinexus-lock");
        lock_fd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (lock_fd >= 0) {
            int res = ::flock(lock_fd, LOCK_EX | LOCK_NB);
            if (res != 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) {
                tinexus::log::warn("[lock] tinexus-lock is already active; exiting secondary instance.");
                ::close(lock_fd);
                return 0;
            }
        }
    }

    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    if (!greeterMode) {
        // Software Qt Quick backend allows QQuickRenderControl to render LockWindow.qml
        // directly into QImage wl_shm buffers for native ext-session-lock-v1 on all GPUs.
        qputenv("QT_QUICK_BACKEND", "software");
        qputenv("QSG_RHI_BACKEND", "software");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    }
    QGuiApplication app(argc, argv);
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    app.setApplicationName(QStringLiteral("tinexus-lock"));
    app.setDesktopFileName(QStringLiteral("tinexus-lock"));

    tinexus::lock::LockBridge bridge;

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/LockWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/lock/qml/LockWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/lock/qml/LockWindow.qml"),
        QStringLiteral("src/lock/qml/LockWindow.qml"),
        QStringLiteral("/usr/share/tinexus/lock/qml/LockWindow.qml"),
        QStringLiteral("/usr/share/tinexus-lock/qml/LockWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate LockWindow.qml" << std::endl;
        return 1;
    }

    // Prefer native ext-session-lock-v1 in user lock mode (covers every wl_output including hotplug).
    std::unique_ptr<tinexus::lock::ExtSessionLockClient> extLock;
    if (!greeterMode) {
        extLock = std::make_unique<tinexus::lock::ExtSessionLockClient>(&bridge, qmlPath);
        if (extLock->connectAndProbe() && extLock->startLock()) {
            tinexus::log::info("[lock] Running with native ext-session-lock-v1 across {} output(s)",
                               extLock->outputCount());
            QObject::connect(&bridge, &tinexus::lock::LockBridge::unlockSuccess, [&app, &bridge, &extLock]() {
                const QString ctlSock = QString::fromStdString(
                    tinexus::common::RuntimePaths::get_runtime_dir() + "/lock-ctl.sock");
                QString err;
                if (!tinexus::lock::LockBridge::sendCompositorUnlockRequest(ctlSock, 1000, &err)) {
                    tinexus::log::error("[lock] Compositor unlock confirmation failed ({}); staying locked.",
                                        err.toStdString());
                    bridge.reportUnlockDenied(err);
                    return;
                }
                emit bridge.unlockApproved();
                extLock->unlockAndExit();
            });
            return app.exec();
        }
        extLock.reset();
        tinexus::log::info("[lock] Falling back to per-screen LayerShellQt lock windows");
    }

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    std::vector<QQuickWindow*> layerWindows;
    auto spawnLockWindowForScreen = [&](QScreen* scr, bool isPrimary) {
        if (!scr) return;
        QQmlComponent comp(&engine, QUrl::fromLocalFile(qmlPath));
        QObject* obj = comp.create(engine.rootContext());
        auto* window = qobject_cast<QQuickWindow*>(obj);
        if (!window) {
            if (obj) obj->deleteLater();
            return;
        }
        window->setScreen(scr);
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        auto* lsWin = LayerShellQt::Window::get(window);
        if (lsWin) {
            lsWin->setScreen(scr);
            lsWin->setLayer(LayerShellQt::Window::LayerOverlay);
            lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(LayerShellQt::Window::AnchorTop |
                                                                    LayerShellQt::Window::AnchorBottom |
                                                                    LayerShellQt::Window::AnchorLeft |
                                                                    LayerShellQt::Window::AnchorRight));
            lsWin->setExclusiveZone(-1);
            lsWin->setScope(QStringLiteral("tinexus-lock"));
            lsWin->setKeyboardInteractivity(isPrimary
                ? LayerShellQt::Window::KeyboardInteractivityExclusive
                : LayerShellQt::Window::KeyboardInteractivityNone);
        }
#endif
        window->show();
        if (isPrimary) {
            window->requestActivate();
            window->raise();
        }
        layerWindows.push_back(window);
    };

    const QList<QScreen*> screens = QGuiApplication::screens();
    QScreen* primaryScreen = QGuiApplication::primaryScreen();
    if (!screens.isEmpty()) {
        for (QScreen* s : screens) {
            spawnLockWindowForScreen(s, s == primaryScreen || screens.size() == 1);
        }
    }
    QObject::connect(&app, &QGuiApplication::screenAdded, [&](QScreen* s) {
        spawnLockWindowForScreen(s, false);
    });
    QObject::connect(&app, &QGuiApplication::screenRemoved, [&](QScreen* s) {
        for (auto it = layerWindows.begin(); it != layerWindows.end();) {
            if (*it && (*it)->screen() == s) {
                (*it)->close();
                (*it)->deleteLater();
                it = layerWindows.erase(it);
            } else {
                ++it;
            }
        }
    });

    if (layerWindows.empty()) {
        std::cerr << "FAIL: Failed to load root QML object for lockscreen" << std::endl;
        return 1;
    }

    QObject::connect(&bridge, &tinexus::lock::LockBridge::unlockSuccess, [&app, &bridge]() {
        if (bridge.isGreeterMode()) {
            tinexus::log::info("[lock] Greeter authentication successful — fading out greeter cleanly.");
            QTimer::singleShot(500, &app, &QGuiApplication::quit);
            return;
        }

        const QString ctlSock = QString::fromStdString(
            tinexus::common::RuntimePaths::get_runtime_dir() + "/lock-ctl.sock");
        QString err;
        if (!tinexus::lock::LockBridge::sendCompositorUnlockRequest(ctlSock, 1000, &err)) {
            tinexus::log::error("[lock] Compositor unlock confirmation failed ({}); staying locked.",
                                err.toStdString());
            bridge.reportUnlockDenied(err);
            return;
        }

        tinexus::log::info("[lock] Compositor confirmed unlock on '{}' — exiting lock screen.",
                           ctlSock.toStdString());
        emit bridge.unlockApproved();
        app.quit();
    });

    return app.exec();
}
