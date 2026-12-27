// SPDX-License-Identifier: GPL-2.0-or-later
#include "PortalSupervisor.hpp"

#include <common/logger.hpp>

#include <QCoreApplication>
#include <QDBusConnection>

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("tinexus-portal-chooser");
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-portal-chooser"));

    tinexus::chooser::PortalSupervisor supervisor;
    if (!supervisor.registerOnBus(QDBusConnection::sessionBus())) {
        tinexus::log::error("[tinexus-portal-chooser] Failed to register org.freedesktop.impl.portal.desktop.tinexus on session bus");
        return 1;
    }
    tinexus::log::info("Registered org.freedesktop.impl.portal.FileChooser supervisor (non-QML)");
    return app.exec();
}
