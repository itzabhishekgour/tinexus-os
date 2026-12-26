// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DockWindow.cpp — Layer-Shell Host & Auto-Hide Controller for tinexus-dock
// ============================================================================
#include "dock/DockWindow.hpp"
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <QtCore/QEvent>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QTimer>
#include <QtGui/QScreen>
#include <QtGui/QGuiApplication>
#include <fstream>
#include <sstream>
#include <vector>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

namespace tinexus::dock {

class TripwireEventFilter : public QObject {
public:
    explicit TripwireEventFilter(DockWindow* owner) : QObject(owner), m_owner(owner) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Enter ||
            event->type() == QEvent::HoverEnter ||
            event->type() == QEvent::MouseMove ||
            event->type() == QEvent::MouseButtonPress) {
            if (m_owner) {
                m_owner->onTripwireEntered();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    DockWindow* m_owner{nullptr};
};

class MainWindowLeaveFilter : public QObject {
public:
    explicit MainWindowLeaveFilter(DockWindow* owner) : QObject(owner), m_owner(owner) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave) {
            if (m_owner) {
                emit m_owner->pointerLeft();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    DockWindow* m_owner{nullptr};
};

DockWindow::DockWindow(QObject* parent)
    : QObject(parent)
{
}

DockWindow::~DockWindow() {
    if (m_tripwireWindow) {
        m_tripwireWindow->hide();
        delete m_tripwireWindow;
        m_tripwireWindow = nullptr;
    }
}

bool DockWindow::init(QQuickWindow* mainWindow, QQmlApplicationEngine* engine, int baseExclusiveZone) {
    m_mainWindow = mainWindow;
    m_baseExclusiveZone = m_restInTrayMode ? 0 : baseExclusiveZone;
    m_currentExclusiveZone = m_restInTrayMode ? 0 : baseExclusiveZone;

    if (!m_mainWindow) {
        tinexus::log::error("[DockWindow] init called with null mainWindow");
        return false;
    }

    setupMainWindowLayerShell();
    setupTripwireWindow(engine);
    m_mainWindow->installEventFilter(new MainWindowLeaveFilter(this));

    tinexus::log::info("[DockWindow] Initialized successfully (restInTrayMode={}, BaseExclusiveZone={})",
                       m_restInTrayMode, m_baseExclusiveZone);
    return true;
}

void DockWindow::setRestInTrayMode(bool enabled) {
    m_restInTrayMode = enabled;
    if (m_restInTrayMode) {
        applyExclusiveZone(0);
        if (m_tripwireWindow) {
            m_tripwireWindow->hide();
        }
    }
}

void DockWindow::setRestInTrayVisible(bool visible) {
    m_restInTrayVisible = visible;
    applyExclusiveZone(0);

    if (m_restInTrayVisible) {
        if (auto* trayTeardown = findChild<QTimer*>(QStringLiteral("restInTrayHideTeardownTimer"))) {
            trayTeardown->stop();
        }
        if (m_tripwireWindow) {
            const bool needTripwire =
                m_restInTrayVisible &&
                (m_autoHideState == AutoHideState::Hidden) &&
                (m_autoHideEnabled || m_restInTrayMode);
            if (needTripwire) {
                setTripwireZone(m_tripwireZoneX, m_tripwireZoneW);
                m_tripwireWindow->show();
            } else {
                m_tripwireWindow->hide();
            }
        }
        if (m_mainWindow) {
            if (m_autoHideState == AutoHideState::Hidden) {
                static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
                m_inputRegionRect = QRect();
                m_mainWindow->setMask(kEmptyInputMask);
                if (m_mainWindow->isVisible()) {
                    m_mainWindow->setVisible(false);
                }
            } else if (!m_mainWindow->isVisible()) {
                m_mainWindow->show();
            }
        }
    } else {
        m_inputRegionRect = QRect();
        if (auto* teardownTimer = findChild<QTimer*>(QStringLiteral("dockHideTeardownTimer"))) {
            teardownTimer->stop();
        }
        if (m_tripwireWindow) {
            m_tripwireWindow->hide();
        }
        auto* trayTeardown = findChild<QTimer*>(QStringLiteral("restInTrayHideTeardownTimer"));
        if (!trayTeardown) {
            trayTeardown = new QTimer(this);
            trayTeardown->setObjectName(QStringLiteral("restInTrayHideTeardownTimer"));
            trayTeardown->setSingleShot(true);
            QObject::connect(trayTeardown, &QTimer::timeout, this, [this]() {
                if (!m_restInTrayVisible) {
                    emit blurRegionUpdated(0, 0, 0, 0, 0.0, false);
                    if (m_mainWindow) {
                        static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
                        m_mainWindow->setMask(kEmptyInputMask);
                        if (m_mainWindow->isVisible()) {
                            m_mainWindow->setVisible(false);
                        }
                    }
                }
            });
        }
        if (m_mainWindow) {
            static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
            m_mainWindow->setMask(kEmptyInputMask);
            if (m_mainWindow->isVisible() && m_autoHideState != AutoHideState::Hidden) {
                trayTeardown->start(195);
            } else {
                trayTeardown->stop();
                if (m_mainWindow->isVisible()) {
                    m_mainWindow->setVisible(false);
                }
                emit blurRegionUpdated(0, 0, 0, 0, 0.0, false);
            }
        } else {
            emit blurRegionUpdated(0, 0, 0, 0, 0.0, false);
        }
    }
    emit restInTrayVisibleChanged(m_restInTrayVisible);
}

void DockWindow::setupMainWindowLayerShell() {
    if (!m_mainWindow) return;

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    auto* lsWin = LayerShellQt::Window::get(m_mainWindow);
    if (lsWin) {
        // Multi-monitor output affinity: bind explicitly to primary screen
        QScreen* targetScreen = m_mainWindow->screen() ? m_mainWindow->screen() : QGuiApplication::primaryScreen();
        if (targetScreen) {
            m_mainWindow->setScreen(targetScreen);
            lsWin->setScreen(targetScreen);
            lsWin->setWantsToBeOnActiveScreen(false);
        }

        // Decision A: LayerTop — dock sits above normal windows
        lsWin->setLayer(LayerShellQt::Window::LayerTop);

        // Bottom edge anchoring: full width
        lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(
            LayerShellQt::Window::AnchorBottom |
            LayerShellQt::Window::AnchorLeft   |
            LayerShellQt::Window::AnchorRight));

        lsWin->setExclusiveZone(m_currentExclusiveZone);
        lsWin->setScope(QStringLiteral("dock"));
        lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);

        tinexus::log::info("[DockWindow] MainWindow LayerShell configured: Layer=TOP, Scope=dock, Screen={}, ExclusiveZone={}",
                           targetScreen ? targetScreen->name().toStdString() : "primary",
                           m_currentExclusiveZone);
    } else {
        tinexus::log::warn("[DockWindow] LayerShellQt::Window::get returned nullptr for mainWindow");
    }

    // Connect primary screen change listener to maintain output affinity during hotplug
    QObject::connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen*) {
        syncPrimaryScreenAffinity();
    });
    QObject::connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen*) {
        syncPrimaryScreenAffinity();
    });
    const QString outputsPath = QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs");
    if (QFileInfo::exists(outputsPath)) {
        m_outputsWatcher.addPath(outputsPath);
    }
    QObject::connect(&m_outputsWatcher, &QFileSystemWatcher::fileChanged, this, [this, outputsPath]() {
        if (QFileInfo::exists(outputsPath) && !m_outputsWatcher.files().contains(outputsPath)) {
            m_outputsWatcher.addPath(outputsPath);
        }
        syncPrimaryScreenAffinity();
    });
    syncPrimaryScreenAffinity();
