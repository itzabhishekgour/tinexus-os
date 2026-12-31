// SPDX-License-Identifier: GPL-2.0-or-later
#include "TerminalCanvas.hpp"
#include <QPainter>
#include <QPainterPath>
#include <QFontDatabase>
#include <QFontInfo>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>
#include <algorithm>

namespace tinexus::terminal {

namespace {
int qtButtonToVterm(Qt::MouseButton btn) noexcept {
    if (btn == Qt::LeftButton) return 1;
    if (btn == Qt::MiddleButton) return 2;
    if (btn == Qt::RightButton) return 3;
    return 0;
}
} // namespace

TerminalCanvas::TerminalCanvas(QQuickItem* parent)
    : QQuickPaintedItem(parent) {
    setFlag(ItemHasContents, true);
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setActiveFocusOnTab(true);

    m_font = QFont(QStringLiteral("JetBrains Mono"));
    if (!QFontInfo(m_font).exactMatch()) {
        m_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    }
    m_font.setPointSize(10);
    m_font.setStyleHint(QFont::Monospace);
    updateFontMetrics();
    m_click_timer.start();
}

void TerminalCanvas::setBridge(TerminalBridge* bridge) {
    if (m_bridge == bridge) return;

    if (m_bridge) {
        disconnect(m_bridge, nullptr, this, nullptr);
    }

    m_bridge = bridge;

    if (m_bridge) {
        connect(m_bridge, &TerminalBridge::screenDamaged, this, [this]() { update(); });
        connect(m_bridge, &TerminalBridge::cursorMoved, this, [this](int, int) { update(); });
        connect(m_bridge, &TerminalBridge::cursorStateChanged, this, [this]() { update(); });
        connect(m_bridge, &TerminalBridge::blinkStateChanged, this, [this](bool) { update(); });
        connect(m_bridge, &TerminalBridge::scrollChanged, this, [this](int) { update(); });
        connect(m_bridge, &TerminalBridge::appearanceChanged, this, [this]() { update(); });
        connect(m_bridge, &TerminalBridge::activeFocusChanged, this, [this](bool) { update(); });
        connect(m_bridge, &TerminalBridge::fontSizeChanged, this, [this](int pt) {
            m_font.setPointSize(pt);
            updateFontMetrics();
            notifyResize();
            update();
        });

        m_font.setPointSize(m_bridge->fontSize());
        updateFontMetrics();
        notifyResize();
    }

    emit bridgeChanged();
    update();
}

void TerminalCanvas::updateFontMetrics() {
    m_fontBold = m_font;
    m_fontBold.setBold(true);
    m_fontItalic = m_font;
    m_fontItalic.setItalic(true);
    m_fontBoldItalic = m_font;
    m_fontBoldItalic.setBold(true);
    m_fontBoldItalic.setItalic(true);

    QFontMetricsF fm(m_font);
    m_cell_width = std::max(6.0, fm.horizontalAdvance(QLatin1Char('M')));
    m_cell_height = std::max(12.0, fm.height());
    m_font_ascent = fm.ascent();
}

void TerminalCanvas::notifyResize() {
    if (!m_bridge || width() <= 0 || height() <= 0) return;
    const qreal availW = std::max(0.0, width() - 2.0 * m_pad_x);
    const qreal availH = std::max(0.0, height() - 2.0 * m_pad_y);
    const int cols = std::max(20, static_cast<int>(availW / m_cell_width));
    const int rows = std::max(5, static_cast<int>(availH / m_cell_height));
    m_bridge->resizeTerminal(rows, cols, static_cast<int>(availW), static_cast<int>(availH));
}

void TerminalCanvas::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.width() <= 0 || newGeometry.height() <= 0) return;
    notifyResize();
}

void TerminalCanvas::cellFromPos(const QPointF& pos, int& row, int& col) const noexcept {
    const int maxRow = m_bridge ? std::max(0, m_bridge->rows() - 1) : 0;
    const int maxCol = m_bridge ? std::max(0, m_bridge->cols() - 1) : 0;
    row = std::clamp(static_cast<int>((pos.y() - m_pad_y) / m_cell_height), 0, maxRow);
    col = std::clamp(static_cast<int>((pos.x() - m_pad_x) / m_cell_width), 0, maxCol);
}

