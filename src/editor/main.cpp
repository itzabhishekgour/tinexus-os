// SPDX-License-Identifier: GPL-2.0-or-later
#include "EditorBridge.hpp"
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
#include <QSocketNotifier>
#include <QUrl>
#include <QVector>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace {
int g_sigPipe[2] = {-1, -1};

void handleTermSignal(int /*sig*/) {
    if (g_sigPipe[1] >= 0) {
        const char b = 1;
        const ssize_t ignored = ::write(g_sigPipe[1], &b, 1);
        (void)ignored;
    }
}
} // namespace

static QString findEditorQmlPath() {
    if (const QByteArray env = qgetenv("TINEXUS_EDITOR_QML"); !env.isEmpty()) {
        const QString p = QString::fromUtf8(env);
        if (QFileInfo::exists(p)) return p;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QVector<QString> candidates = {
        appDir + QStringLiteral("/qml/editor/EditorWindow.qml"),
        appDir + QStringLiteral("/qml/EditorWindow.qml"),
        QStringLiteral("/usr/share/tinexus/editor/qml/EditorWindow.qml"),
        QStringLiteral("/usr/share/tinexus-edit/qml/EditorWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/EditorWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/editor/qml/EditorWindow.qml"),
        QStringLiteral("src/editor/qml/EditorWindow.qml")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-edit");
    tinexus::log::info("Starting Tinexus Text Editor v{}", tinexus::VERSION_STRING);

    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-edit"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus Text Editor"));
    app.setDesktopFileName(QStringLiteral("tinexus-edit"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("tinexus-edit")));

    tinexus::editor::EditorBridge bridge;
    if (::pipe2(g_sigPipe, O_CLOEXEC | O_NONBLOCK) == 0) {
        std::signal(SIGTERM, handleTermSignal);
        std::signal(SIGHUP, handleTermSignal);
        auto* sigNotifier = new QSocketNotifier(g_sigPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &app, [&bridge, &app]() {
            char buf[32];
            while (::read(g_sigPipe[0], buf, sizeof(buf)) > 0) {}
            bridge.flushRecoveryNow();
            app.quit();
        });
    }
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
        bridge.openFile(path);
    }

    QQmlApplicationEngine engine;
    auto* iconProv = new tinexus::common::ui::AppIconProvider();
    if (app.windowIcon().isNull()) {
        const QPixmap pm = iconProv->requestPixmap(QStringLiteral("tinexus-edit"), nullptr, QSize(128, 128));
        if (!pm.isNull()) app.setWindowIcon(QIcon(pm));
    }
    engine.addImageProvider(QStringLiteral("tinexus"), iconProv);
    engine.addImportPath(QStringLiteral("/usr/share/tinexus/common/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/tinexus-edit/qml"));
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

    const QString qmlPath = findEditorQmlPath();
    if (qmlPath.isEmpty()) {
        tinexus::log::error("[tinexus-edit] Could not locate EditorWindow.qml");
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[tinexus-edit] Failed to load EditorWindow.qml");
        return 1;
    }

    if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        win->show();
        win->raise();
        win->requestActivate();
    }

    return app.exec();
}