#else
    tinexus::log::warn("[DockWindow] LayerShellQt not linked — standard QWindow fallback");
#endif
}

void DockWindow::syncPrimaryScreenAffinity() {
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    if (!m_mainWindow) return;
    QString preferred;
    const std::string outputsPath = tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs";
    std::ifstream ifs(outputsPath);
    if (ifs.is_open()) {
        std::string line;
        while (std::getline(ifs, line)) {
            if (!line.starts_with("output|")) continue;
            std::vector<std::string> cols;
            std::stringstream ss(line);
            std::string item;
            while (std::getline(ss, item, '|')) cols.push_back(item);
            if (cols.size() >= 14 && cols[13] == "1") {
                preferred = QString::fromStdString(cols[1]);
                break;
            }
        }
    }
    QScreen* newScreen = QGuiApplication::primaryScreen();
    if (!preferred.isEmpty()) {
        for (QScreen* s : QGuiApplication::screens()) {
            if (s && s->name() == preferred) { newScreen = s; break; }
        }
    }
    if (!newScreen || m_mainWindow->screen() == newScreen) return;
    tinexus::log::info("[DockWindow] Primary screen updated to '{}' — updating LayerShell output affinity",
                       newScreen->name().toStdString());
    m_mainWindow->setScreen(newScreen);
    if (auto* win = LayerShellQt::Window::get(m_mainWindow)) {
        win->setScreen(newScreen);
        win->setWantsToBeOnActiveScreen(false);
    }
    if (m_tripwireWindow) {
        m_tripwireWindow->setScreen(newScreen);
        if (auto* lsTrip = LayerShellQt::Window::get(m_tripwireWindow)) {
            lsTrip->setScreen(newScreen);
        }
        m_tripwireWindow->resize(newScreen->geometry().width(), 2);
        setTripwireZone(m_tripwireZoneX, m_tripwireZoneW);
    }
#endif
}