QString TerminalCanvas::cellGrapheme(const TerminalCell& cell) const {
    QString out;
    for (uint32_t cp : cell.chars) {
        if (cp == 0 || cp == static_cast<uint32_t>(-1)) break;
        const char32_t u = static_cast<char32_t>(cp);
        out.append(QString::fromUcs4(&u, 1));
    }
    return out;
}

void TerminalCanvas::normalizeSelection(int& s_r, int& s_c, int& e_r, int& e_c) const noexcept {
    s_r = m_sel_start_row;
    s_c = m_sel_start_col;
    e_r = m_sel_end_row;
    e_c = m_sel_end_col;

    if (s_r > e_r || (s_r == e_r && s_c > e_c)) {
        std::swap(s_r, e_r);
        std::swap(s_c, e_c);
    }
}

bool TerminalCanvas::isCellSelected(int r, int c) const noexcept {
    if (m_sel_start_row < 0 || m_sel_end_row < 0) return false;

    int s_r, s_c, e_r, e_c;
    normalizeSelection(s_r, s_c, e_r, e_c);

    if (r < s_r || r > e_r) return false;
    if (r == s_r && r == e_r) {
        return c >= s_c && c <= e_c;
    }
    if (r == s_r) return c >= s_c;
    if (r == e_r) return c <= e_c;
    return true;
}

void TerminalCanvas::copySelection() {
    if (!m_bridge || !hasSelection()) return;
    int s_r, s_c, e_r, e_c;
    normalizeSelection(s_r, s_c, e_r, e_c);
    const QString sel = m_bridge->getSelectedText(s_r, s_c, e_r, e_c);
    m_bridge->copyToClipboard(sel, true);
}

void TerminalCanvas::selectAll() {
    if (!m_bridge || m_bridge->rows() <= 0 || m_bridge->cols() <= 0) return;
    m_sel_start_row = 0;
    m_sel_start_col = 0;
    m_sel_end_row = m_bridge->rows() - 1;
    m_sel_end_col = m_bridge->cols() - 1;
    emit selectionChanged();
    update();
}

void TerminalCanvas::clearSelection() {
    if (!hasSelection()) return;
    m_sel_start_row = -1;
    m_sel_start_col = -1;
    m_sel_end_row = -1;
    m_sel_end_col = -1;
    emit selectionChanged();
    update();
}

