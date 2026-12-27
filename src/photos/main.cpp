// SPDX-License-Identifier: GPL-2.0-or-later
#include "PhotosBridge.hpp"
#include <FileChooserBridge.hpp>

#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <common/version.hpp>

#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QUrl>
#include <QVector>

static QString findPhotosQmlPath() {
    if (const QByteArray env = qgetenv("TINEXUS_PHOTOS_QML"); !env.isEmpty()) {
        const QString p = QString::fromUtf8(env);
        if (QFileInfo::exists(p)) return p;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QVector<QString> candidates = {
        appDir + QStringLiteral("/qml/photos/PhotosWindow.qml"),
        appDir + QStringLiteral("/qml/PhotosWindow.qml"),
        appDir + QStringLiteral("/../../src/photos/qml/PhotosWindow.qml"),
        QStringLiteral("/usr/share/tinexus/photos/qml/PhotosWindow.qml"),
        QStringLiteral("/usr/share/tinexus-photos/qml/PhotosWindow.qml"),
        QStringLiteral("src/photos/qml/PhotosWindow.qml")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-photos");
    tinexus::log::info("Starting Tinexus Photo Viewer v{}", tinexus::VERSION_STRING);

    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-photos"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus Photos"));
    app.setDesktopFileName(QStringLiteral("tinexus-photos"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("tinexus-photos")));

    tinexus::photos::PhotosBridge bridge;
    const QStringList args = app.arguments();
    bool afterDoubleDash = false;
    for (int i = 1; i < args.size(); ++i) {
        const QString& arg = args.at(i);
        if (!afterDoubleDash && arg == QStringLiteral("--")) {
            afterDoubleDash = true;
            continue;
        }
        if (!afterDoubleDash && arg.startsWith(QLatin1Char('-'))) {
            continue;
        }
        const QUrl url(arg);
        const QString path = (url.isValid() && url.isLocalFile()) ? url.toLocalFile() : arg;
        bridge.openImage(path);
        break;
    }

    QQmlApplicationEngine engine;
    auto* iconProv = new tinexus::common::ui::AppIconProvider();
    if (app.windowIcon().isNull()) {
        const QPixmap pm = iconProv->requestPixmap(QStringLiteral("tinexus-photos"), nullptr, QSize(128, 128));
        if (!pm.isNull()) app.setWindowIcon(QIcon(pm));
    }
    engine.addImageProvider(QStringLiteral("tinexus"), iconProv);
    engine.addImportPath(QStringLiteral("/usr/share/tinexus/common/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-photos/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-common/qml"));
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/common/qml"));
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

    const QString qmlPath = findPhotosQmlPath();
    if (qmlPath.isEmpty()) {
        tinexus::log::error("[tinexus-photos] Could not locate PhotosWindow.qml");
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[tinexus-photos] Failed to load PhotosWindow.qml");
        return 1;
    }

    if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        win->show();
        win->raise();
        win->requestActivate();
    }

    return app.exec();
}