void DockWindow::setupTripwireWindow(QQmlApplicationEngine*) {
    m_tripwireWindow = new QQuickWindow();
    m_tripwireWindow->setColor(Qt::transparent);
    m_tripwireWindow->setFlags(Qt::FramelessWindowHint);
    int screen_w = 1920;
    if (m_mainWindow && m_mainWindow->screen()) {
        screen_w = m_mainWindow->screen()->geometry().width();
    } else if (QGuiApplication::primaryScreen()) {
        screen_w = QGuiApplication::primaryScreen()->geometry().width();
    }
    m_tripwireWindow->resize(screen_w > 0 ? screen_w : 1920, 2);

    auto* filter = new TripwireEventFilter(this);
    m_tripwireWindow->installEventFilter(filter);

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    auto* lsTrip = LayerShellQt::Window::get(m_tripwireWindow);
    if (lsTrip) {
        lsTrip->setLayer(LayerShellQt::Window::LayerTop);
        lsTrip->setAnchors(LayerShellQt::Window::Anchors::fromInt(
            LayerShellQt::Window::AnchorBottom |
            LayerShellQt::Window::AnchorLeft   |
            LayerShellQt::Window::AnchorRight));
        lsTrip->setExclusiveZone(0);
        lsTrip->setScope(QStringLiteral("dock-tripwire"));
        lsTrip->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);

        tinexus::log::info("[DockWindow] Tripwire LayerShell configured: 2px edge surface on LayerTop");
    }
#endif

    // Tripwire starts hidden until dock enters Hidden state
    m_tripwireWindow->setVisible(false);
    setTripwireZone(std::max(0, (screen_w - 260) / 2), std::min(screen_w, 260));
}

void DockWindow::setTripwireZone(int x, int width) {
    m_tripwireZoneX = x;
    m_tripwireZoneW = width;
    if (!m_tripwireWindow) return;
    const int winW = m_tripwireWindow->width() > 0 ? m_tripwireWindow->width() : 1920;
    const int zw = (width > 0) ? std::min(winW, std::max(48, width)) : std::min(winW, 260);
    const int zx = (x >= 0) ? std::clamp(x, 0, std::max(0, winW - zw)) : std::max(0, (winW - zw) / 2);
    m_tripwireWindow->setMask(QRegion(zx, 0, zw, 2));
}

void DockWindow::applyExclusiveZone(int zone) {
    if (m_restInTrayMode) {
        zone = 0;
    }
    if (m_currentExclusiveZone == zone) return;
    m_currentExclusiveZone = zone;

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
    if (m_mainWindow) {
        auto* lsWin = LayerShellQt::Window::get(m_mainWindow);
        if (lsWin) {
            lsWin->setExclusiveZone(zone);
            tinexus::log::info("[DockWindow] Dynamic LayerShell exclusive zone adjusted to {}", zone);
        }
    }
#endif

    emit exclusiveZoneChanged(zone);
}

