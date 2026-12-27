// SPDX-License-Identifier: GPL-2.0-or-later
#include "FileChooserBridge.hpp"
#include "PortalAdaptor.hpp"

#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QUrl>
#include <QVector>
#include <iostream>

static QString findChooserQmlPath() {
    if (qEnvironmentVariableIsSet("TINEXUS_CHOOSER_QML")) {
        const QString p = QString::fromUtf8(qgetenv("TINEXUS_CHOOSER_QML"));
        return QFileInfo::exists(p) ? p : QString();
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QVector<QString> candidates = {
        appDir + QStringLiteral("/qml/portal-chooser/PortalChooserWindow.qml"),
        QStringLiteral("/usr/share/tinexus/portal-chooser/qml/PortalChooserWindow.qml"),
        appDir + QStringLiteral("/../../src/portal-chooser/qml/PortalChooserWindow.qml"),
        QStringLiteral("src/portal-chooser/qml/PortalChooserWindow.qml")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-portal-chooser");
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-portal-chooser"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus File Chooser"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption modeOpt(QStringLiteral("mode"), QStringLiteral("Standalone mode: open|multi|folder|save"), QStringLiteral("mode"));
    QCommandLineOption titleOpt(QStringLiteral("title"), QStringLiteral("Dialog title"), QStringLiteral("title"));
    QCommandLineOption dirOpt(QStringLiteral("dir"), QStringLiteral("Starting directory or suggested save path"), QStringLiteral("path"));
    QCommandLineOption filterOpt(QStringLiteral("filter"), QStringLiteral("Qt filter string"), QStringLiteral("filter"));
    parser.addOption(modeOpt);
    parser.addOption(titleOpt);
    parser.addOption(dirOpt);
    parser.addOption(filterOpt);
    parser.process(app);

    tinexus::chooser::FileChooserBridge bridge;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.addImportPath(QStringLiteral("/usr/share/tinexus/common/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-common/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus/portal-chooser/qml"));
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/common/qml"));
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/qml/portal-chooser"));
    engine.rootContext()->setContextProperty(QStringLiteral("chooserBridge"), &bridge);

    const QString qmlPath = findChooserQmlPath();
    bool uiLoaded = false;
    QQuickWindow* win = nullptr;
    if (!qmlPath.isEmpty()) {
        engine.load(QUrl::fromLocalFile(qmlPath));
        if (!engine.rootObjects().isEmpty()) {
            win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            uiLoaded = (win != nullptr);
        }
    }

    if (parser.isSet(modeOpt)) {
        if (!uiLoaded) {
            tinexus::log::error("[tinexus-portal-chooser] Failed to load PortalChooserWindow.qml");
            return 1;
        }
        const QString mode = parser.value(modeOpt).toLower();
        const QString title = parser.value(titleOpt);
        const QString dir = parser.value(dirOpt);
        const QString flt = parser.value(filterOpt);
        if (mode == QStringLiteral("folder")) bridge.configureFolder(title, dir);
        else if (mode == QStringLiteral("save")) bridge.configureSave(title, dir, flt);
        else bridge.configureOpen(title, dir, flt, mode == QStringLiteral("multi"));

        QObject::connect(&bridge, &tinexus::chooser::FileChooserBridge::accepted, &app, [&](const QStringList& paths) {
            for (const QString& p : paths) {
                std::cout << p.toStdString() << '\n';
            }
            app.exit(0);
        });
        QObject::connect(&bridge, &tinexus::chooser::FileChooserBridge::cancelled, &app, [&]() {
            app.exit(1);
        });
        win->show();
        win->raise();
        win->requestActivate();
        return app.exec();
    }

    // D-Bus portal backend mode (proxies to org.freedesktop.impl.portal.desktop.gtk if QML UI fails to load)
    tinexus::chooser::FileChooserPortalService service(&bridge);
    if (!uiLoaded) {
        tinexus::log::warn("[tinexus-portal-chooser] QML UI unavailable; enabling GTK portal proxy fallback");
        service.setFallbackOnly(true);
    } else {
        QObject::connect(&service, &tinexus::chooser::FileChooserPortalService::showWindowRequested, win, [win]() {
            win->show();
            win->raise();
            win->requestActivate();
        });
        QObject::connect(&service, &tinexus::chooser::FileChooserPortalService::hideWindowRequested, win, [win]() {
            win->hide();
        });
    }

    if (!service.registerOnBus(QDBusConnection::sessionBus())) {
        tinexus::log::error("[tinexus-portal-chooser] Failed to register org.freedesktop.impl.portal.desktop.tinexus on session bus");
        return 1;
    }
    tinexus::log::info("Registered org.freedesktop.impl.portal.FileChooser backend");
    return app.exec();
}
