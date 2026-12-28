// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"
#include <FileChooserBridge.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QtCore/QCommandLineOption>
#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QIcon>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-app-installer"));
    app.setApplicationDisplayName(QStringLiteral("App Installer"));
    app.setDesktopFileName(QStringLiteral("tinexus-app-installer"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("system-software-install")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Tinexus App Installer"));
    parser.addHelpOption();
    QCommandLineOption installOpt(QStringLiteral("install"), QStringLiteral("Package path to inspect"), QStringLiteral("file"));
    QCommandLineOption pageOpt(QStringLiteral("page"), QStringLiteral("Page to open (apps)"), QStringLiteral("page"));
    QCommandLineOption uninstallOpt(QStringLiteral("uninstall"), QStringLiteral("App ID or desktop file to confirm uninstall"), QStringLiteral("id"));
    QCommandLineOption previewOpt(QStringLiteral("preview-state"), QStringLiteral("Render preview state for QA"), QStringLiteral("state"));
    QCommandLineOption darkOpt(QStringLiteral("preview-dark"), QStringLiteral("Preview dark/light (1 or 0)"), QStringLiteral("flag"));
    parser.addOption(installOpt);
    parser.addOption(pageOpt);
    parser.addOption(uninstallOpt);
    parser.addOption(previewOpt);
    parser.addOption(darkOpt);
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("Optional package file to open."));
    parser.process(app);

    tinexus::app_installer::InstallerBridge bridge;

    if (parser.isSet(previewOpt)) {
        const bool dark = parser.value(darkOpt) != QLatin1String("0");
        bridge.applyPreviewState(parser.value(previewOpt), dark);
    } else if (parser.isSet(installOpt)) {
        bridge.loadPackage(parser.value(installOpt));
    } else if (!parser.positionalArguments().isEmpty()) {
        bridge.loadPackage(parser.positionalArguments().first());
    } else if (parser.isSet(uninstallOpt)) {
        bridge.showApplicationsPage();
        bridge.requestUninstall(parser.value(uninstallOpt));
    } else {
        bridge.showApplicationsPage();
    }

    QQmlApplicationEngine engine;
    const QString appDir = QCoreApplication::applicationDirPath();
    auto* iconProv = new tinexus::common::ui::AppIconProvider();
    engine.addImageProvider(QStringLiteral("tinexus"), iconProv);
    for (const QString& p : {
             appDir + QStringLiteral("/qml"),
             QStringLiteral("/usr/share/tinexus/qml"),
             QStringLiteral("/usr/share/tinexus/common/qml"),
             QDir::currentPath() + QStringLiteral("/src/common/qml"),
             QStringLiteral("/usr/share/tinexus/app-installer/qml"),
         }) {
        if (QFileInfo(p).isDir()) engine.addImportPath(p);
    }
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    tinexus::chooser::FileChooserBridge chooserBridge;
    engine.rootContext()->setContextProperty(QStringLiteral("chooserBridge"), &chooserBridge);
    const QStringList chooserPaths = {
        appDir + QStringLiteral("/qml/portal-chooser/PortalChooserWindow.qml"),
        QStringLiteral("/usr/share/tinexus/portal-chooser/qml/PortalChooserWindow.qml"),
        appDir + QStringLiteral("/../../src/portal-chooser/qml/PortalChooserWindow.qml"),
        QDir::currentPath() + QStringLiteral("/src/portal-chooser/qml/PortalChooserWindow.qml"),
    };
    QString chooserQmlUrl;
    for (const QString& cp : chooserPaths) {
        if (QFileInfo::exists(cp)) {
            chooserQmlUrl = QUrl::fromLocalFile(cp).toString();
            break;
        }
    }
    engine.rootContext()->setContextProperty(QStringLiteral("tinexusChooserQmlUrl"), chooserQmlUrl);

    const QStringList qmlCandidates = {
        appDir + QStringLiteral("/qml/app-installer/InstallerWindow.qml"),
        QStringLiteral("/usr/share/tinexus/app-installer/qml/InstallerWindow.qml"),
        QDir::currentPath() + QStringLiteral("/src/app-installer/qml/InstallerWindow.qml"),
    };
    QString qmlPath;
    for (const QString& c : qmlCandidates) {
        if (QFileInfo::exists(c)) {
            qmlPath = c;
            break;
        }
    }
    if (qmlPath.isEmpty()) {
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    return app.exec();
}
