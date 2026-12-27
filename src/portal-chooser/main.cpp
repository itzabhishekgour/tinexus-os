// SPDX-License-Identifier: GPL-2.0-or-later
#include "FileChooserBridge.hpp"

#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QUrl>
#include <QVector>
#include <cstring>
#include <iostream>

#include <qpa/qplatformnativeinterface.h>

extern "C" {
#include <wayland-client.h>
#include "xdg-foreign-unstable-v2-client-protocol.h"
}

namespace {

struct ForeignParentImporter {
    struct wl_display* display{nullptr};
    struct wl_registry* registry{nullptr};
    struct zxdg_importer_v2* importer{nullptr};
    struct zxdg_imported_v2* imported{nullptr};

    ~ForeignParentImporter() {
        if (imported) zxdg_imported_v2_destroy(imported);
        if (importer) zxdg_importer_v2_destroy(importer);
        if (registry) wl_registry_destroy(registry);
    }

    static void onGlobal(void* data, struct wl_registry* reg, uint32_t name,
                         const char* iface, uint32_t version) {
        auto* self = static_cast<ForeignParentImporter*>(data);
        if (std::strcmp(iface, zxdg_importer_v2_interface.name) == 0 && !self->importer) {
            self->importer = static_cast<struct zxdg_importer_v2*>(
                wl_registry_bind(reg, name, &zxdg_importer_v2_interface, version < 1 ? version : 1));
        }
    }

    static void onGlobalRemove(void*, struct wl_registry*, uint32_t) {}

    static inline const struct wl_registry_listener kRegListener = {
        .global = onGlobal,
        .global_remove = onGlobalRemove,
    };

    void attachParent(QQuickWindow* win, const QString& parentHandle) {
        tinexus::log::info("[tinexus-chooser-ui] attachParent received parent_window='{}'",
                           parentHandle.toStdString());
        if (!win || !parentHandle.startsWith(QStringLiteral("wayland:"))) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: parent_window='{}' is not a wayland: handle",
                               parentHandle.toStdString());
            return;
        }
        const QByteArray handleUtf8 = parentHandle.mid(8).toUtf8();
        if (handleUtf8.isEmpty()) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: empty wayland handle");
            return;
        }

        auto* wlApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
        if (!wlApp) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: no QWaylandApplication native interface");
            return;
        }
        display = wlApp->display();
        if (!display) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: null wl_display");
            return;
        }
        registry = wl_display_get_registry(display);
        if (!registry) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: null wl_registry");
            return;
        }
        wl_registry_add_listener(registry, &kRegListener, this);
        wl_display_roundtrip(display);
        if (!importer) {
            tinexus::log::warn("[tinexus-chooser-ui] Compositor does not advertise zxdg_importer_v2");
            return;
        }
        auto* pni = QGuiApplication::platformNativeInterface();
        if (!pni) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: null platformNativeInterface");
            return;
        }
        auto* surf = static_cast<struct wl_surface*>(
            pni->nativeResourceForWindow(QByteArrayLiteral("surface"), win));
        if (!surf) {
            tinexus::log::warn("[tinexus-chooser-ui] skipping set_parent_of: null wl_surface for chooser window");
            return;
        }
        imported = zxdg_importer_v2_import_toplevel(importer, handleUtf8.constData());
        if (imported) {
            zxdg_imported_v2_set_parent_of(imported, surf);
            wl_display_flush(display);
            tinexus::log::info("[tinexus-chooser-ui] zxdg_imported_v2_set_parent_of succeeded for handle='{}'",
                               handleUtf8.toStdString());
        } else {
            tinexus::log::warn("[tinexus-chooser-ui] zxdg_importer_v2_import_toplevel returned null for handle='{}'",
                               handleUtf8.toStdString());
        }
    }
};

} // namespace

