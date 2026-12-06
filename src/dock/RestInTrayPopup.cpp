// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// RestInTrayPopup.cpp — Layer-Shell Window-List Popover for Grouped RestInTray
// ============================================================================
#include "dock/RestInTrayPopup.hpp"
#include <common/logger.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtGui/QGuiApplication>
#include <QtGui/QRegion>
#include <QtGui/QScreen>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <algorithm>
#include <cmath>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

namespace tinexus::dock {

namespace {
const QRegion& emptyInputMask() {
    static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
    return kEmptyInputMask;
}
} // namespace

RestInTrayPopup::RestInTrayPopup(QObject* parent)
    : QObject(parent)
{
    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        if (!m_popupHovered) {
            hideImmediate();
        }
    });
    m_closeTimer.setSingleShot(true);
    connect(&m_closeTimer, &QTimer::timeout, this, [this]() {
        if (!m_isOpen) {
            m_windows.clear();
            emit groupChanged();
            if (m_window) {
                m_window->setMask(emptyInputMask());
                m_window->setVisible(false);
            }
        }
    });
}

RestInTrayPopup::~RestInTrayPopup() {
    if (m_window) {
        m_window->close();
        delete m_window;
        m_window = nullptr;
    }
}

bool RestInTrayPopup::init(QQmlApplicationEngine* engine) {
    if (!engine) return false;
    engine->rootContext()->setContextProperty(QStringLiteral("trayPopup"), this);

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/RestInTrayPopup.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/dock/qml/RestInTrayPopup.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/dock/qml/RestInTrayPopup.qml"),
        QStringLiteral("src/dock/qml/RestInTrayPopup.qml"),
        QStringLiteral("/usr/share/tinexus/dock/qml/RestInTrayPopup.qml"),
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }
    if (qmlPath.isEmpty()) {
        tinexus::log::error("[RestInTrayPopup] Could not locate RestInTrayPopup.qml");
        return false;
    }

    QQmlComponent component(engine, QUrl::fromLocalFile(qmlPath));
    if (component.isError()) {
        tinexus::log::error("[RestInTrayPopup] Component errors: {}",
                            component.errorString().toStdString());
        return false;
    }

    auto* obj = component.create(engine->rootContext());
    m_window = qobject_cast<QQuickWindow*>(obj);
    if (!m_window) {
        tinexus::log::error("[RestInTrayPopup] Root object is not a QQuickWindow");
        delete obj;
        return false;
    }

    if (auto* scr = m_window->screen() ? m_window->screen() : QGuiApplication::primaryScreen()) {
        const QRect g = scr->geometry();
        if (g.width() > 0) m_screenWidth = g.width();
        if (g.height() > 0) m_screenHeight = g.height();
    }

    setupLayerShell();
    m_window->setMask(emptyInputMask());
    m_window->setVisible(false);
    return true;
}

void RestInTrayPopup::setupLayerShell() {
    if (!m_window) return;
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    if (auto* ls = LayerShellQt::Window::get(m_window)) {
        ls->setLayer(LayerShellQt::Window::LayerOverlay);
        ls->setAnchors(LayerShellQt::Window::Anchors::fromInt(
            LayerShellQt::Window::AnchorTop |
            LayerShellQt::Window::AnchorBottom |
            LayerShellQt::Window::AnchorLeft |
            LayerShellQt::Window::AnchorRight));
        ls->setExclusiveZone(-1);
        ls->setScope(QStringLiteral("tinexus-tray-popup"));
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    }
#endif
}

void RestInTrayPopup::updateScreenGeometry(double width, double height) {
    if (width > 0.0 && height > 0.0 &&
        (m_screenWidth != width || m_screenHeight != height)) {
        m_screenWidth = width;
        m_screenHeight = height;
        if (m_isOpen) {
            computeGeometry();
            applyInputMask();
        }
    }
}

void RestInTrayPopup::computeGeometry() {
    const int rowCount = std::min<int>(static_cast<int>(m_windows.size()), 7);
    const double headerH = 42.0;
    const double rowH = 42.0;
    const double rowsGap = std::max(0, rowCount - 1) * 4.0;
    const double pad = 20.0;
    m_popupWidth = 288.0;
    m_popupHeight = std::max(84.0, headerH + rowCount * rowH + rowsGap + pad);

    const double maxW = m_screenWidth > 0.0 ? m_screenWidth : 1920.0;
    const double maxH = m_screenHeight > 0.0 ? m_screenHeight : 1080.0;
    m_popupX = std::clamp(m_anchorCenterX - m_popupWidth * 0.5, 12.0, std::max(12.0, maxW - m_popupWidth - 12.0));
    m_popupY = std::clamp(m_anchorTopY - m_popupHeight - 10.0, 40.0, std::max(40.0, maxH - m_popupHeight - 12.0));
    emit geometryChanged();
}

void RestInTrayPopup::applyInputMask() {
    if (!m_window) return;
    if (!m_isOpen) {
        m_window->setMask(emptyInputMask());
        return;
    }
    // Include 14px downward hover corridor so pointer crossing from icon to popup never misses
    const QRect cardMask(
        std::max(0, static_cast<int>(std::floor(m_popupX))),
        std::max(0, static_cast<int>(std::floor(m_popupY))),
        static_cast<int>(std::ceil(m_popupWidth)),
        static_cast<int>(std::ceil(m_popupHeight)) + 14);
    m_window->setMask(QRegion(cardMask));
}

void RestInTrayPopup::showGroup(const QString& appId,
                                const QString& appName,
                                const QString& iconUrl,
                                const QVariantList& windows,
                                double anchorCenterX,
                                double anchorTopY) {
    m_hideTimer.stop();
    m_closeTimer.stop();
    if (windows.size() <= 1) {
        hideImmediate();
        return;
    }
    m_appId = appId;
    m_appName = appName;
    m_iconUrl = iconUrl;
    m_windows = windows;
    m_anchorCenterX = anchorCenterX;
    m_anchorTopY = anchorTopY;

    computeGeometry();
    const bool wasOpen = m_isOpen;
    m_isOpen = true;
    emit groupChanged();
    if (!wasOpen) {
        emit openStateChanged();
    }
    if (m_window) {
        applyInputMask();
        if (!m_window->isVisible()) {
            m_window->show();
        }
    }
}

void RestInTrayPopup::hideImmediate() {
    m_hideTimer.stop();
    m_popupHovered = false;
    const bool wasOpen = m_isOpen;
    m_isOpen = false;
    if (wasOpen) {
        emit openStateChanged();
    }
    if (m_window) {
        m_window->setMask(emptyInputMask());
        if (m_window->isVisible() && wasOpen) {
            m_closeTimer.start(150);
            return;
        }
        m_window->setVisible(false);
    }
    m_closeTimer.stop();
    if (!m_windows.isEmpty()) {
        m_windows.clear();
        emit groupChanged();
    }
}

void RestInTrayPopup::scheduleHide(int delayMs) {
    if (!m_isOpen) return;
    m_hideTimer.start(std::max(40, delayMs));
}

void RestInTrayPopup::cancelHide() {
    m_hideTimer.stop();
}

void RestInTrayPopup::setPopupHovered(bool hovered) {
    m_popupHovered = hovered;
    if (hovered) {
        m_hideTimer.stop();
    } else {
        scheduleHide(180);
    }
}

} // namespace tinexus::dock

#include "moc_RestInTrayPopup.cpp"
