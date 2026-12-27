// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtGui/QColor>
#include <cstdint>

class QQmlApplicationEngine;
class QQuickWindow;
class QScreen;

namespace tinexus::files {

class DesktopBlurClient;

// Hosts the desktop context menu on an independent LayerOverlay surface
// (scope "tinexus-desktop-menu") so Dual-Kawase blur runs strictly behind
// the menu card instead of blurring the LayerBottom desktop surface itself.
class DesktopMenuOverlay final : public QObject {
    Q_OBJECT

public:
    explicit DesktopMenuOverlay(QQmlApplicationEngine* engine,
                                DesktopBlurClient* blurClient,
                                const QString& qmlPath,
                                QObject* parent = nullptr);
    ~DesktopMenuOverlay() override;

    bool init();

    Q_INVOKABLE void openMenu(QObject* ownerWindow,
                              const QString& screenName,
                              double anchorX,
                              double anchorY,
                              const QVariantList& items,
                              bool darkMode,
                              const QColor& accentColor,
                              const QColor& accentBtnText);
    Q_INVOKABLE void closeMenu();
    Q_INVOKABLE void notifyClosed();
    Q_INVOKABLE void notifyItemTriggered(const QString& itemId);

private:
    void configureLayerShell(QScreen* screen);
    QScreen* resolveScreen(const QString& screenName) const;

    QQmlApplicationEngine* m_engine{nullptr};
    DesktopBlurClient* m_blurClient{nullptr};
    QString m_qmlPath;
    QPointer<QQuickWindow> m_window;
    QPointer<QObject> m_ownerWindow;
    bool m_isOpen{false};
    bool m_switchingOwner{false};
    uint64_t m_openGeneration{0};
};

} // namespace tinexus::files