void TerminalCanvas::paint(QPainter* painter) {
    if (!painter) return;

    const bool dark = m_bridge ? m_bridge->darkMode() : true;
    QColor defaultBg = dark ? QColor(0x19, 0x18, 0x16) : QColor(0xF4, 0xF3, 0xEF);
    QColor defaultFg = dark ? QColor(0xF4, 0xF2, 0xED) : QColor(0x1A, 0x19, 0x17);
    QColor accent = m_bridge ? QColor(m_bridge->accentColor()) : QColor(0x4E, 0x88, 0xEB);
    if (!accent.isValid()) {
        accent = dark ? QColor(0x4E, 0x88, 0xEB) : QColor(0x18, 0x60, 0xDC);
    }
    const QColor accentBtnText = m_bridge ? QColor(m_bridge->accentBtnText()) : QColor(0x19, 0x18, 0x16);

    TerminalEmulator* emu = m_bridge ? m_bridge->emulator() : nullptr;
    if (emu && emu->reverse_screen()) {
        std::swap(defaultFg, defaultBg);
    }

    painter->fillRect(boundingRect(), defaultBg);

    if (!m_bridge || !emu) return;

    emu->clear_dirty_rects();
    const int rows = m_bridge->rows();
    const int cols = m_bridge->cols();
    const bool blinkOn = m_bridge->blinkState();

    painter->setRenderHint(QPainter::TextAntialiasing, true);

    for (int r = 0; r < rows; ++r) {
        const qreal cellY = m_pad_y + r * m_cell_height;
        for (int c = 0; c < cols; ++c) {
            const auto cell = emu->get_cell(r, c);
            if (cell.is_continuation()) {
                continue;
            }
            const int cellSpan = (cell.width == 2 && c + 1 < cols) ? 2 : 1;
            const QRectF cellRect(m_pad_x + c * m_cell_width, cellY, cellSpan * m_cell_width, m_cell_height);

            QColor fg = cell.attrs.default_fg
                            ? defaultFg
                            : QColor(cell.attrs.fg_red, cell.attrs.fg_green, cell.attrs.fg_blue);
            QColor bg = cell.attrs.default_bg
                            ? defaultBg
                            : QColor(cell.attrs.bg_red, cell.attrs.bg_green, cell.attrs.bg_blue);

            if (cell.attrs.reverse) {
                std::swap(fg, bg);
            }

            if (bg != defaultBg) {
                painter->fillRect(cellRect, bg);
            }

            const bool selected = isCellSelected(r, c) || (cellSpan == 2 && isCellSelected(r, c + 1));
            if (selected) {
                QColor sel = accent;
                sel.setAlpha(dark ? 88 : 64);
                painter->fillRect(cellRect, sel);
            }

            if (cell.codepoint != 0 && cell.codepoint != ' ') {
                const bool hideGlyph = cell.attrs.conceal || (cell.attrs.blink && !blinkOn);
                if (!hideGlyph) {
                    const QFont& f = (cell.attrs.bold && cell.attrs.italic) ? m_fontBoldItalic
                                   : cell.attrs.bold                       ? m_fontBold
                                   : cell.attrs.italic                     ? m_fontItalic
                                                                           : m_font;
                    painter->setFont(f);
                    painter->setPen(fg);
                    painter->drawText(QPointF(cellRect.left(), cellRect.top() + m_font_ascent), cellGrapheme(cell));

                    if (cell.attrs.strike) {
                        const qreal strikeY = cellRect.top() + m_font_ascent * 0.65;
                        painter->drawLine(QPointF(cellRect.left(), strikeY), QPointF(cellRect.right(), strikeY));
                    }
                    if (cell.attrs.underline_style == VTERM_UNDERLINE_SINGLE) {
                        const qreal uy = cellRect.top() + m_font_ascent + 2.0;
                        painter->drawLine(QPointF(cellRect.left(), uy), QPointF(cellRect.right(), uy));
                    } else if (cell.attrs.underline_style == VTERM_UNDERLINE_DOUBLE) {
                        const qreal uy = cellRect.top() + m_font_ascent + 1.5;
                        painter->drawLine(QPointF(cellRect.left(), uy), QPointF(cellRect.right(), uy));
                        painter->drawLine(QPointF(cellRect.left(), uy + 2.0), QPointF(cellRect.right(), uy + 2.0));
                    } else if (cell.attrs.underline_style == VTERM_UNDERLINE_CURLY) {
                        const qreal uy = cellRect.top() + m_font_ascent + 2.0;
                        QPainterPath wave;
                        wave.moveTo(cellRect.left(), uy);
                        const qreal midX = (cellRect.left() + cellRect.right()) * 0.5;
                        wave.quadTo(cellRect.left() + cellRect.width() * 0.25, uy - 1.5, midX, uy);
                        wave.quadTo(cellRect.left() + cellRect.width() * 0.75, uy + 1.5, cellRect.right(), uy);
                        painter->drawPath(wave);
                    }
                }
            }
        }
    }

    // Cursor (block, underline, or bar; hollow outline when unfocused)
    if (m_bridge->scrollOffset() == 0 && m_bridge->cursorVisible()) {
        const int cr = m_bridge->cursorRow();
        const int cc = m_bridge->cursorCol();
        if (cr >= 0 && cr < rows && cc >= 0 && cc < cols) {
            const auto curCell = emu->get_cell(cr, cc);
            const int curSpan = (curCell.width == 2 && cc + 1 < cols) ? 2 : 1;
            const QRectF curRect(m_pad_x + cc * m_cell_width, m_pad_y + cr * m_cell_height,
                                 curSpan * m_cell_width, m_cell_height);
            const bool focused = m_bridge->activeFocus();
            const int shape = m_bridge->cursorShape();

            if (!focused) {
                QColor outline = accent;
                outline.setAlpha(180);
                painter->setPen(outline);
                painter->setBrush(Qt::NoBrush);
                painter->drawRect(curRect.adjusted(0.5, 0.5, -0.5, -0.5));
            } else if (blinkOn) {
                if (shape == VTERM_PROP_CURSORSHAPE_UNDERLINE) {
                    QRectF uRect(curRect.left(), curRect.bottom() - 2.5, curRect.width(), 2.5);
                    painter->fillRect(uRect, accent);
                } else if (shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT) {
                    QRectF bRect(curRect.left(), curRect.top() + 1.0, 2.0, curRect.height() - 2.0);
                    painter->fillRect(bRect, accent);
                } else {
                    QColor curFill = accent;
                    curFill.setAlpha(215);
                    painter->fillRect(curRect, curFill);
                    if (curCell.codepoint != 0 && !curCell.is_continuation() && curCell.codepoint != ' ') {
                        painter->setFont(m_font);
                        painter->setPen(accentBtnText.isValid() ? accentBtnText : defaultBg);
                        painter->drawText(QPointF(curRect.left(), curRect.top() + m_font_ascent), cellGrapheme(curCell));
                    }
                }
            }
        }
    }

    // IME preedit string overlay at cursor
    if (!m_preedit_text.isEmpty() && m_bridge->scrollOffset() == 0) {
        const int cr = std::clamp(m_bridge->cursorRow(), 0, rows - 1);
        const int cc = std::clamp(m_bridge->cursorCol(), 0, cols - 1);
        QFontMetricsF fm(m_font);
        const qreal pw = fm.horizontalAdvance(m_preedit_text) + 2.0;
        const QRectF pRect(m_pad_x + cc * m_cell_width, m_pad_y + cr * m_cell_height, pw, m_cell_height);
        painter->fillRect(pRect, defaultBg);
        painter->setFont(m_font);
        painter->setPen(defaultFg);
        painter->drawText(QPointF(pRect.left(), pRect.top() + m_font_ascent), m_preedit_text);
        painter->setPen(accent);
        painter->drawLine(QPointF(pRect.left(), pRect.bottom() - 1.0), QPointF(pRect.right(), pRect.bottom() - 1.0));
    }
}

