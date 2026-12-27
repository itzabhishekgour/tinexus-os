// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// RestInTrayPopup.hpp — Layer-Shell Window-List Popover for Grouped RestInTray
// ============================================================================
#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRect>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtGui/QRegion>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <functional>
#include <memory>

namespace tinexus::common::ui {
struct WaylandBlurHelper;
}

namespace tinexus::dock {

class RestInTrayPopup : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openStateChanged)
    Q_PROPERTY(double popupX READ popupX NOTIFY geometryChanged)
    Q_PROPERTY(double popupY READ popupY NOTIFY geometryChanged)
    Q_PROPERTY(double popupWidth READ popupWidth NOTIFY geometryChanged)
    Q_PROPERTY(double popupHeight READ popupHeight NOTIFY geometryChanged)
    Q_PROPERTY(QString appId READ appId NOTIFY groupChanged)
    Q_PROPERTY(QString appName READ appName NOTIFY groupChanged)
    Q_PROPERTY(QString iconUrl READ iconUrl NOTIFY groupChanged)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY groupChanged)

public:
    explicit RestInTrayPopup(QObject* parent = nullptr);
    ~RestInTrayPopup() override;

    bool init(QQmlApplicationEngine* engine);

    [[nodiscard]] bool isOpen() const { return m_isOpen; }
    [[nodiscard]] double popupX() const { return m_popupX; }
    [[nodiscard]] double popupY() const { return m_popupY; }
    [[nodiscard]] double popupWidth() const { return m_popupWidth; }
    [[nodiscard]] double popupHeight() const { return m_popupHeight; }
    [[nodiscard]] QString appId() const { return m_appId; }
    [[nodiscard]] QString appName() const { return m_appName; }
    [[nodiscard]] QString iconUrl() const { return m_iconUrl; }
    [[nodiscard]] QVariantList windows() const { return m_windows; }
    [[nodiscard]] QQuickWindow* window() const { return m_window; }

    void showGroup(const QString& appId,
                   const QString& appName,
                   const QString& iconUrl,
                   const QVariantList& windows,
                   double anchorCenterX,
                   double anchorTopY);
    void updateScreenGeometry(double width, double height);
    void hideImmediate();

    using BlurRegionCallback = std::function<void(bool visible, const QRect& rect, float cornerRadius, float opacity)>;
    void setBlurRegionCallback(BlurRegionCallback cb) { m_blurCallback = std::move(cb); }

    Q_INVOKABLE void scheduleHide(int delayMs = 200);
    Q_INVOKABLE void cancelHide();
    Q_INVOKABLE void setPopupHovered(bool hovered);

signals:
    void openStateChanged();
    void geometryChanged();
    void groupChanged();

private:
    void setupLayerShell();
    void computeGeometry();
    void applyInputMask();
    void applyBlurRegion();

    QQuickWindow* m_window{nullptr};
    QPointer<QQuickItem> m_materialLayer;
    std::unique_ptr<tinexus::common::ui::WaylandBlurHelper> m_blurHelper;
    QRegion m_lastBlurRegion;
    float   m_lastBlurOpacity{0.0f};
    bool    m_lastBlurEnabled{false};
    BlurRegionCallback m_blurCallback;
    QTimer m_hideTimer;
    QTimer m_closeTimer;
    bool m_isOpen{false};
    bool m_popupHovered{false};

    QString m_appId;
    QString m_appName;
    QString m_iconUrl;
    QVariantList m_windows;

    double m_anchorCenterX{960.0};
    double m_anchorTopY{1000.0};
    double m_screenWidth{1920.0};
    double m_screenHeight{1080.0};
    double m_popupX{800.0};
    double m_popupY{800.0};
    double m_popupWidth{288.0};
    double m_popupHeight{144.0};
};

} // namespace tinexus::dock