static QString findChooserQmlPath() {
    if (qEnvironmentVariableIsSet("TINEXUS_CHOOSER_QML")) {
        const QString p = QString::fromUtf8(qgetenv("TINEXUS_CHOOSER_QML"));
        return QFileInfo::exists(p) ? p : QString();
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QVector<QString> candidates = {
        appDir + QStringLiteral("/qml/portal-chooser/PortalChooserWindow.qml"),
        appDir + QStringLiteral("/../share/tinexus/portal-chooser/qml/PortalChooserWindow.qml"),
        QStringLiteral("/usr/share/tinexus/portal-chooser/qml/PortalChooserWindow.qml"),
        appDir + QStringLiteral("/../../src/portal-chooser/qml/PortalChooserWindow.qml"),
        QStringLiteral("src/portal-chooser/qml/PortalChooserWindow.qml")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

static void emitIpcEvent(const QJsonObject& obj) {
    std::cout << QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString() << '\n' << std::flush;
}

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-chooser-ui");
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-chooser-ui"));
    app.setApplicationDisplayName(QStringLiteral("Tinexus File Chooser"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption ipcOpt(QStringLiteral("portal-ipc"), QStringLiteral("Emit JSON events on stdout for portal supervisor"));
    QCommandLineOption modeOpt(QStringLiteral("mode"), QStringLiteral("Mode: open|multi|folder|save"), QStringLiteral("mode"));
    QCommandLineOption titleOpt(QStringLiteral("title"), QStringLiteral("Dialog title"), QStringLiteral("title"));
    QCommandLineOption dirOpt(QStringLiteral("dir"), QStringLiteral("Starting directory or suggested save path"), QStringLiteral("path"));
    QCommandLineOption filterOpt(QStringLiteral("filter"), QStringLiteral("Qt filter string"), QStringLiteral("filter"));
    QCommandLineOption filtersJsonOpt(QStringLiteral("filters-json"), QStringLiteral("Portal filters JSON array"), QStringLiteral("json"));
    QCommandLineOption activeFilterOpt(QStringLiteral("active-filter"), QStringLiteral("Active filter index"), QStringLiteral("index"));
    QCommandLineOption acceptLabelOpt(QStringLiteral("accept-label"), QStringLiteral("Custom accept button label"), QStringLiteral("label"));
    QCommandLineOption parentWindowOpt(QStringLiteral("parent-window"), QStringLiteral("Portal parent window handle"), QStringLiteral("handle"));
    QCommandLineOption modalOpt(QStringLiteral("modal"), QStringLiteral("Modal flag: 0 or 1"), QStringLiteral("modal"));
    parser.addOption(ipcOpt);
    parser.addOption(modeOpt);
    parser.addOption(titleOpt);
    parser.addOption(dirOpt);
    parser.addOption(filterOpt);
    parser.addOption(filtersJsonOpt);
    parser.addOption(activeFilterOpt);
    parser.addOption(acceptLabelOpt);
    parser.addOption(parentWindowOpt);
    parser.addOption(modalOpt);
    parser.process(app);

    const bool portalIpc = parser.isSet(ipcOpt);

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
    if (qmlPath.isEmpty()) {
        tinexus::log::error("[tinexus-chooser-ui] Could not locate PortalChooserWindow.qml");
        return 1;
    }
    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[tinexus-chooser-ui] Failed to load PortalChooserWindow.qml");
        return 1;
    }
    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!win) return 1;

    const bool isModal = !parser.isSet(modalOpt) || parser.value(modalOpt) != QStringLiteral("0");
    win->setProperty("portalMode", portalIpc);
    win->setProperty("modalEnabled", isModal);
    if (parser.isSet(parentWindowOpt)) {
        win->setProperty("parentWindowHandle", parser.value(parentWindowOpt));
    }

    const QString mode = parser.value(modeOpt).toLower();
    const QString title = parser.value(titleOpt);
    const QString dir = parser.value(dirOpt);
    const QString flt = parser.value(filterOpt);
    if (mode == QStringLiteral("folder")) bridge.configureFolder(title, dir);
    else if (mode == QStringLiteral("save")) bridge.configureSave(title, dir, flt);
    else bridge.configureOpen(title, dir, flt, mode == QStringLiteral("multi"));

    if (parser.isSet(filtersJsonOpt)) {
        const QJsonDocument doc = QJsonDocument::fromJson(parser.value(filtersJsonOpt).toUtf8());
        if (doc.isArray()) {
            QList<tinexus::chooser::ChooserFilter> parsed;
            for (const QJsonValue& v : doc.array()) {
                if (!v.isObject()) continue;
                const QJsonObject obj = v.toObject();
                tinexus::chooser::ChooserFilter f;
                f.label = obj.value(QStringLiteral("label")).toString();
                for (const QJsonValue& pv : obj.value(QStringLiteral("patterns")).toArray()) {
                    f.patterns.append(pv.toString());
                }
                if (!f.patterns.isEmpty()) parsed.append(f);
            }
            if (!parsed.isEmpty()) {
                bridge.setRawFilters(parsed, parser.value(activeFilterOpt).toInt());
            }
        }
    }
    if (parser.isSet(acceptLabelOpt) && !parser.value(acceptLabelOpt).trimmed().isEmpty()) {
        bridge.setAcceptLabel(parser.value(acceptLabelOpt).trimmed());
    }

    bool shownEmitted = false;
    auto reportShown = [&]() {
        if (!portalIpc || shownEmitted) return;
        shownEmitted = true;
        QJsonObject ev;
        ev.insert(QStringLiteral("event"), QStringLiteral("window_shown"));
        emitIpcEvent(ev);
    };
    if (portalIpc) {
        QObject::connect(win, &QQuickWindow::visibleChanged, &app, [&](bool vis) {
            if (vis) reportShown();
        });
        QObject::connect(win, &QQuickWindow::frameSwapped, &app, [&]() {
            reportShown();
        });
    }

    QObject::connect(&bridge, &tinexus::chooser::FileChooserBridge::accepted, &app, [&](const QStringList& paths) {
        if (portalIpc) {
            QJsonObject ev;
            ev.insert(QStringLiteral("event"), QStringLiteral("accepted"));
            QJsonArray arr;
            for (const QString& p : paths) arr.append(p);
            ev.insert(QStringLiteral("paths"), arr);
            emitIpcEvent(ev);
        } else {
            for (const QString& p : paths) {
                std::cout << p.toStdString() << '\n';
            }
        }
        app.exit(0);
    });
    QObject::connect(&bridge, &tinexus::chooser::FileChooserBridge::cancelled, &app, [&]() {
        if (portalIpc) {
            QJsonObject ev;
            ev.insert(QStringLiteral("event"), QStringLiteral("cancelled"));
            emitIpcEvent(ev);
        }
        app.exit(1);
    });

    ForeignParentImporter foreignParent;
    win->show();
    if (portalIpc) {
        foreignParent.attachParent(win, parser.value(parentWindowOpt));
    }
    win->raise();
    win->requestActivate();
    if (win->isVisible()) reportShown();
    return app.exec();
}