void TerminalCanvas::keyPressEvent(QKeyEvent* event) {
    if (!m_bridge) {
        QQuickPaintedItem::keyPressEvent(event);
        return;
    }

    const auto mods = event->modifiers();
    const bool ctrl = (mods & Qt::ControlModifier) != 0;
    const bool shift = (mods & Qt::ShiftModifier) != 0;
    const int key = event->key();

    // Ctrl+Shift+C -> Copy
    if (ctrl && shift && key == Qt::Key_C) {
        copySelection();
        event->accept();
        return;
    }

    // Ctrl+Shift+V -> Bracketed paste
    if (ctrl && shift && key == Qt::Key_V) {
        m_bridge->pasteFromClipboard(false);
        event->accept();
        return;
    }

    // Ctrl+Shift+N -> New terminal window
    if (ctrl && shift && key == Qt::Key_N) {
        m_bridge->openNewWindow();
        event->accept();
        return;
    }

    // Ctrl+Shift+K -> Clear scrollback
    if (ctrl && shift && key == Qt::Key_K) {
        m_bridge->clearScrollback();
        clearSelection();
        event->accept();
        return;
    }

    // Font zoom: Ctrl+= / Ctrl++ / Ctrl+- / Ctrl+0
    if (ctrl && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
        m_bridge->zoomIn();
        event->accept();
        return;
    }
    if (ctrl && !shift && key == Qt::Key_Minus) {
        m_bridge->zoomOut();
        event->accept();
        return;
    }
    if (ctrl && !shift && key == Qt::Key_0) {
        m_bridge->zoomReset();
        event->accept();
        return;
    }

    // Scrollback navigation: Shift+PageUp / PageDown / Home / End
    if (shift && !ctrl && key == Qt::Key_PageUp) {
        m_bridge->scrollUp(std::max(1, m_bridge->rows() / 2));
        event->accept();
        return;
    }
    if (shift && !ctrl && key == Qt::Key_PageDown) {
        m_bridge->scrollDown(std::max(1, m_bridge->rows() / 2));
        event->accept();
        return;
    }
    if (shift && !ctrl && key == Qt::Key_Home) {
        m_bridge->scrollToTop();
        event->accept();
        return;
    }
    if (shift && !ctrl && key == Qt::Key_End) {
        m_bridge->resetScroll();
        event->accept();
        return;
    }

    m_bridge->sendKey(key, static_cast<int>(mods), event->text());
    event->accept();
}

