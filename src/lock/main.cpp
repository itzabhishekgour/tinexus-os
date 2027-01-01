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
#include <wayland-client.h>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

namespace {

bool probe_ext_session_lock_available() {
    struct wl_display* dpy = wl_display_connect(nullptr);
    if (!dpy) return false;
    bool found = false;
    static const struct wl_registry_listener kProbeListener = {
        .global = [](void* data, struct wl_registry*, uint32_t, const char* iface, uint32_t) {
            if (iface && std::strcmp(iface, "ext_session_lock_manager_v1") == 0) {
                *static_cast<bool*>(data) = true;
            }
        },
        .global_remove = [](void*, struct wl_registry*, uint32_t) {},
    };
    if (struct wl_registry* reg = wl_display_get_registry(dpy)) {
        wl_registry_add_listener(reg, &kProbeListener, &found);
        if (wl_display_roundtrip(dpy) < 0) {
            found = false;
        }
        wl_registry_destroy(reg);
    }
    wl_display_disconnect(dpy);
    return found;
}

} // namespace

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

    const bool useOffscreenExtLock = !greeterMode && probe_ext_session_lock_available();
    if (useOffscreenExtLock) {
        // Offscreen QPA prevents QQuickWindow::show() from creating any stray xdg_toplevel/X11
        // window while software Qt Quick renders the real LockWindow.qml (JellyFluid) into
        // QImage buffers for ext-session-lock-v1 wl_shm commits on every GPU/VM/Pixman stack.
        // Note: QSG_RHI_BACKEND="software" is invalid in Qt 6 and triggers a failing QRhiGles2
        // fallback; QQuickWindow::setGraphicsApi(Software) uses the non-QRhi software renderer.
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_QUICK_BACKEND", "software");
        qunsetenv("QSG_RHI_BACKEND");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    } else {
        qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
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
    if (useOffscreenExtLock) {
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
