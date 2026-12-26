// SPDX-License-Identifier: GPL-2.0-or-later
#include "DockController.hpp"
#include <common/DBusNames.hpp>
#include <QtCore/QDateTime>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <algorithm>
#include <cmath>

namespace tinexus::settings_ui {

DockController::DockController(QObject* parent)
    : QObject(parent)
{
    m_liveSyncTimer = new QTimer(this);
    m_liveSyncTimer->setSingleShot(true);
    m_liveSyncTimer->setInterval(30);
    connect(m_liveSyncTimer, &QTimer::timeout, this, &DockController::pushPreferencesToDock);
}

void DockController::scheduleLiveDockSync(bool immediate) {
    if (immediate) {
        if (m_liveSyncTimer && m_liveSyncTimer->isActive()) {
            m_liveSyncTimer->stop();
        }
        pushPreferencesToDock();
        return;
    }
    if (m_liveSyncTimer && !m_liveSyncTimer->isActive()) {
        m_liveSyncTimer->start();
    }
}

void DockController::pushPreferencesToDock() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Dock(),
        tinexus::common::dbus::qpath::Dock(),
        tinexus::common::dbus::qinterface::Dock(),
        QStringLiteral("SetDockPreferences")
    );
    msg << m_dockIconSize << m_dockMagnification << m_dockMagnifyScale << m_dockAutoHide << m_dockShowHoverTitle;
    bus.send(msg);

    QDBusMessage dispMsg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Dock(),
        tinexus::common::dbus::qpath::Dock(),
        tinexus::common::dbus::qinterface::Dock(),
        QStringLiteral("SetDockDisplayOptions")
    );
    dispMsg << m_dockShowHoverTitle << m_dockShowRunningIndicators;
    bus.send(dispMsg);
}

void DockController::setDockIconSizeDragging(bool dragging) {
    m_draggingIconSize = dragging;
    if (!dragging) {
        m_iconSizeSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    }
}

void DockController::previewDockIconSize(int size) {
    size = std::clamp(size, 36, 72);
    m_iconSizeSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    if (m_dockIconSize != size) {
        m_dockIconSize = size;
        emit dockIconSizeChanged();
        scheduleLiveDockSync(false);
    }
}

void DockController::setDockIconSize(int size) {
    size = std::clamp(size, 36, 72);
    m_draggingIconSize = false;
    m_iconSizeSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    const bool changed = (m_dockIconSize != size);
    m_dockIconSize = size;
    if (changed) {
        emit dockIconSizeChanged();
    }
    scheduleLiveDockSync(true);
    emit settingModified(QStringLiteral("dock_icon_size"), size);
}

void DockController::setDockIconSizeSilent(int size) {
    size = std::clamp(size, 36, 72);
    if (m_draggingIconSize || QDateTime::currentMSecsSinceEpoch() < m_iconSizeSuppressUntilMs) {
        return;
    }
    if (m_dockIconSize != size) {
        m_dockIconSize = size;
        emit dockIconSizeChanged();
    }
}

void DockController::setDockMagnification(bool enabled) {
    if (m_dockMagnification != enabled) {
        m_dockMagnification = enabled;
        emit dockMagnificationChanged();
        scheduleLiveDockSync(true);
        emit settingModified(QStringLiteral("dock_magnification"), enabled);
    }
}

void DockController::setDockMagnificationSilent(bool enabled) {
    if (m_dockMagnification != enabled) {
        m_dockMagnification = enabled;
        emit dockMagnificationChanged();
    }
}

void DockController::setDockMagnifyScaleDragging(bool dragging) {
    m_draggingMagnifyScale = dragging;
    if (!dragging) {
        m_magnifyScaleSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    }
}

void DockController::previewDockMagnifyScale(double scale) {
    scale = std::round(std::clamp(scale, 1.0, 1.8) * 100.0) / 100.0;
    m_magnifyScaleSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    if (std::abs(m_dockMagnifyScale - scale) >= 0.005) {
        m_dockMagnifyScale = scale;
        emit dockMagnifyScaleChanged();
        scheduleLiveDockSync(false);
    }
}

void DockController::setDockMagnifyScale(double scale) {
    scale = std::round(std::clamp(scale, 1.0, 1.8) * 100.0) / 100.0;
    m_draggingMagnifyScale = false;
    m_magnifyScaleSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    const bool changed = (std::abs(m_dockMagnifyScale - scale) >= 0.005);
    m_dockMagnifyScale = scale;
    if (changed) {
        emit dockMagnifyScaleChanged();
    }
    scheduleLiveDockSync(true);
    emit settingModified(QStringLiteral("dock_magnify_scale"), scale);
}

void DockController::setDockMagnifyScaleSilent(double scale) {
    scale = std::round(std::clamp(scale, 1.0, 1.8) * 100.0) / 100.0;
    if (m_draggingMagnifyScale || QDateTime::currentMSecsSinceEpoch() < m_magnifyScaleSuppressUntilMs) {
        return;
    }
    if (std::abs(m_dockMagnifyScale - scale) >= 0.005) {
        m_dockMagnifyScale = scale;
        emit dockMagnifyScaleChanged();
    }
}

void DockController::setDockAutoHide(bool enabled) {
    if (m_dockAutoHide != enabled) {
        m_dockAutoHide = enabled;
        emit dockAutoHideChanged();
        scheduleLiveDockSync(true);
        emit settingModified(QStringLiteral("dock_auto_hide"), enabled);
    }
}

void DockController::setDockAutoHideSilent(bool enabled) {
    if (m_dockAutoHide != enabled) {
        m_dockAutoHide = enabled;
        emit dockAutoHideChanged();
    }
}

void DockController::setDockShowHoverTitle(bool enabled) {
    if (m_dockShowHoverTitle != enabled) {
        m_dockShowHoverTitle = enabled;
        emit dockShowHoverTitleChanged();
        emit dockShowIndicatorsChanged();
        scheduleLiveDockSync(true);
        emit settingModified(QStringLiteral("dock_show_hover_title"), enabled);
        emit settingModified(QStringLiteral("dock_show_indicators"), enabled);
    }
}

void DockController::setDockShowHoverTitleSilent(bool enabled) {
    if (m_dockShowHoverTitle != enabled) {
        m_dockShowHoverTitle = enabled;
        emit dockShowHoverTitleChanged();
        emit dockShowIndicatorsChanged();
    }
}

void DockController::setDockShowRunningIndicators(bool enabled) {
    if (m_dockShowRunningIndicators != enabled) {
        m_dockShowRunningIndicators = enabled;
        emit dockShowRunningIndicatorsChanged();
        scheduleLiveDockSync(true);
        emit settingModified(QStringLiteral("dock_show_running_indicators"), enabled);
    }
}

void DockController::setDockShowRunningIndicatorsSilent(bool enabled) {
    if (m_dockShowRunningIndicators != enabled) {
        m_dockShowRunningIndicators = enabled;
        emit dockShowRunningIndicatorsChanged();
    }
}

void DockController::resetDefaults() {
    setDockIconSize(48);
    setDockMagnification(true);
    setDockMagnifyScale(1.38);
    setDockAutoHide(false);
    setDockShowHoverTitle(true);
    setDockShowRunningIndicators(true);
    emit toastRequested(QStringLiteral("RestInTray settings restored to defaults"), false);
}

} // namespace tinexus::settings_ui
