// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-launcher (Qt6)
// ============================================================================
#include "LauncherBridge.hpp"
#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtCore/QEvent>
#include <QtNetwork/QLocalSocket>
#include <QtNetwork/QLocalServer>
#include <common/RuntimePaths.hpp>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <iostream>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

namespace {
class WindowCloseFilter : public QObject {
public:
    explicit WindowCloseFilter(QQuickWindow* w) : m_win(w) {}
protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::Close) {
            ev->ignore();
            if (m_win) {
                QMetaObject::invokeMethod(m_win, "dismissLauncher", Qt::QueuedConnection);
            }
            return true;
        }
        return QObject::eventFilter(obj, ev);
    }
private:
    QQuickWindow* m_win{nullptr};
};
} // namespace

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("launcher");
    tinexus::log::info("tinexus-launcher starting (Qt6)...");

    tinexus::common::RuntimePaths::ensure_runtime_dir();
    if (!qEnvironmentVariableIsSet("XDG_RUNTIME_DIR") || qEnvironmentVariable("XDG_RUNTIME_DIR").isEmpty()) {
        qputenv("XDG_RUNTIME_DIR", QByteArray::fromStdString(tinexus::common::RuntimePaths::get_user_runtime_dir()));
    }
    const std::string socketPathStr =
        tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-launcher-single";
    const QString socketName = QString::fromStdString(socketPathStr);

    std::string lock_path = tinexus::common::RuntimePaths::get_app_lock_path("tinexus-launcher");
    int lock_fd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock_fd >= 0) {
        int res = ::flock(lock_fd, LOCK_EX | LOCK_NB);
        if (res != 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) {
            // Existing primary instance is running -> signal it via UNIX domain socket and exit
            int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (s >= 0) {
                struct sockaddr_un addr{};
                addr.sun_family = AF_UNIX;
                std::strncpy(addr.sun_path, socketPathStr.c_str(), sizeof(addr.sun_path) - 1);
                if (::connect(s, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                    const char* msg = "toggle\n";
                    ssize_t wres = ::write(s, msg, std::strlen(msg));
                    (void)wres;
                }
                ::close(s);
            }
            ::close(lock_fd);
            tinexus::log::info("[Launcher] Existing instance detected via flock; sent toggle request and exiting.");
            return 0;
        }
    }

    // Force Wayland platform and LayerShell integration
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-launcher"));
    app.setDesktopFileName(QStringLiteral("tinexus-launcher"));

    bool isDaemon = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--daemon" || std::string_view(argv[i]) == "--preheat") {
            isDaemon = true;
            break;
        }
    }

    QQuickWindow* window = nullptr;
    bool pendingToggle = false;

    // Bind single-instance control socket immediately after acquiring flock so early Ctrl+K
    // triggers during QML/desktop startup are queued cleanly instead of silently dropped.
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(socketName);
    if (server.listen(socketName)) {
        std::string full_path = server.fullServerName().toStdString();
        ::chmod(full_path.c_str(), 0600);
        tinexus::log::info("[Launcher] Listening early on socket '{}' (mode 0600)", full_path);

        QObject::connect(&server, &QLocalServer::newConnection, [&server, &window, &pendingToggle]() {
            while (auto* client = server.nextPendingConnection()) {
                auto processMessage = [client, &window, &pendingToggle]() {
                    QByteArray data = client->readAll();
                    if (data.contains("dismiss")) {
                        if (!window) {
                            pendingToggle = false;
                        } else if (window->isVisible() || window->property("isOpen").toBool()) {
                            QMetaObject::invokeMethod(window, "dismissLauncher", Qt::QueuedConnection);
                        }
                    } else if (data.contains("toggle")) {
                        if (!window) {
                            pendingToggle = !pendingToggle;
                            tinexus::log::info("[Launcher] Queued early toggle while QML initializes (pending={})", pendingToggle);
                        } else if (window->isVisible() && window->property("isOpen").toBool()) {
                            QMetaObject::invokeMethod(window, "dismissLauncher", Qt::QueuedConnection);
                        } else {
                            QMetaObject::invokeMethod(window, "openLauncher", Qt::QueuedConnection);
                            QMetaObject::invokeMethod(window, "raise", Qt::QueuedConnection);
                            QMetaObject::invokeMethod(window, "requestActivate", Qt::QueuedConnection);
                        }
                    }
                    client->disconnectFromServer();
                };

                if (client->bytesAvailable() > 0 || client->state() == QLocalSocket::UnconnectedState) {
                    processMessage();
                } else {
                    QObject::connect(client, &QLocalSocket::readyRead, processMessage);
                    QObject::connect(client, &QLocalSocket::disconnected, processMessage);
                }
            }
        });
    }

    tinexus::launcher::LauncherBridge bridge;

    QQmlApplicationEngine engine;
    auto* appIconProvider = new tinexus::common::ui::AppIconProvider();
    bridge.setAppIconProvider(appIconProvider);
    engine.addImageProvider(QStringLiteral("tinexus"), appIconProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/LauncherWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/launcher/qml/LauncherWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/launcher/qml/LauncherWindow.qml"),
        QStringLiteral("src/launcher/qml/LauncherWindow.qml"),
        QStringLiteral("/usr/share/tinexus/launcher/qml/LauncherWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate LauncherWindow.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object for launcher" << std::endl;
        return 1;
    }

    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) {
        return 1;
    }

    bridge.setLauncherWindow(window);
    auto* closeFilter = new WindowCloseFilter(window);
    window->installEventFilter(closeFilter);

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    auto* lsWin = LayerShellQt::Window::get(window);
    if (lsWin) {
        lsWin->setLayer(LayerShellQt::Window::LayerOverlay);
        lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
        lsWin->setScope("launcher");
        lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(
            LayerShellQt::Window::AnchorTop |
            LayerShellQt::Window::AnchorBottom |
            LayerShellQt::Window::AnchorLeft |
            LayerShellQt::Window::AnchorRight));
        // Full-screen overlay + ExclusiveZone=-1 allows backdrop blur & click-outside dismiss
        lsWin->setMargins(QMargins(0, 0, 0, 0));
        lsWin->setExclusiveZone(-1);
        tinexus::log::info("[Launcher] LayerShellQt initialized: Layer=Overlay, Anchors=All, MarginTop=0, ExclusiveZone=-1, Scope=launcher");
    } else {
        tinexus::log::warn("[Launcher] LayerShellQt::Window::get returned nullptr; running in standard window mode.");
    }
#endif

    // Note: window hide is gracefully performed by QML dismissTimer at the end of the spring animation.
    if (!isDaemon || pendingToggle) {
        window->show();
        window->raise();
        window->requestActivate();
    }
    return app.exec();
}
