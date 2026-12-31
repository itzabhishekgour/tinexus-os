// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QQuickPaintedItem>
#include <QFont>
#include <QFontMetricsF>
#include <QColor>
#include <QElapsedTimer>
#include <QTimer>
#include "TerminalBridge.hpp"

namespace tinexus::terminal {

class TerminalCanvas : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(TerminalBridge* bridge READ bridge WRITE setBridge NOTIFY bridgeChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)

public:
    explicit TerminalCanvas(QQuickItem* parent = nullptr);
    ~TerminalCanvas() override = default;

    TerminalBridge* bridge() const noexcept { return m_bridge; }
    void setBridge(TerminalBridge* bridge);
    bool hasSelection() const noexcept { return m_sel_start_row >= 0 && m_sel_end_row >= 0; }

    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();

    void paint(QPainter* painter) override;

signals:
    void bridgeChanged();
    void selectionChanged();
    void contextMenuRequested(qreal x, qreal y);
    void searchRequested();
    void newTabRequested();
    void closeTabRequested();
    void nextTabRequested();
    void prevTabRequested();
    void settingsRequested();

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void updateFontMetrics();
    void notifyResize();
    void onAutoScrollTick();
    bool isCellSelected(int r, int c) const noexcept;
    void normalizeSelection(int& s_r, int& s_c, int& e_r, int& e_c) const noexcept;
    void cellFromPos(const QPointF& pos, int& row, int& col) const noexcept;
    QString cellGrapheme(const TerminalCell& cell) const;

    TerminalBridge* m_bridge{nullptr};
    QFont           m_font;
    QFont           m_fontBold;
    QFont           m_fontItalic;
    QFont           m_fontBoldItalic;
    qreal           m_cell_width{9.0};
    qreal           m_cell_height{18.0};
    qreal           m_font_ascent{14.0};
    qreal           m_pad_x{10.0};
    qreal           m_pad_y{8.0};
    qreal           m_wheel_accum_px{0.0};

    QTimer          m_autoscroll_timer;
    QPointF         m_last_drag_pos;
    int             m_autoscroll_dir{0}; // -1=up, 0=none, +1=down

    QElapsedTimer   m_click_timer;
    int             m_click_count{0};
    int             m_last_click_row{-1};
    int             m_last_click_col{-1};
    int             m_last_mouse_row{-1};
    int             m_last_mouse_col{-1};
    int             m_mouse_drag_button{0};

    bool m_selecting{false};
    bool m_dragged{false};
    int  m_sel_start_row{-1};
    int  m_sel_start_col{-1};
    int  m_sel_end_row{-1};
    int  m_sel_end_col{-1};
    int  m_hover_row{-1};
    int  m_hover_col{-1};
    QString m_hover_url;
    QString m_preedit_text;
};

} // namespace tinexus::terminal