void TerminalCanvas::inputMethodEvent(QInputMethodEvent* event) {
    if (!m_bridge) {
        event->ignore();
        return;
    }
    m_preedit_text = event->preeditString();
    const QString commit = event->commitString();
    if (!commit.isEmpty()) {
        m_bridge->resetScroll();
        m_bridge->sendInput(commit);
    }
    update();
    event->accept();
}

QVariant TerminalCanvas::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (m_bridge && query == Qt::ImCursorRectangle) {
        return QRectF(m_pad_x + m_bridge->cursorCol() * m_cell_width,
                      m_pad_y + m_bridge->cursorRow() * m_cell_height,
                      m_cell_width, m_cell_height);
    }
    if (query == Qt::ImEnabled) {
        return true;
    }
    return QQuickPaintedItem::inputMethodQuery(query);
}

void TerminalCanvas::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus();
    if (!m_bridge) {
        QQuickPaintedItem::mousePressEvent(event);
        return;
    }

    int row = 0, col = 0;
    cellFromPos(event->position(), row, col);
    const bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
    const bool appMouse = m_bridge->hasMouseReporting() && !shiftHeld;

    if (appMouse) {
        const int btn = qtButtonToVterm(event->button());
        if (btn > 0) {
            m_mouse_drag_button = btn;
            m_last_mouse_row = row;
            m_last_mouse_col = col;
            m_bridge->sendMouseButton(row, col, btn, true, static_cast<int>(event->modifiers()));
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::LeftButton) {
        const qint64 elapsed = m_click_timer.restart();
        if (elapsed < 400 && row == m_last_click_row && col == m_last_click_col) {
            m_click_count = (m_click_count % 3) + 1;
        } else {
            m_click_count = 1;
        }
        m_last_click_row = row;
        m_last_click_col = col;

        if (m_click_count == 2) {
            const QVariantMap bounds = m_bridge->wordBoundsAt(row, col);
            m_selecting = false;
            m_dragged = false;
            m_sel_start_row = row;
            m_sel_end_row = row;
            m_sel_start_col = bounds.value(QStringLiteral("startCol"), col).toInt();
            m_sel_end_col = bounds.value(QStringLiteral("endCol"), col).toInt();
            m_bridge->copyToClipboard(m_bridge->getSelectedText(row, m_sel_start_col, row, m_sel_end_col), false);
            emit selectionChanged();
            update();
        } else if (m_click_count == 3) {
            m_selecting = false;
            m_dragged = false;
            m_sel_start_row = row;
            m_sel_end_row = row;
            m_sel_start_col = 0;
            m_sel_end_col = std::max(0, m_bridge->cols() - 1);
            m_bridge->copyToClipboard(m_bridge->getSelectedText(row, 0, row, m_sel_end_col), false);
            emit selectionChanged();
            update();
        } else {
            m_selecting = true;
            m_dragged = false;
            m_sel_start_row = row;
            m_sel_start_col = col;
            m_sel_end_row = row;
            m_sel_end_col = col;
            emit selectionChanged();
            update();
        }
        event->accept();
    } else if (event->button() == Qt::MiddleButton) {
        m_bridge->pasteFromClipboard(true);
        event->accept();
    } else if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->position().x(), event->position().y());
        event->accept();
    } else {
        QQuickPaintedItem::mousePressEvent(event);
    }
}

void TerminalCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (!m_bridge) {
        QQuickPaintedItem::mouseMoveEvent(event);
        return;
    }

    int row = 0, col = 0;
    cellFromPos(event->position(), row, col);
    const bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
    if (m_mouse_drag_button > 0 && m_bridge->hasMouseReporting() && !shiftHeld) {
        if (row != m_last_mouse_row || col != m_last_mouse_col) {
            m_last_mouse_row = row;
            m_last_mouse_col = col;
            m_bridge->sendMouseMove(row, col, static_cast<int>(event->modifiers()));
        }
        event->accept();
        return;
    }

    if (m_selecting) {
        if (row != m_sel_start_row || col != m_sel_start_col) {
            m_dragged = true;
        }
        m_sel_end_row = row;
        m_sel_end_col = col;
        emit selectionChanged();
        update();
        event->accept();
    } else {
        QQuickPaintedItem::mouseMoveEvent(event);
    }
}

void TerminalCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (!m_bridge) {
        QQuickPaintedItem::mouseReleaseEvent(event);
        return;
    }

    int row = 0, col = 0;
    cellFromPos(event->position(), row, col);
    if (m_mouse_drag_button > 0) {
        const int btn = m_mouse_drag_button;
        m_mouse_drag_button = 0;
        m_bridge->sendMouseButton(row, col, btn, false, static_cast<int>(event->modifiers()));
        event->accept();
        return;
    }

    if (m_selecting) {
        m_selecting = false;
        if (!m_dragged && m_sel_start_row == m_sel_end_row && m_sel_start_col == m_sel_end_col) {
            m_sel_start_row = -1;
            m_sel_start_col = -1;
            m_sel_end_row = -1;
            m_sel_end_col = -1;
            emit selectionChanged();
        } else if (hasSelection()) {
            int s_r, s_c, e_r, e_c;
            normalizeSelection(s_r, s_c, e_r, e_c);
            m_bridge->copyToClipboard(m_bridge->getSelectedText(s_r, s_c, e_r, e_c), false);
            emit selectionChanged();
        }
        m_dragged = false;
        update();
        event->accept();
    } else {
        QQuickPaintedItem::mouseReleaseEvent(event);
    }
}

void TerminalCanvas::wheelEvent(QWheelEvent* event) {
    if (!m_bridge) {
        QQuickPaintedItem::wheelEvent(event);
        return;
    }

    const bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
    if (m_bridge->hasMouseReporting() && !shiftHeld) {
        int row = 0, col = 0;
        cellFromPos(event->position(), row, col);
        const int dy = (event->pixelDelta().y() != 0) ? event->pixelDelta().y() : event->angleDelta().y();
        if (dy != 0) {
            const int btn = (dy > 0) ? 4 : 5;
            m_bridge->sendMouseButton(row, col, btn, true, static_cast<int>(event->modifiers()));
            m_bridge->sendMouseButton(row, col, btn, false, static_cast<int>(event->modifiers()));
        }
        event->accept();
        return;
    }

    if (event->pixelDelta().y() != 0) {
        m_wheel_accum_px += event->pixelDelta().y();
        const int lines = static_cast<int>(m_wheel_accum_px / m_cell_height);
        if (lines != 0) {
            m_wheel_accum_px -= lines * m_cell_height;
            if (lines > 0) m_bridge->scrollUp(lines);
            else m_bridge->scrollDown(-lines);
        }
    } else {
        const int dy = event->angleDelta().y();
        if (dy > 0) {
            m_bridge->scrollUp(3);
        } else if (dy < 0) {
            m_bridge->scrollDown(3);
        }
    }
    event->accept();
}

} // namespace tinexus::terminal
