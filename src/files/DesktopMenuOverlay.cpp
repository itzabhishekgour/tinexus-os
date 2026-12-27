// SPDX-License-Identifier: GPL-2.0-or-later
#include "DesktopMenuOverlay.hpp"
#include "DesktopBlurClient.hpp"

#include <common/logger.hpp>

#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickWindow>

#ifdef TINEXUS_HAS_LAYER_SHELL
#include <LayerShellQt/Window>
#endif

namespace tinexus::files {

DesktopMenuOverlay::DesktopMenuOverlay(QQmlApplicationEngine* engine,
                                       DesktopBlurClient* blurClient,
                                       const QString& qmlPath,
                                       QObject* parent)
    : QObject(parent)
    , m_engine(engine)
    , m_blurClient(blurClient)
    , m_qmlPath(qmlPath)
{
}

DesktopMenuOverlay::~DesktopMenuOverlay() {
    if (m_blurClient) {
        m_blurClient->updateMenuBlurRegions(false, 0, 0, 0, 0, 11.0, 0.0,
                                            false, 0, 0, 0, 0, 11.0, 0.0);
    }
    if (m_window) {
        m_window->close();
        m_window->deleteLater();
    }
}

bool DesktopMenuOverlay::init() {
    if (!m_engine || m_qmlPath.isEmpty() || !QFileInfo::exists(m_qmlPath)) {
        tinexus::log::error("[desktop] DesktopMenuWindow.qml not found: '{}'", m_qmlPath.toStdString());
        return false;
    }

    QQmlComponent comp(m_engine, QUrl::fromLocalFile(m_qmlPath));
    if (comp.isError()) {
        for (const auto& err : comp.errors()) {
            tinexus::log::error("[desktop] DesktopMenuWindow.qml error: {}", err.toString().toStdString());
        }
        return false;
    }

    QObject* obj = comp.create(m_engine->rootContext());
    auto* win = qobject_cast<QQuickWindow*>(obj);
    if (!win) {
        if (obj) obj->deleteLater();
        tinexus::log::error("[desktop] DesktopMenuWindow.qml root is not a QQuickWindow");
        return false;
    }

    m_window = win;
    m_window->setColor(Qt::transparent);
    configureLayerShell(QGuiApplication::primaryScreen());
    m_window->setVisible(false);
    return true;
}

void DesktopMenuOverlay::configureLayerShell(QScreen* screen) {
    if (!m_window) return;
    if (screen) {
        m_window->setScreen(screen);
        m_window->setGeometry(screen->geometry());
    }
#ifdef TINEXUS_HAS_LAYER_SHELL
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen")) {
        if (auto* lsWin = LayerShellQt::Window::get(m_window)) {
            lsWin->setLayer(LayerShellQt::Window::LayerOverlay);
            lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                LayerShellQt::Window::AnchorTop |
                LayerShellQt::Window::AnchorBottom |
                LayerShellQt::Window::AnchorLeft |
                LayerShellQt::Window::AnchorRight));
            // Match LayerBottom desktop surface bounds (usable_area) so anchor coordinates align 1:1.
            lsWin->setExclusiveZone(0);
            lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
            lsWin->setScope(QStringLiteral("tinexus-desktop-menu"));
            if (screen) {
                lsWin->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
            }
        }
    }
#endif
}

QScreen* DesktopMenuOverlay::resolveScreen(const QString& screenName) const {
    if (!screenName.isEmpty()) {
        for (QScreen* sc : QGuiApplication::screens()) {
            if (sc && sc->name() == screenName) {
                return sc;
            }
        }
    }
    return QGuiApplication::primaryScreen();
}

void DesktopMenuOverlay::openMenu(QObject* ownerWindow,
                                  const QString& screenName,
                                  double anchorX,
                                  double anchorY,
                                  const QVariantList& items,
                                  bool darkMode,
                                  const QColor& accentColor,
                                  const QColor& accentBtnText) {
    if (!m_window) return;

    QPointer<QObject> prevOwner = m_ownerWindow;
    ++m_openGeneration;
    m_isOpen = true;
    m_ownerWindow = ownerWindow;
    if (prevOwner && prevOwner != ownerWindow) {
        m_switchingOwner = true;
        prevOwner->setProperty("contextMenuVisible", false);
        m_switchingOwner = false;
    }

    if (m_blurClient) {
        m_blurClient->refreshBlurState();
    }

    QScreen* targetScreen = resolveScreen(screenName);
    configureLayerShell(targetScreen);

    m_window->setProperty("darkMode", darkMode);
    m_window->setProperty("accentColor", accentColor);
    m_window->setProperty("accentBtnText", accentBtnText);
    m_window->setProperty("anchorX", anchorX);
    m_window->setProperty("anchorY", anchorY);
    m_window->setProperty("menuItems", items);
    m_window->setProperty("menuOpen", true);

    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

void DesktopMenuOverlay::closeMenu() {
    if (!m_window || m_switchingOwner) return;
    if (!m_isOpen && !m_window->isVisible()) return;

    m_isOpen = false;
    const uint64_t gen = ++m_openGeneration;

    if (m_blurClient) {
        m_blurClient->updateMenuBlurRegions(false, 0, 0, 0, 0, 11.0, 0.0,
                                            false, 0, 0, 0, 0, 11.0, 0.0);
    }
    m_window->setProperty("menuOpen", false);

    QTimer::singleShot(120, m_window, [this, gen]() {
        if (!m_isOpen && m_openGeneration == gen && m_window) {
            m_window->hide();
        }
    });
}

void DesktopMenuOverlay::notifyClosed() {
    QPointer<QObject> owner = m_ownerWindow;
    closeMenu();
    if (owner) {
        owner->setProperty("contextMenuVisible", false);
    }
}

void DesktopMenuOverlay::notifyItemTriggered(const QString& itemId) {
    QPointer<QObject> owner = m_ownerWindow;
    if (m_window) {
        m_isOpen = false;
        ++m_openGeneration;
        if (m_blurClient) {
            m_blurClient->updateMenuBlurRegions(false, 0, 0, 0, 0, 11.0, 0.0,
                                                false, 0, 0, 0, 0, 11.0, 0.0);
        }
        m_window->setProperty("menuOpen", false);
        // Hide immediately on item activation so Wayland keyboard focus returns right away
        // for inline actions (New Folder, New File, Rename).
        m_window->hide();
    }
    if (owner) {
        owner->setProperty("contextMenuVisible", false);
        if (auto* ownerWin = qobject_cast<QQuickWindow*>(owner.data())) {
            ownerWin->requestActivate();
        }
        QMetaObject::invokeMethod(owner, "handleContextMenuItem",
                                  Q_ARG(QVariant, QVariant(itemId)));
    }
}

} // namespace tinexus::files
