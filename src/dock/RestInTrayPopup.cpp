// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// RestInTrayPopup.cpp — Layer-Shell Window-List Popover for Grouped RestInTray
// ============================================================================
#include "dock/RestInTrayPopup.hpp"
#include <common/logger.hpp>
#include <ui_helpers/WaylandBlurHelper.hpp>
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
    , m_blurHelper(std::make_unique<tinexus::common::ui::WaylandBlurHelper>())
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
                if (m_lastBlurEnabled) {
                    if (m_blurCallback) m_blurCallback(false, QRect(), 28.0f, 0.0f);
                    if (m_blurHelper) m_blurHelper->applyToWindow(m_window, false, QRegion());
                }
                m_lastBlurEnabled = false;
                m_lastBlurOpacity = 0.0f;
                m_lastBlurRegion = QRegion();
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
    m_materialLayer = m_window->findChild<QQuickItem*>(QStringLiteral("jellyMaterialLayer"));
    connect(m_window, &QQuickWindow::afterAnimating, this, [this]() {
        if (!m_window || (!m_isOpen && !m_closeTimer.isActive() && !m_lastBlurEnabled)) return;
        applyBlurRegion();
    });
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
            applyBlurRegion();
        }
    }
}

void RestInTrayPopup::computeGeometry() {
    const int rowCount = std::min<int>(static_cast<int>(m_windows.size()), 7);
    // Exact mirror of RestInTrayPopup.qml layout:
    // top pad (13) + header (28) + gap (8) + divider (1) + gap (8)
    // + rows (40 each + 8 gap between rows) + bottom pad (13)
    const double pad = 13.0;
    const double headerH = 28.0;
    const double dividerH = 1.0;
    const double gap = 8.0;
    const double rowH = 40.0;
    const double rowsBlock = rowCount > 0 ? (rowCount * rowH + (rowCount - 1) * gap) : 0.0;
    m_popupWidth = 288.0;
    m_popupHeight = pad + headerH + gap + dividerH + gap + rowsBlock + pad;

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

void RestInTrayPopup::applyBlurRegion() {
    if (!m_window) return;
    const bool trackActive = m_window->isVisible() && (m_isOpen || m_closeTimer.isActive());
    if (!trackActive) {
        if (m_lastBlurEnabled) {
            if (m_blurCallback) m_blurCallback(false, QRect(), 28.0f, 0.0f);
            if (m_blurHelper) m_blurHelper->applyToWindow(m_window, false, QRegion());
            m_lastBlurEnabled = false;
            m_lastBlurOpacity = 0.0f;
            m_lastBlurRegion = QRegion();
        }
        return;
    }
    if (!m_materialLayer) {
        m_materialLayer = m_window->findChild<QQuickItem*>(QStringLiteral("jellyMaterialLayer"));
    }
    QRect tightBlur;
    float radius = 28.0f;
    float effOpacity = 1.0f;
    const QRect bounds(0, 0, std::max(1, m_window->width()), std::max(1, m_window->height()));
    if (m_materialLayer && m_materialLayer->isVisible() &&
        m_materialLayer->width() > 0.0 && m_materialLayer->height() > 0.0) {
        const QRectF r = m_materialLayer->mapRectToScene(
            QRectF(0.0, 0.0, m_materialLayer->width(), m_materialLayer->height()));
        const int rx0 = static_cast<int>(std::lround(r.left()));
        const int ry0 = static_cast<int>(std::lround(r.top()));
        const int rx1 = static_cast<int>(std::lround(r.right()));
        const int ry1 = static_cast<int>(std::lround(r.bottom()));
        if (rx1 > rx0 && ry1 > ry0) {
            tightBlur = QRect(rx0, ry0, rx1 - rx0, ry1 - ry0).intersected(bounds);
        }
        if (auto* jf = m_materialLayer->parentItem()) {
            const QVariant rv = jf->property("cornerRadius");
            if (rv.isValid()) radius = std::max(0.0f, rv.toFloat());
        }
        for (QQuickItem* p = m_materialLayer; p; p = p->parentItem()) {
            effOpacity *= static_cast<float>(std::clamp(p->opacity(), 0.0, 1.0));
        }
    } else if (m_popupWidth > 0.0 && m_popupHeight > 0.0) {
        tightBlur = QRect(
            std::max(0, static_cast<int>(std::lround(m_popupX))),
            std::max(0, static_cast<int>(std::lround(m_popupY))),
            std::max(1, static_cast<int>(std::lround(m_popupWidth))),
            std::max(1, static_cast<int>(std::lround(m_popupHeight)))).intersected(bounds);
    }
    if (tightBlur.isEmpty() || effOpacity <= 0.005f) {
        if (m_lastBlurEnabled) {
            if (m_blurCallback) m_blurCallback(false, QRect(), radius, 0.0f);
            if (m_blurHelper) m_blurHelper->applyToWindow(m_window, false, QRegion());
            m_lastBlurEnabled = false;
            m_lastBlurOpacity = 0.0f;
            m_lastBlurRegion = QRegion();
        }
        return;
    }
    const QRegion reg(tightBlur);
    if (!m_lastBlurEnabled || reg != m_lastBlurRegion || std::fabs(effOpacity - m_lastBlurOpacity) > 0.01f) {
        m_lastBlurEnabled = true;
        m_lastBlurOpacity = effOpacity;
        m_lastBlurRegion = reg;
        if (m_blurCallback) m_blurCallback(true, tightBlur, radius, effOpacity);
        if (m_blurHelper) m_blurHelper->applyToWindow(m_window, true, reg);
    }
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
        applyBlurRegion();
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
            applyBlurRegion();
            return;
        }
        if (m_lastBlurEnabled) {
            if (m_blurCallback) m_blurCallback(false, QRect(), 28.0f, 0.0f);
            if (m_blurHelper) m_blurHelper->applyToWindow(m_window, false, QRegion());
        }
        m_lastBlurEnabled = false;
        m_lastBlurOpacity = 0.0f;
        m_lastBlurRegion = QRegion();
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
