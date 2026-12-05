// ============================================================================
// desktop_main.cpp — tinexus-desktop (~/Desktop Icons Layer on LayerBottom)
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include <common/logger.hpp>
#include <common/ui/TinexusAppIconProvider.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QImageReader>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickWindow>
#ifdef TINEXUS_HAS_LAYER_SHELL
#include <LayerShellQt/Window>
#endif
#include <iostream>
#include <mutex>
#include <unordered_map>

namespace {
class DesktopThumbnailProvider final : public QQuickImageProvider {
public:
    DesktopThumbnailProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        const QString filePath = QUrl::fromPercentEncoding(id.toUtf8());
        if (filePath.isEmpty()) return {};
        const QSize target = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                                 ? QSize(std::min(requestedSize.width(), 256), std::min(requestedSize.height(), 256))
                                 : QSize(128, 128);
        const QString key = filePath + QLatin1Char('@') + QString::number(target.width()) + QLatin1Char('x') + QString::number(target.height());
        {
            std::lock_guard<std::mutex> lock(m_mu);
            auto it = m_cache.find(key.toStdString());
            if (it != m_cache.end()) {
                if (size) *size = it->second.size();
                return it->second;
            }
        }
        QImageReader reader(filePath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && orig.width() > 0 && orig.height() > 0) {
            reader.setScaledSize(orig.scaled(target, Qt::KeepAspectRatio));
        } else {
            reader.setScaledSize(target);
        }
        QImage img = reader.read();
        if (img.isNull()) return {};
        if (size) *size = img.size();
        {
            std::lock_guard<std::mutex> lock(m_mu);
            if (m_cache.size() >= 128) m_cache.clear();
            m_cache.emplace(key.toStdString(), img);
        }
        return img;
    }
private:
    std::mutex m_mu;
    std::unordered_map<std::string, QImage> m_cache;
};
} // namespace

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("desktop");
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
        qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    }
    tinexus::log::info("Starting tinexus-desktop (~/Desktop layer)...");

    QGuiApplication app(argc, argv);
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
    engine.addImageProvider(QStringLiteral("thumb"), new DesktopThumbnailProvider());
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
            }
        }
#endif
        window->show();
    }

    return app.exec();
}
