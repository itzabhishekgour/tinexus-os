// SPDX-License-Identifier: GPL-2.0-or-later
#include "CalcBridge.hpp"

#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <common/version.hpp>

#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QUrl>
#include <QVector>

static QString findCalcQmlPath() {
    if (const QByteArray env = qgetenv("TINEXUS_CALC_QML"); !env.isEmpty()) {
        const QString p = QString::fromUtf8(env);
        if (QFileInfo::exists(p)) return p;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QVector<QString> candidates = {
        appDir + QStringLiteral("/qml/calc/CalcWindow.qml"),
        appDir + QStringLiteral("/qml/CalcWindow.qml"),
        QStringLiteral("/usr/share/tinexus/calc/qml/CalcWindow.qml"),
        QStringLiteral("/usr/share/tinexus-calc/qml/CalcWindow.qml"),
        appDir + QStringLiteral("/../../src/calc/qml/CalcWindow.qml"),
        QStringLiteral("src/calc/qml/CalcWindow.qml")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-calc");
    tinexus::log::info("Starting Tinexus Calculator v{}", tinexus::VERSION_STRING);

    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-calc"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus Calculator"));
    app.setDesktopFileName(QStringLiteral("tinexus-calc"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("tinexus-calc")));

    tinexus::calc::CalcBridge bridge;

    QQmlApplicationEngine engine;
    auto* iconProv = new tinexus::common::ui::AppIconProvider();
    if (app.windowIcon().isNull()) {
        const QPixmap pm = iconProv->requestPixmap(QStringLiteral("tinexus-calc"), nullptr, QSize(128, 128));
        if (!pm.isNull()) app.setWindowIcon(QIcon(pm));
    }
    engine.addImageProvider(QStringLiteral("tinexus"), iconProv);
    engine.addImportPath(QStringLiteral("/usr/share/tinexus/common/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-calc/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-common/qml"));
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/common/qml"));
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    const QString qmlPath = findCalcQmlPath();
    if (qmlPath.isEmpty()) {
        tinexus::log::error("[tinexus-calc] Could not locate CalcWindow.qml");
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[tinexus-calc] Failed to load CalcWindow.qml");
        return 1;
    }

    if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        win->show();
        win->raise();
        win->requestActivate();
    }

    return app.exec();
}
