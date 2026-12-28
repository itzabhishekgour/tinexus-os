// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "ShellBridge.hpp"
#include <common/logger.hpp>

#include <QtCore/QEvent>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtQuick/QQuickWindow>

namespace tinexus::shell {

// Single owner of focus-loss flyout auto-dismiss and the exclusive-keyboard grace timer.
class ShellFocusFilter final : public QObject {
public:
    ShellFocusFilter(QQuickWindow* win, ShellBridge* bridge)
        : QObject(win), m_win(win), m_bridge(bridge) {
        m_exclusiveArmTimer.setSingleShot(true);
        m_exclusiveArmTimer.setInterval(300);
        QObject::connect(&m_exclusiveArmTimer, &QTimer::timeout, this, [this]() {
            if (m_win && m_win->isActive() && hasAnyOpenFlyout()) {
                m_flyoutFocusArmed = true;
                m_allowFocusDismiss = true;
            }
        });
    }

    [[nodiscard]] bool hasAnyOpenFlyout() const {
        if (!m_bridge) return false;
        return m_bridge->logoMenuOpen() || m_bridge->appMenuOpen() ||
               m_bridge->appGridOpen() || m_bridge->calendarOpen() ||
               m_bridge->notificationsOpen() || m_bridge->volumeFlyoutOpen() ||
               m_bridge->brightnessFlyoutOpen() || m_bridge->wifiFlyoutOpen() ||
               m_bridge->auraHubOpen() || m_bridge->clipboardHistoryOpen() ||
               m_bridge->powerConfirmationOpen() || m_bridge->powerMenuOpen() ||
               m_bridge->shutdownPhase() != QLatin1String("idle") ||
               m_bridge->notchExpanded();
    }

    [[nodiscard]] bool isExclusiveOpen() const {
        if (!m_bridge) return false;
        return m_bridge->clipboardHistoryOpen() || m_bridge->appGridOpen();
    }

    void syncArmState() {
        if (!m_bridge || !hasAnyOpenFlyout()) {
            m_exclusiveArmTimer.stop();
            m_flyoutFocusArmed = false;
            m_allowFocusDismiss = false;
            return;
        }
        if (isExclusiveOpen()) {
            // Delay dismiss arming while exclusive keyboard grab settles.
            m_flyoutFocusArmed = false;
            m_allowFocusDismiss = false;
            m_exclusiveArmTimer.start();
        } else {
            m_exclusiveArmTimer.stop();
            m_allowFocusDismiss = true;
            if (m_win && m_win->isActive()) {
                m_flyoutFocusArmed = true;
            } else {
                m_flyoutFocusArmed = false;
            }
        }
    }

    [[nodiscard]] bool isArmed() const { return m_flyoutFocusArmed; }
    [[nodiscard]] bool allowFocusDismiss() const { return m_allowFocusDismiss; }

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (!m_win || !m_bridge) {
            return QObject::eventFilter(obj, ev);
        }
        const auto t = ev->type();
        if (t == QEvent::FocusIn || t == QEvent::ActivationChange) {
            if (m_win->isActive() && hasAnyOpenFlyout()) {
                if (isExclusiveOpen()) {
                    if (!m_allowFocusDismiss && !m_exclusiveArmTimer.isActive()) {
                        m_exclusiveArmTimer.start();
                    }
                } else {
                    m_exclusiveArmTimer.stop();
                    m_allowFocusDismiss = true;
                    m_flyoutFocusArmed = true;
                }
            }
        }
        if (t == QEvent::FocusOut || t == QEvent::ActivationChange) {
            if (!m_win->isActive()) {
                const bool anyOpen = hasAnyOpenFlyout();
                const bool exclusive = isExclusiveOpen();
                if (anyOpen && !m_bridge->aptUpdateOpen() &&
                    m_bridge->shutdownPhase() == QLatin1String("idle") &&
                    m_flyoutFocusArmed &&
                    (!exclusive || m_allowFocusDismiss)) {
                    tinexus::log::info("[shell] Focus lost — auto-dismissing active flyout");
                    m_flyoutFocusArmed = false;
                    m_allowFocusDismiss = false;
                    m_exclusiveArmTimer.stop();
                    m_bridge->closeAllFlyouts();
                }
            }
        }
        return QObject::eventFilter(obj, ev);
    }

private:
    QQuickWindow* m_win{nullptr};
    ShellBridge* m_bridge{nullptr};
    QTimer m_exclusiveArmTimer;
    bool m_flyoutFocusArmed{false};
    bool m_allowFocusDismiss{false};
};

} // namespace tinexus::shell
