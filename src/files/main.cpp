// ============================================================================
// main.cpp — tinexus-files (Qt6)
// ============================================================================
#include "FilesBridge.hpp"
#include "FileIconProvider.hpp"
#include <common/logger.hpp>
#include <common/ui/TinexusAppIconProvider.hpp>
#include <QtGui/QGuiApplication>
#include <QtGui/QImageReader>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickWindow>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtCore/QTimer>
#include <unordered_map>
#include <mutex>
#include <iostream>

namespace {
class FileThumbnailProvider final : public QQuickImageProvider {
public:
    FileThumbnailProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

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
    tinexus::log::set_component_name("files");
    tinexus::log::info("Starting tinexus-files (Qt6)...");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-files"));
    app.setDesktopFileName(QStringLiteral("tinexus-files"));

    QString targetPath;
    if (argc > 1) {
        targetPath = QString::fromUtf8(argv[1]);
    }

    tinexus::files::FilesBridge bridge(targetPath);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImageProvider(QStringLiteral("fileicon"), new tinexus::files::FileIconProvider());
    engine.addImageProvider(QStringLiteral("thumb"), new FileThumbnailProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    if (qEnvironmentVariableIsSet("TINEXUS_FILES_QML")) {
        qmlPath = qEnvironmentVariable("TINEXUS_FILES_QML");
    } else {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            // Production install targets
            appDir + QStringLiteral("/qml/FilesWindow.qml"),
            appDir + QStringLiteral("/../share/tinexus/files/qml/FilesWindow.qml"),
            QStringLiteral("/usr/share/tinexus/files/qml/FilesWindow.qml"),
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
            // Development worktree fallback only
            appDir + QStringLiteral("/../src/files/qml/FilesWindow.qml"),
            appDir + QStringLiteral("/../../src/files/qml/FilesWindow.qml"),
            QStringLiteral("src/files/qml/FilesWindow.qml"),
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
        tinexus::log::error("[files] Fatal: Could not locate FilesWindow.qml! Set TINEXUS_FILES_QML");
        std::cerr << "FAIL: Could not locate FilesWindow.qml" << std::endl;
        return 1;
    }

    tinexus::log::info("[files] Loading QML from: {}", qmlPath.toStdString());

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object for files" << std::endl;
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window) {
        window->show();
    }

    // Automated Test Hooks (Triggered only if specific test env vars are set)
    if (qEnvironmentVariableIsSet("TINEXUS_TRIGGER_TEST_CONFLICT")) {
        QTimer::singleShot(1000, [&bridge, targetPath]() {
            QString testSrc = targetPath + QStringLiteral("/report_q3.pdf");
            bridge.copyItem(testSrc);
            bridge.pasteItem(targetPath); // Causes real collision with existing report_q3.pdf!
        });
    }
    if (qEnvironmentVariableIsSet("TINEXUS_TRIGGER_TEST_SEARCH")) {
        QTimer::singleShot(800, [&bridge]() {
            bridge.startSearch(QStringLiteral("report"), true);
        });
    }
    if (qEnvironmentVariableIsSet("TINEXUS_TRIGGER_TEST_TABS")) {
        tinexus::log::info("[files] Test hook: TINEXUS_TRIGGER_TEST_TABS triggered");
        QTimer::singleShot(600, [&bridge]() {
            tinexus::log::info("[files] Test hook: creating tabs Documents & Projects");
            bridge.createTab(QStringLiteral("/tmp/test_tabs_view/Documents"));
            bridge.createTab(QStringLiteral("/tmp/test_tabs_view/Projects"));
            bridge.switchTab(1); // Set active to Documents
        });
    }

    return app.exec();
}
