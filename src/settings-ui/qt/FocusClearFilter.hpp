// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QEvent>
#include <QMouseEvent>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

namespace tinexus::settings_ui {

class FocusClearFilter final : public QObject {
public:
    explicit FocusClearFilter(QQuickWindow* window)
        : QObject(window), m_window(window) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == m_window && event->type() == QEvent::MouseButtonPress && m_window) {
            QQuickItem* focused = m_window->activeFocusItem();
            if (focused && (focused->inherits("QQuickTextInput") || focused->inherits("QQuickTextEdit"))) {
                const auto* mouseEvent = static_cast<QMouseEvent*>(event);
                const QPointF scenePos = mouseEvent->scenePosition();
                QQuickItem* container = focused;
                for (QQuickItem* p = focused; p != nullptr; p = p->parentItem()) {
                    if (p->objectName() == QStringLiteral("sidebarSearchBox")) {
                        container = p;
                        break;
                    }
                }
                const QRectF bounds = container->mapRectToScene(
                    QRectF(QPointF(0.0, 0.0), container->size())).adjusted(-2.0, -2.0, 2.0, 2.0);
                if (!bounds.contains(scenePos)) {
                    focused->setFocus(false, Qt::MouseFocusReason);
                }
            }
        }
        return false;
    }

private:
    QQuickWindow* m_window = nullptr;
};

} // namespace tinexus::settings_ui
