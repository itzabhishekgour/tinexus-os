// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariant>

namespace tinexus::settings_ui {

class DockController : public QObject {
    Q_OBJECT

    Q_PROPERTY(int dockIconSize READ dockIconSize WRITE setDockIconSize NOTIFY dockIconSizeChanged)
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY dockMagnificationChanged)
    Q_PROPERTY(double dockMagnifyScale READ dockMagnifyScale WRITE setDockMagnifyScale NOTIFY dockMagnifyScaleChanged)
    Q_PROPERTY(bool dockAutoHide READ dockAutoHide WRITE setDockAutoHide NOTIFY dockAutoHideChanged)
    Q_PROPERTY(bool dockShowHoverTitle READ dockShowHoverTitle WRITE setDockShowHoverTitle NOTIFY dockShowHoverTitleChanged)
    Q_PROPERTY(bool dockShowRunningIndicators READ dockShowRunningIndicators WRITE setDockShowRunningIndicators NOTIFY dockShowRunningIndicatorsChanged)
    Q_PROPERTY(bool dockShowIndicators READ dockShowHoverTitle WRITE setDockShowHoverTitle NOTIFY dockShowHoverTitleChanged)

public:
    explicit DockController(QObject* parent = nullptr);

    int dockIconSize() const { return m_dockIconSize; }
    bool dockMagnification() const { return m_dockMagnification; }
    double dockMagnifyScale() const { return m_dockMagnifyScale; }
    bool dockAutoHide() const { return m_dockAutoHide; }
    bool dockShowHoverTitle() const { return m_dockShowHoverTitle; }
    bool dockShowRunningIndicators() const { return m_dockShowRunningIndicators; }
    bool dockShowIndicators() const { return m_dockShowHoverTitle; }

public slots:
    void setDockIconSizeDragging(bool dragging);
    void previewDockIconSize(int size);
    void setDockIconSize(int size);
    void setDockIconSizeSilent(int size);

    void setDockMagnification(bool enabled);
    void setDockMagnificationSilent(bool enabled);

    void setDockMagnifyScaleDragging(bool dragging);
    void previewDockMagnifyScale(double scale);
    void setDockMagnifyScale(double scale);
    void setDockMagnifyScaleSilent(double scale);

    void setDockAutoHide(bool enabled);
    void setDockAutoHideSilent(bool enabled);

    void setDockShowHoverTitle(bool enabled);
    void setDockShowHoverTitleSilent(bool enabled);

    void setDockShowRunningIndicators(bool enabled);
    void setDockShowRunningIndicatorsSilent(bool enabled);

    void setDockShowIndicators(bool enabled) { setDockShowHoverTitle(enabled); }
    void setDockShowIndicatorsSilent(bool enabled) { setDockShowHoverTitleSilent(enabled); }

    void resetDefaults();

signals:
    void dockIconSizeChanged();
    void dockMagnificationChanged();
    void dockMagnifyScaleChanged();
    void dockAutoHideChanged();
    void dockShowHoverTitleChanged();
    void dockShowRunningIndicatorsChanged();
    void dockShowIndicatorsChanged();
    void settingModified(const QString& key, const QVariant& value);
    void toastRequested(const QString& message, bool isError);

private:
    void scheduleLiveDockSync(bool immediate = false);
    void pushPreferencesToDock();

    int m_dockIconSize{48};
    bool m_dockMagnification{true};
    double m_dockMagnifyScale{1.38};
    bool m_dockAutoHide{false};
    bool m_dockShowHoverTitle{true};
    bool m_dockShowRunningIndicators{true};

    bool m_draggingIconSize{false};
    bool m_draggingMagnifyScale{false};
    qint64 m_iconSizeSuppressUntilMs{0};
    qint64 m_magnifyScaleSuppressUntilMs{0};
    QTimer* m_liveSyncTimer{nullptr};
};

} // namespace tinexus::settings_ui