void DockWindow::setAutoHideEnabled(bool enabled) {
    if (m_autoHideEnabled == enabled) return;
    m_autoHideEnabled = enabled;
    tinexus::log::info("[DockWindow] setAutoHideEnabled: {}", enabled);

    if (!m_autoHideEnabled) {
        // Disabled: dock must stay visible with full exclusive zone
        setAutoHideState(AutoHideState::Visible);
        applyExclusiveZone(m_baseExclusiveZone);
        if (m_tripwireWindow) m_tripwireWindow->hide();
    } else {
        const bool allowTrip = !m_restInTrayMode || m_restInTrayVisible;
        if (m_autoHideState == AutoHideState::Visible) {
            applyExclusiveZone(m_baseExclusiveZone);
            if (m_tripwireWindow) m_tripwireWindow->hide();
        } else if (m_autoHideState == AutoHideState::Hidden) {
            applyExclusiveZone(0);
            if (m_tripwireWindow) m_tripwireWindow->setVisible(allowTrip);
        }
    }

    emit autoHideEnabledChanged(m_autoHideEnabled);
}

void DockWindow::setAutoHideState(AutoHideState state) {
    if (m_autoHideState == state) return;
    m_autoHideState = state;
    tinexus::log::info("[DockWindow] autoHideState changed to {}", static_cast<int>(state));

    auto* teardownTimer = findChild<QTimer*>(QStringLiteral("dockHideTeardownTimer"));
    if (!teardownTimer) {
        teardownTimer = new QTimer(this);
        teardownTimer->setObjectName(QStringLiteral("dockHideTeardownTimer"));
        teardownTimer->setSingleShot(true);
        QObject::connect(teardownTimer, &QTimer::timeout, this, [this]() {
            if (m_autoHideState == AutoHideState::Hidden) {
                emit blurRegionUpdated(0, 0, 0, 0, 0.0, false);
                if (m_restInTrayMode && m_mainWindow && m_mainWindow->isVisible()) {
                    static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
                    m_mainWindow->setMask(kEmptyInputMask);
                    m_mainWindow->setVisible(false);
                }
            }
        });
    }

    if (m_autoHideState == AutoHideState::Hidden) {
        applyExclusiveZone(0);
        // Make main surface immediately click-through via off-surface 1x1 mask (Qt treats QRegion() as NO mask = full surface!)
        updateInputRegion(0, 0, 0, 0);
        if ((m_autoHideEnabled || m_restInTrayMode) && m_tripwireWindow && (!m_restInTrayMode || m_restInTrayVisible)) {
            setTripwireZone(m_tripwireZoneX, m_tripwireZoneW);
            m_tripwireWindow->show();
        }
        // Keep compositor blur region active briefly during the 180ms slide-down animation, then unmap surface
        teardownTimer->start(195);
    } else if (m_autoHideState == AutoHideState::Visible) {
        teardownTimer->stop();
        if (m_restInTrayMode && m_restInTrayVisible && m_mainWindow && !m_mainWindow->isVisible()) {
            m_mainWindow->show();
        }
        // Fix: always maintain baseExclusiveZone while Visible
        applyExclusiveZone(m_baseExclusiveZone);
        if (!m_inputRegionRect.isEmpty()) {
            updateInputRegion(m_inputRegionRect.x(), m_inputRegionRect.y(),
                              m_inputRegionRect.width(), m_inputRegionRect.height());
        }
        if (m_tripwireWindow) {
            m_tripwireWindow->hide();
        }
    } else if (m_autoHideState == AutoHideState::Peaking) {
        teardownTimer->stop();
        if (m_restInTrayMode && m_restInTrayVisible && m_mainWindow && !m_mainWindow->isVisible()) {
            m_mainWindow->show();
        }
        applyExclusiveZone(0);
    }

    emit autoHideStateChanged(static_cast<int>(m_autoHideState));
}

void DockWindow::setAutoHideStateInt(int state) {
    setAutoHideState(static_cast<AutoHideState>(state));
}

void DockWindow::setBaseExclusiveZone(int zone) {
    if (m_baseExclusiveZone == zone) return;
    m_baseExclusiveZone = zone;
    tinexus::log::info("[DockWindow] setBaseExclusiveZone: {}", zone);
    if (m_autoHideState == AutoHideState::Visible) {
        applyExclusiveZone(m_baseExclusiveZone);
    }
}

