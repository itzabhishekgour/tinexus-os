// SPDX-License-Identifier: GPL-2.0-or-later
#include "TerminalCanvas.hpp"
#include <QPainter>
#include <QPainterPath>
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHoverEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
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

QFont resolveMonoFont(const QString& family, int pointSize) {
    QFont f;
    if (family.compare(QStringLiteral("Monospace"), Qt::CaseInsensitive) == 0) {
        f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    } else {
        f = QFont(family);
        if (!QFontInfo(f).exactMatch()) {
            f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        }
    }
    f.setPointSize(pointSize);
    f.setStyleHint(QFont::Monospace);
    return f;
}
} // namespace

TerminalCanvas::TerminalCanvas(QQuickItem* parent)
    : QQuickPaintedItem(parent) {
    setFlag(ItemHasContents, true);
    setFlag(ItemAcceptsInputMethod, true);
    setFlag(ItemAcceptsDrops, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    setFillColor(Qt::transparent);

    m_font = resolveMonoFont(QStringLiteral("JetBrains Mono"), 10);
    updateFontMetrics();
    m_click_timer.start();
    m_autoscroll_timer.setInterval(35);
    connect(&m_autoscroll_timer, &QTimer::timeout, this, &TerminalCanvas::onAutoScrollTick);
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
        connect(m_bridge, &TerminalBridge::searchChanged, this, [this]() { update(); });
        connect(m_bridge, &TerminalBridge::scrollbackCleared, this, [this]() { clearSelection(); });
        connect(m_bridge, &TerminalBridge::scrollbackEvicted, this, [this](int evicted) {
            if (!hasSelection() || evicted <= 0) return;
            m_sel_start_row -= evicted;
            m_sel_end_row -= evicted;
            if (m_sel_start_row < 0 && m_sel_end_row < 0) {
                clearSelection();
            } else {
                m_sel_start_row = std::max(0, m_sel_start_row);
                m_sel_end_row = std::max(0, m_sel_end_row);
                update();
            }
        });
        connect(m_bridge, &TerminalBridge::configChanged, this, [this]() {
            m_pad_x = m_bridge->paddingX();
            m_pad_y = m_bridge->paddingY();
            m_font = resolveMonoFont(m_bridge->fontFamily(), m_bridge->fontSize());
            updateFontMetrics();
            notifyResize();
            update();
        });
        connect(m_bridge, &TerminalBridge::fontSizeChanged, this, [this](int pt) {
            m_font.setPointSize(pt);
            updateFontMetrics();
            notifyResize();
            update();
        });

        m_pad_x = m_bridge->paddingX();
        m_pad_y = m_bridge->paddingY();
        m_font = resolveMonoFont(m_bridge->fontFamily(), m_bridge->fontSize());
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
    if (!m_bridge || m_sel_start_row < 0 || m_sel_end_row < 0) return false;
    const int absR = m_bridge->visualToAbsRow(r);

    int s_r, s_c, e_r, e_c;
    normalizeSelection(s_r, s_c, e_r, e_c);

    if (absR < s_r || absR > e_r) return false;
    if (absR == s_r && absR == e_r) {
        return c >= s_c && c <= e_c;
    }
    if (absR == s_r) return c >= s_c;
    if (absR == e_r) return c <= e_c;
    return true;
}

void TerminalCanvas::copySelection() {
    if (!m_bridge || !hasSelection()) return;
    int s_r, s_c, e_r, e_c;
    normalizeSelection(s_r, s_c, e_r, e_c);
    const QString sel = m_bridge->getSelectedTextAbs(s_r, s_c, e_r, e_c);
    m_bridge->copyToClipboard(sel, true);
}

void TerminalCanvas::selectAll() {
    if (!m_bridge || m_bridge->rows() <= 0 || m_bridge->cols() <= 0) return;
    m_sel_start_row = 0;
    m_sel_start_col = 0;
    m_sel_end_row = std::max(0, m_bridge->totalLines() - 1);
    m_sel_end_col = m_bridge->cols() - 1;
    emit selectionChanged();
    update();
}

void TerminalCanvas::onAutoScrollTick() {
    if (!m_selecting || !m_bridge || m_autoscroll_dir == 0) {
        m_autoscroll_timer.stop();
        return;
    }
    const qreal dist = (m_autoscroll_dir < 0)
                           ? std::max(0.0, m_pad_y - m_last_drag_pos.y())
                           : std::max(0.0, m_last_drag_pos.y() - (height() - m_pad_y));
    const int lines = std::clamp(1 + static_cast<int>(dist / std::max(1.0, m_cell_height * 1.4)), 1, 6);
    if (m_autoscroll_dir < 0) {
        m_bridge->scrollUp(lines);
    } else {
        m_bridge->scrollDown(lines);
    }
    int row = 0, col = 0;
    cellFromPos(m_last_drag_pos, row, col);
    const int absRow = m_bridge->visualToAbsRow(row);
    if (absRow != m_sel_end_row || col != m_sel_end_col) {
        m_dragged = true;
        m_sel_end_row = absRow;
        m_sel_end_col = col;
        emit selectionChanged();
    }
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
    const bool reversed = (emu && emu->reverse_screen());
    if (reversed) {
        std::swap(defaultFg, defaultBg);
    }

    // Let RoundedWindowFrame's translucent fillColor control background opacity cleanly
    // (avoid opaque defaultBg painting over it and double-blending).
    painter->setCompositionMode(QPainter::CompositionMode_Source);
    if (reversed) {
        QColor revBg = defaultBg;
        revBg.setAlphaF(static_cast<float>(m_bridge ? std::clamp(m_bridge->windowOpacity(), 0.0, 1.0) : 1.0));
        painter->fillRect(boundingRect(), revBg);
    } else {
        painter->fillRect(boundingRect(), Qt::transparent);
    }
    painter->setCompositionMode(QPainter::CompositionMode_SourceOver);

    if (!m_bridge || !emu) return;

    emu->clear_dirty_rects();
    const int rows = m_bridge->rows();
    const int cols = m_bridge->cols();
    const bool blinkOn = m_bridge->blinkState();

    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QColor matchBg = dark ? QColor(0xFA, 0xCC, 0x15, 76) : QColor(0xCA, 0x8A, 0x04, 70);
    const QColor activeMatchBg = QColor(accent.red(), accent.green(), accent.blue(), dark ? 140 : 115);

    auto drawRun = [&](int runStartCol, int runCells, const QString& runText,
                       const QColor& runFg, bool bold, bool italic,
                       uint8_t underlineStyle, bool strike, qreal cellY) {
        if (runText.isEmpty() || runCells <= 0) return;
        const QFont& f = (bold && italic) ? m_fontBoldItalic
                       : bold             ? m_fontBold
                       : italic           ? m_fontItalic
                                          : m_font;
        const qreal x0 = m_pad_x + runStartCol * m_cell_width;
        const qreal w = runCells * m_cell_width;
        painter->setFont(f);
        painter->setPen(runFg);
        painter->drawText(QPointF(x0, cellY + m_font_ascent), runText);

        if (strike) {
            const qreal strikeY = cellY + m_font_ascent * 0.65;
            painter->drawLine(QPointF(x0, strikeY), QPointF(x0 + w, strikeY));
        }
        if (underlineStyle == VTERM_UNDERLINE_SINGLE) {
            const qreal uy = cellY + m_font_ascent + 2.0;
            painter->drawLine(QPointF(x0, uy), QPointF(x0 + w, uy));
        } else if (underlineStyle == VTERM_UNDERLINE_DOUBLE) {
            const qreal uy = cellY + m_font_ascent + 1.5;
            painter->drawLine(QPointF(x0, uy), QPointF(x0 + w, uy));
            painter->drawLine(QPointF(x0, uy + 2.0), QPointF(x0 + w, uy + 2.0));
        } else if (underlineStyle == VTERM_UNDERLINE_CURLY) {
            const qreal uy = cellY + m_font_ascent + 2.0;
            QPainterPath wave;
            wave.moveTo(x0, uy);
            for (int k = 0; k < runCells; ++k) {
                const qreal lx = x0 + k * m_cell_width;
                const qreal rx = lx + m_cell_width;
                const qreal midX = (lx + rx) * 0.5;
                wave.quadTo(lx + m_cell_width * 0.25, uy - 1.5, midX, uy);
                wave.quadTo(lx + m_cell_width * 0.75, uy + 1.5, rx, uy);
            }
            painter->drawPath(wave);
        }
    };

    for (int r = 0; r < rows; ++r) {
        const qreal cellY = m_pad_y + r * m_cell_height;

        // Pass 1: backgrounds, selection, and search highlights
        for (int c = 0; c < cols; ++c) {
            const auto cell = emu->get_cell(r, c);
            if (cell.is_continuation()) continue;
            const int cellSpan = (cell.width == 2 && c + 1 < cols) ? 2 : 1;
            const QRectF cellRect(m_pad_x + c * m_cell_width, cellY, cellSpan * m_cell_width, m_cell_height);

            QColor fg = cell.attrs.default_fg
                            ? defaultFg
                            : QColor(cell.attrs.fg_red, cell.attrs.fg_green, cell.attrs.fg_blue);
            QColor bg = cell.attrs.default_bg
                            ? defaultBg
                            : QColor(cell.attrs.bg_red, cell.attrs.bg_green, cell.attrs.bg_blue);
            if (cell.attrs.reverse) std::swap(fg, bg);
            (void)fg;

            if (bg != defaultBg) {
                painter->fillRect(cellRect, bg);
            }

            const int mState = m_bridge->searchMatchState(r, c);
            if (mState == 2) {
                painter->fillRect(cellRect, activeMatchBg);
            } else if (mState == 1) {
                painter->fillRect(cellRect, matchBg);
            }

            const bool selected = isCellSelected(r, c) || (cellSpan == 2 && isCellSelected(r, c + 1));
            if (selected) {
                QColor sel = accent;
                sel.setAlpha(dark ? 88 : 64);
                painter->fillRect(cellRect, sel);
            }
        }

        // Pass 2: batched glyph runs (enables JetBrains Mono ligatures + HarfBuzz Indic shaping)
        bool inRun = false;
        int runStart = 0;
        int runCells = 0;
        QString runText;
        QColor runFg;
        bool runBold = false;
        bool runItalic = false;
        uint8_t runUnderline = 0;
        bool runStrike = false;

        auto flush = [&]() {
            if (inRun) {
                drawRun(runStart, runCells, runText, runFg, runBold, runItalic, runUnderline, runStrike, cellY);
                inRun = false;
                runText.clear();
                runCells = 0;
            }
        };

        for (int c = 0; c < cols; ++c) {
            const auto cell = emu->get_cell(r, c);
            if (cell.is_continuation()) continue;
            const int cellSpan = (cell.width == 2 && c + 1 < cols) ? 2 : 1;
            const bool hideGlyph = cell.attrs.conceal || (cell.attrs.blink && !blinkOn);
            if (cell.codepoint == 0 || cell.codepoint == ' ' || hideGlyph) {
                flush();
                continue;
            }

            QColor fg = cell.attrs.default_fg
                            ? defaultFg
                            : QColor(cell.attrs.fg_red, cell.attrs.fg_green, cell.attrs.fg_blue);
            QColor bg = cell.attrs.default_bg
                            ? defaultBg
                            : QColor(cell.attrs.bg_red, cell.attrs.bg_green, cell.attrs.bg_blue);
            if (cell.attrs.reverse) std::swap(fg, bg);

            const bool isWide = (cellSpan == 2);
            const bool sameStyle = inRun && !isWide &&
                                   runFg == fg &&
                                   runBold == cell.attrs.bold &&
                                   runItalic == cell.attrs.italic &&
                                   runUnderline == cell.attrs.underline_style &&
                                   runStrike == cell.attrs.strike &&
                                   (runStart + runCells == c);

            if (isWide) {
                flush();
                drawRun(c, 2, cellGrapheme(cell), fg, cell.attrs.bold, cell.attrs.italic,
                        cell.attrs.underline_style, cell.attrs.strike, cellY);
                continue;
            }

            if (!sameStyle) {
                flush();
                inRun = true;
                runStart = c;
                runCells = 1;
                runFg = fg;
                runBold = cell.attrs.bold;
                runItalic = cell.attrs.italic;
                runUnderline = cell.attrs.underline_style;
                runStrike = cell.attrs.strike;
                runText = cellGrapheme(cell);
            } else {
                runText.append(cellGrapheme(cell));
                ++runCells;
            }
        }
        flush();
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

    // Ctrl+Shift+F -> Scrollback search
    if (ctrl && shift && key == Qt::Key_F) {
        emit searchRequested();
        event->accept();
        return;
    }

    // Ctrl+, -> Settings
    if (ctrl && !shift && key == Qt::Key_Comma) {
        emit settingsRequested();
        event->accept();
        return;
    }

    // Tab shortcuts: Ctrl+Shift+T, Ctrl+Shift+W, Ctrl+Tab, Ctrl+Shift+Tab
    if (ctrl && shift && key == Qt::Key_T) {
        emit newTabRequested();
        event->accept();
        return;
    }
    if (ctrl && shift && key == Qt::Key_W) {
        emit closeTabRequested();
        event->accept();
        return;
    }
    if (ctrl && key == Qt::Key_Tab) {
        emit nextTabRequested();
        event->accept();
        return;
    }
    if (ctrl && key == Qt::Key_Backtab) {
        emit prevTabRequested();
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
        if ((event->modifiers() & Qt::ControlModifier) != 0) {
            const QString url = m_bridge->urlAt(row, col);
            if (!url.isEmpty()) {
                m_bridge->openUrl(url);
                event->accept();
                return;
            }
        }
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
            const int absRow = m_bridge->visualToAbsRow(row);
            m_selecting = false;
            m_dragged = false;
            m_autoscroll_dir = 0;
            m_autoscroll_timer.stop();
            m_sel_start_row = absRow;
            m_sel_end_row = absRow;
            m_sel_start_col = bounds.value(QStringLiteral("startCol"), col).toInt();
            m_sel_end_col = bounds.value(QStringLiteral("endCol"), col).toInt();
            m_bridge->copyToClipboard(m_bridge->getSelectedTextAbs(absRow, m_sel_start_col, absRow, m_sel_end_col), false);
            emit selectionChanged();
            update();
        } else if (m_click_count == 3) {
            const int absRow = m_bridge->visualToAbsRow(row);
            m_selecting = false;
            m_dragged = false;
            m_autoscroll_dir = 0;
            m_autoscroll_timer.stop();
            m_sel_start_row = absRow;
            m_sel_end_row = absRow;
            m_sel_start_col = 0;
            m_sel_end_col = std::max(0, m_bridge->cols() - 1);
            m_bridge->copyToClipboard(m_bridge->getSelectedTextAbs(absRow, 0, absRow, m_sel_end_col), false);
            emit selectionChanged();
            update();
        } else {
            const int absRow = m_bridge->visualToAbsRow(row);
            m_selecting = true;
            m_dragged = false;
            m_sel_start_row = absRow;
            m_sel_start_col = col;
            m_sel_end_row = absRow;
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
        m_last_drag_pos = event->position();
        const int absRow = m_bridge->visualToAbsRow(row);
        if (absRow != m_sel_start_row || col != m_sel_start_col) {
            m_dragged = true;
        }
        m_sel_end_row = absRow;
        m_sel_end_col = col;
        if (event->position().y() < m_pad_y) {
            m_autoscroll_dir = -1;
            if (!m_autoscroll_timer.isActive()) m_autoscroll_timer.start();
        } else if (event->position().y() > height() - m_pad_y) {
            m_autoscroll_dir = 1;
            if (!m_autoscroll_timer.isActive()) m_autoscroll_timer.start();
        } else {
            m_autoscroll_dir = 0;
            m_autoscroll_timer.stop();
        }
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
        m_autoscroll_dir = 0;
        m_autoscroll_timer.stop();
        if (!m_dragged && m_sel_start_row == m_sel_end_row && m_sel_start_col == m_sel_end_col) {
            m_sel_start_row = -1;
            m_sel_start_col = -1;
            m_sel_end_row = -1;
            m_sel_end_col = -1;
            emit selectionChanged();
        } else if (hasSelection()) {
            int s_r, s_c, e_r, e_c;
            normalizeSelection(s_r, s_c, e_r, e_c);
            m_bridge->copyToClipboard(m_bridge->getSelectedTextAbs(s_r, s_c, e_r, e_c), false);
            emit selectionChanged();
        }
        m_dragged = false;
        update();
        event->accept();
    } else {
        QQuickPaintedItem::mouseReleaseEvent(event);
    }
}

void TerminalCanvas::hoverMoveEvent(QHoverEvent* event) {
    if (!m_bridge) {
        QQuickPaintedItem::hoverMoveEvent(event);
        return;
    }
    int row = 0, col = 0;
    cellFromPos(event->position(), row, col);
    m_hover_row = row;
    m_hover_col = col;
    const bool ctrlHeld = (event->modifiers() & Qt::ControlModifier) != 0;
    const QString url = ctrlHeld ? m_bridge->urlAt(row, col) : QString();
    if (url != m_hover_url) {
        m_hover_url = url;
        setCursor(QCursor(url.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor));
    }
    event->accept();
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

void TerminalCanvas::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void TerminalCanvas::dragMoveEvent(QDragMoveEvent* event) {
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void TerminalCanvas::dropEvent(QDropEvent* event) {
    if (!m_bridge || !event->mimeData() || !event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }
    QStringList paths;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile()) {
            paths.append(u.toLocalFile());
        }
    }
    if (!paths.isEmpty()) {
        m_bridge->pasteDroppedPaths(paths);
        event->acceptProposedAction();
        forceActiveFocus();
    } else {
        event->ignore();
    }
}

} // namespace tinexus::terminal