void DockWindow::updateInputRegion(int x, int y, int width, int height) {
    if (!m_mainWindow) return;

    if (m_restInTrayMode) {
        if (!m_restInTrayVisible || m_autoHideState == AutoHideState::Hidden || width <= 0 || height <= 0) {
            // Qt6 Wayland interprets QRegion() as "clear mask = entire surface accepts input".
            // Use an off-surface 1x1 QRegion(-16, -16, 1, 1) so wl_surface.input_region clips to empty (0x0).
            static const QRegion kEmptyInputMask(QRect(-16, -16, 1, 1));
            m_inputRegionRect = QRect();
            m_mainWindow->setMask(kEmptyInputMask);
            return;
        }
        const QRect rect(x, y, width, height);
        if (m_inputRegionRect != rect) {
            m_inputRegionRect = rect;
            m_mainWindow->setMask(QRegion(rect));
        }
        return;
    }

    if (m_autoHideState == AutoHideState::Hidden || width <= 0 || height <= 0) {
        // Keep a bottom 2px hover/reveal strip interactive at all times so
        // wl_surface.set_input_region never collapses to an empty (0,0,0,0) or offscreen mask.
        const int winW = m_mainWindow->width() > 0 ? m_mainWindow->width() : 1920;
        const int winH = m_mainWindow->height() > 0 ? m_mainWindow->height() : 140;
        const int stripW = width > 0 ? std::min(winW, width) : std::min(winW, 420);
        const int stripX = width > 0 ? std::clamp(x, 0, std::max(0, winW - stripW)) : std::max(0, (winW - stripW) / 2);
        const QRect revealStrip(stripX, std::max(0, winH - 2), std::max(1, stripW), 2);
        if (m_inputRegionRect != revealStrip) {
            m_inputRegionRect = revealStrip;
            m_mainWindow->setMask(QRegion(revealStrip));
            tinexus::log::debug("[DockWindow] Wayland input region set to bottom reveal strip: QRect(x={} y={} w={} h={})",
                                revealStrip.x(), revealStrip.y(), revealStrip.width(), revealStrip.height());
        }
        return;
    }

    const QRect rect(x, y, width, height);
    if (m_inputRegionRect != rect) {
        m_inputRegionRect = rect;
        m_mainWindow->setMask(QRegion(rect));
        tinexus::log::debug("[DockWindow] Wayland input region mask updated: QRect(x={} y={} w={} h={})",
                            x, y, width, height);
    }
}

void DockWindow::updateBlurRegion(int x, int y, int width, int height, double cornerRadius, bool visible) {
    const auto* teardownTimer = findChild<QTimer*>(QStringLiteral("dockHideTeardownTimer"));
    const auto* trayTeardown = findChild<QTimer*>(QStringLiteral("restInTrayHideTeardownTimer"));
    const bool allowDuringHideAnim =
        ((!m_restInTrayMode || m_restInTrayVisible) && m_autoHideState != AutoHideState::Hidden) ||
        (teardownTimer && teardownTimer->isActive()) ||
        (trayTeardown && trayTeardown->isActive());
    emit blurRegionUpdated(x, y, width, height, cornerRadius,
                           visible && allowDuringHideAnim && width > 0 && height > 0);
}

void DockWindow::requestHide() {
    emit hideRequested();
}

void DockWindow::requestReveal() {
    emit revealRequested();
}

void DockWindow::requestPeak() {
    emit peakRequested();
}

void DockWindow::toggleAutoHide() {
    setAutoHideEnabled(!m_autoHideEnabled);
}

void DockWindow::onTripwireEntered() {
    tinexus::log::info("[DockWindow] Pointer hit 2px tripwire edge — triggering reveal");
    requestReveal();
}

void DockWindow::onWindowStateChanged(bool hasMaximized) {
    tinexus::log::info("[DockWindow] onWindowStateChanged: hasMaximized={}", hasMaximized);
    if (hasMaximized) {
        setAutoHideEnabled(true);
        setAutoHideState(AutoHideState::Hidden);
        requestHide();
    } else {
        setAutoHideEnabled(false);
        setAutoHideState(AutoHideState::Visible);
        requestReveal();
    }
}

} // namespace tinexus::dock

#include "moc_DockWindow.cpp"
