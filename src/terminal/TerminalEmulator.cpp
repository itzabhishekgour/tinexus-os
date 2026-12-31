// SPDX-License-Identifier: GPL-2.0-or-later
#include "terminal/TerminalEmulator.hpp"
#include "common/logger.hpp"
#include <cctype>

namespace tinexus::terminal {

static VTermScreenCallbacks s_screen_callbacks = {};
static VTermStateFallbacks s_state_fallbacks = {};
static VTermSelectionCallbacks s_selection_callbacks = {};

namespace {
std::string decode_percent_uri(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int hi = hex(input[i + 1]);
            const int lo = hex(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

uint32_t ascii_lower_cp(uint32_t cp) noexcept {
    if (cp >= 'A' && cp <= 'Z') return cp + ('a' - 'A');
    return cp;
}

void decode_utf8_to_cps(const std::string& s, std::vector<uint32_t>& out, bool lower) {
    out.clear();
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        if (b0 < 0x80) {
            cp = b0;
            ++i;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((b0 & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            i += 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((b0 & 0x0F) << 12) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            i += 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((b0 & 0x07) << 18) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 3]) & 0x3F);
            i += 4;
        } else {
            ++i;
            continue;
        }
        out.push_back(lower ? ascii_lower_cp(cp) : cp);
    }
}
} // namespace

TerminalEmulator::TerminalEmulator(int rows, int cols) {
    m_vterm = vterm_new(rows, cols);
    vterm_set_utf8(m_vterm, 1);

    m_state = vterm_obtain_state(m_vterm);
    vterm_state_set_bold_highbright(m_state, 1);

    m_screen = vterm_obtain_screen(m_vterm);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_ROW);

    s_screen_callbacks.damage = damage_cb;
    s_screen_callbacks.moverect = moverect_cb;
    s_screen_callbacks.movecursor = movecursor_cb;
    s_screen_callbacks.settermprop = settermprop_cb;
    s_screen_callbacks.bell = bell_cb;
    s_screen_callbacks.sb_pushline = sb_pushline_cb;
    s_screen_callbacks.sb_popline = sb_popline_cb;
    s_screen_callbacks.sb_clear = sb_clear_cb;
    
    vterm_screen_set_callbacks(m_screen, &s_screen_callbacks, this);
    s_state_fallbacks.osc = osc_fallback_cb;
    vterm_screen_set_unrecognised_fallbacks(m_screen, &s_state_fallbacks, this);
    s_selection_callbacks.set = selection_set_cb;
    s_selection_callbacks.query = nullptr; // write-only OSC 52 for security
    m_osc52_scratch.resize(65536);
    vterm_state_set_selection_callbacks(m_state, &s_selection_callbacks, this,
                                        m_osc52_scratch.data(), m_osc52_scratch.size());
    vterm_screen_reset(m_screen, 1);

    set_theme_colors(true);

    vterm_output_set_callback(m_vterm, output_cb, this);
}

TerminalEmulator::~TerminalEmulator() {
    if (m_vterm) {
        vterm_free(m_vterm);
    }
}

void TerminalEmulator::set_theme_colors(bool dark) {
    m_dark_theme = dark;
    VTermColor fg{};
    VTermColor bg{};
    if (dark) {
        // Tinexus Dusk
        vterm_color_rgb(&fg, 0xF4, 0xF2, 0xED);
        vterm_color_rgb(&bg, 0x19, 0x18, 0x16);
    } else {
        // Tinexus Daylight
        vterm_color_rgb(&fg, 0x1A, 0x19, 0x17);
        vterm_color_rgb(&bg, 0xF4, 0xF3, 0xEF);
    }
    vterm_state_set_default_colors(m_state, &fg, &bg);

    static constexpr uint8_t kDarkPalette[16][3] = {
        {0x28, 0x26, 0x23}, {0xF8, 0x71, 0x71}, {0x4A, 0xDE, 0x80}, {0xFA, 0xCC, 0x15},
        {0x60, 0xA5, 0xFA}, {0xC0, 0x84, 0xFC}, {0x38, 0xBD, 0xF8}, {0xD6, 0xD3, 0xCE},
        {0x78, 0x74, 0x6C}, {0xFC, 0xA5, 0xA5}, {0x86, 0xEF, 0xAC}, {0xFD, 0xE0, 0x47},
        {0x93, 0xC5, 0xFD}, {0xD8, 0xB4, 0xFE}, {0x7D, 0xD3, 0xFC}, {0xFA, 0xF8, 0xF5},
    };
    static constexpr uint8_t kLightPalette[16][3] = {
        {0x1A, 0x19, 0x17}, {0xB9, 0x1C, 0x1C}, {0x15, 0x80, 0x3D}, {0xA1, 0x62, 0x07},
        {0x1D, 0x4E, 0xD8}, {0x7E, 0x22, 0xCE}, {0x0E, 0x74, 0x90}, {0x68, 0x64, 0x5E},
        {0x57, 0x53, 0x4E}, {0xDC, 0x26, 0x26}, {0x16, 0xA3, 0x4A}, {0xCA, 0x8A, 0x04},
        {0x25, 0x63, 0xEB}, {0x93, 0x33, 0xEA}, {0x08, 0x91, 0xB2}, {0x3F, 0x3C, 0x37},
    };
    const auto& palette = dark ? kDarkPalette : kLightPalette;
    for (int i = 0; i < 16; ++i) {
        VTermColor c{};
        vterm_color_rgb(&c, palette[i][0], palette[i][1], palette[i][2]);
        vterm_state_set_palette_color(m_state, i, &c);
    }
    mark_all_dirty();
}

void TerminalEmulator::resize(int rows, int cols) {
    vterm_set_size(m_vterm, rows, cols);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::write_input(const char* data, size_t len) {
    vterm_input_write(m_vterm, data, len);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::send_key(VTermKey key, VTermModifier mod) {
    vterm_keyboard_key(m_vterm, key, mod);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::send_unichar(uint32_t c, VTermModifier mod) {
    vterm_keyboard_unichar(m_vterm, c, mod);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::paste_text(const char* data, size_t len) {
    if (!data || len == 0) return;
    vterm_keyboard_start_paste(m_vterm);
    if (on_output) {
        // Normalize CRLF/LF to CR for interactive PTY semantics while preserving content.
        std::string normalized;
        normalized.reserve(len);
        for (size_t i = 0; i < len; ++i) {
            const char ch = data[i];
            if (ch == '\r') {
                normalized.push_back('\r');
                if (i + 1 < len && data[i + 1] == '\n') {
                    ++i;
                }
            } else if (ch == '\n') {
                normalized.push_back('\r');
            } else {
                normalized.push_back(ch);
            }
        }
        on_output(normalized.data(), normalized.size());
    }
    vterm_keyboard_end_paste(m_vterm);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::send_mouse_button(int row, int col, int button, bool pressed, VTermModifier mod) {
    if (m_mouse_mode == VTERM_PROP_MOUSE_NONE) return;
    vterm_mouse_move(m_vterm, row, col, mod);
    vterm_mouse_button(m_vterm, button, pressed, mod);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::send_mouse_move(int row, int col, VTermModifier mod) {
    if (m_mouse_mode != VTERM_PROP_MOUSE_DRAG && m_mouse_mode != VTERM_PROP_MOUSE_MOVE) return;
    vterm_mouse_move(m_vterm, row, col, mod);
    vterm_screen_flush_damage(m_screen);
}

void TerminalEmulator::send_focus(bool focused) {
    if (!m_focus_report || !on_output) return;
    const char* seq = focused ? "\x1b[I" : "\x1b[O";
    on_output(seq, 3);
}

TerminalCell TerminalEmulator::convert_vterm_cell(const VTermScreenCell& vcell) const {
    TerminalCell tcell;
    for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL; ++i) {
        tcell.chars[static_cast<size_t>(i)] = vcell.chars[i];
    }
    tcell.codepoint = vcell.chars[0];
    tcell.width = static_cast<uint8_t>(std::max<int>(0, vcell.width));
    tcell.attrs.bold = vcell.attrs.bold;
    tcell.attrs.italic = vcell.attrs.italic;
    tcell.attrs.underline_style = static_cast<uint8_t>(vcell.attrs.underline);
    tcell.attrs.underline = (vcell.attrs.underline != VTERM_UNDERLINE_OFF);
    tcell.attrs.blink = vcell.attrs.blink;
    tcell.attrs.reverse = vcell.attrs.reverse;
    tcell.attrs.conceal = vcell.attrs.conceal;
    tcell.attrs.strike = vcell.attrs.strike;

    if (VTERM_COLOR_IS_DEFAULT_FG(&vcell.fg)) {
        tcell.attrs.default_fg = true;
    } else if (VTERM_COLOR_IS_INDEXED(&vcell.fg)) {
        tcell.attrs.default_fg = false;
        VTermColor pal_fg = vcell.fg;
        vterm_state_get_palette_color(m_state, pal_fg.indexed.idx, &pal_fg);
        tcell.attrs.fg_red = pal_fg.rgb.red;
        tcell.attrs.fg_green = pal_fg.rgb.green;
        tcell.attrs.fg_blue = pal_fg.rgb.blue;
    } else {
        tcell.attrs.default_fg = false;
        tcell.attrs.fg_red = vcell.fg.rgb.red;
        tcell.attrs.fg_green = vcell.fg.rgb.green;
        tcell.attrs.fg_blue = vcell.fg.rgb.blue;
    }

    if (VTERM_COLOR_IS_DEFAULT_BG(&vcell.bg)) {
        tcell.attrs.default_bg = true;
    } else if (VTERM_COLOR_IS_INDEXED(&vcell.bg)) {
        tcell.attrs.default_bg = false;
        VTermColor pal_bg = vcell.bg;
        vterm_state_get_palette_color(m_state, pal_bg.indexed.idx, &pal_bg);
        tcell.attrs.bg_red = pal_bg.rgb.red;
        tcell.attrs.bg_green = pal_bg.rgb.green;
        tcell.attrs.bg_blue = pal_bg.rgb.blue;
    } else {
        tcell.attrs.default_bg = false;
        tcell.attrs.bg_red = vcell.bg.rgb.red;
        tcell.attrs.bg_green = vcell.bg.rgb.green;
        tcell.attrs.bg_blue = vcell.bg.rgb.blue;
    }
    return tcell;
}

TerminalCell TerminalEmulator::get_cell(int row, int col) const {
    if (col < 0) return {};
    if (m_scroll_offset > 0 && row < m_scroll_offset) {
        if (row < 0) return {};
        int sb_idx = m_scroll_offset - 1 - row;
        return get_scrollback_cell(sb_idx, col);
    }
    int live_row = row - m_scroll_offset;
    int vrows = 0;
    int vcols = 0;
    vterm_get_size(m_vterm, &vrows, &vcols);
    if (live_row < 0 || live_row >= vrows || col >= vcols) {
        return {};
    }
    VTermPos pos = {live_row, col};
    VTermScreenCell vcell{};
    if (!vterm_screen_get_cell(m_screen, pos, &vcell)) {
        return {};
    }
    return convert_vterm_cell(vcell);
}

TerminalCell TerminalEmulator::get_cell_abs(int abs_row, int col) const {
    if (abs_row < 0 || col < 0) return {};
    const int sbSize = static_cast<int>(m_scrollback.size());
    if (abs_row < sbSize) {
        // abs_row 0 = oldest (deque back), sbSize-1 = newest (deque front)
        return get_scrollback_cell(sbSize - 1 - abs_row, col);
    }
    const int live_row = abs_row - sbSize;
    int vrows = 0;
    int vcols = 0;
    vterm_get_size(m_vterm, &vrows, &vcols);
    if (live_row < 0 || live_row >= vrows || col >= vcols) {
        return {};
    }
    VTermScreenCell vcell{};
    if (!vterm_screen_get_cell(m_screen, VTermPos{live_row, col}, &vcell)) {
        return {};
    }
    return convert_vterm_cell(vcell);
}

int TerminalEmulator::total_lines() const noexcept {
    int vrows = 0;
    int vcols = 0;
    vterm_get_size(m_vterm, &vrows, &vcols);
    return static_cast<int>(m_scrollback.size()) + vrows;
}

// scrollback_row 0 = most-recently-pushed (index 0 in deque)
TerminalCell TerminalEmulator::get_scrollback_cell(int scrollback_row, int col) const {
    if (scrollback_row < 0 || scrollback_row >= static_cast<int>(m_scrollback.size())) {
        return {};
    }
    const auto& line = m_scrollback[static_cast<size_t>(scrollback_row)];
    if (col < 0 || col >= static_cast<int>(line.size())) {
        return {};
    }
    return convert_vterm_cell(line[static_cast<size_t>(col)]);
}

void TerminalEmulator::get_cursor_pos(int& row, int& col) const {
    row = m_cursor_row;
    col = m_cursor_col;
}

void TerminalEmulator::mark_all_dirty() {
    VTermPos size{};
    vterm_get_size(m_vterm, &size.row, &size.col);
    m_dirty_rects.clear();
    m_dirty_rects.push_back({0, size.row, 0, size.col});
    if (on_damage) on_damage();
}

void TerminalEmulator::scroll_up(int lines) {
    if (lines <= 0) return;
    int max_offset = static_cast<int>(m_scrollback.size());
    const int next = std::min(m_scroll_offset + lines, max_offset);
    if (next == m_scroll_offset) return;
    m_scroll_offset = next;
    mark_all_dirty();
}

void TerminalEmulator::scroll_down(int lines) {
    if (lines <= 0) return;
    const int next = std::max(m_scroll_offset - lines, 0);
    if (next == m_scroll_offset) return;
    m_scroll_offset = next;
    mark_all_dirty();
}

void TerminalEmulator::set_scroll_offset(int offset) {
    const int max_offset = static_cast<int>(m_scrollback.size());
    const int clamped = std::clamp(offset, 0, max_offset);
    if (clamped == m_scroll_offset) return;
    m_scroll_offset = clamped;
    mark_all_dirty();
}

void TerminalEmulator::reset_scroll() noexcept {
    if (m_scroll_offset != 0) {
        m_scroll_offset = 0;
        mark_all_dirty();
    }
}

void TerminalEmulator::clear_scrollback() {
    m_scrollback.clear();
    m_scroll_offset = 0;
    mark_all_dirty();
}

void TerminalEmulator::set_max_scrollback(int max_lines) {
    m_max_scrollback = std::clamp(max_lines, 1000, 100000);
    int evicted = 0;
    while (static_cast<int>(m_scrollback.size()) > m_max_scrollback) {
        m_scrollback.pop_back();
        ++evicted;
    }
    if (m_scroll_offset > static_cast<int>(m_scrollback.size())) {
        m_scroll_offset = static_cast<int>(m_scrollback.size());
    }
    if (evicted > 0) {
        if (on_scrollback_evicted) {
            on_scrollback_evicted(evicted);
        }
        mark_all_dirty();
    }
}

int TerminalEmulator::visual_row_to_abs_row(int visual_row) const noexcept {
    const int sbSize = static_cast<int>(m_scrollback.size());
    return sbSize - m_scroll_offset + visual_row;
}

void TerminalEmulator::scroll_to_abs_row(int abs_row, int viewport_rows) {
    const int sbSize = static_cast<int>(m_scrollback.size());
    if (sbSize <= 0 || viewport_rows <= 0) {
        reset_scroll();
        return;
    }
    // Place matched row near vertical center of viewport.
    const int topAbs = abs_row - (viewport_rows / 2);
    const int targetOffset = std::clamp(sbSize - topAbs, 0, sbSize);
    set_scroll_offset(targetOffset);
}

std::vector<SearchMatch> TerminalEmulator::find_text(const std::string& needle, bool case_sensitive) const {
    std::vector<SearchMatch> matches;
    if (needle.empty()) return matches;

    std::vector<uint32_t> target;
    decode_utf8_to_cps(needle, target, !case_sensitive);
    if (target.empty()) return matches;

    int vrows = 0;
    int vcols = 0;
    vterm_get_size(m_vterm, &vrows, &vcols);
    const int sbSize = static_cast<int>(m_scrollback.size());
    const int totalRows = sbSize + vrows;

    std::vector<uint32_t> rowCps;
    std::vector<int> rowCols;
    rowCps.reserve(static_cast<size_t>(std::max(1, vcols)));
    rowCols.reserve(static_cast<size_t>(std::max(1, vcols)));

    auto scanRow = [&](int absRow, int colCount, auto&& getCell) {
        rowCps.clear();
        rowCols.clear();
        for (int c = 0; c < colCount; ++c) {
            const VTermScreenCell vc = getCell(c);
            if (vc.chars[0] == static_cast<uint32_t>(-1)) continue;
            if (vc.chars[0] == 0) {
                rowCps.push_back(' ');
                rowCols.push_back(c);
            } else {
                for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL; ++k) {
                    const uint32_t cp = vc.chars[k];
                    if (cp == 0 || cp == static_cast<uint32_t>(-1)) break;
                    rowCps.push_back(case_sensitive ? cp : ascii_lower_cp(cp));
                    rowCols.push_back(c);
                }
            }
        }
        if (rowCps.size() < target.size()) return;
        for (size_t i = 0; i + target.size() <= rowCps.size(); ++i) {
            bool ok = true;
            for (size_t j = 0; j < target.size(); ++j) {
                if (rowCps[i + j] != target[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                SearchMatch m;
                m.abs_row = absRow;
                m.start_col = rowCols[i];
                m.end_col = rowCols[i + target.size() - 1];
                matches.push_back(m);
                if (matches.size() >= 2000) return;
            }
        }
    };

    // Oldest scrollback line (abs_row = 0) -> newest scrollback line (abs_row = sbSize - 1)
    for (int absRow = 0; absRow < sbSize && matches.size() < 2000; ++absRow) {
        const size_t dqIdx = static_cast<size_t>(sbSize - 1 - absRow);
        const auto& line = m_scrollback[dqIdx];
        scanRow(absRow, static_cast<int>(line.size()), [&](int c) -> VTermScreenCell {
            return line[static_cast<size_t>(c)];
        });
    }
    // Live screen rows (abs_row = sbSize .. sbSize + vrows - 1)
    for (int r = 0; r < vrows && matches.size() < 2000; ++r) {
        scanRow(sbSize + r, vcols, [&](int c) -> VTermScreenCell {
            VTermScreenCell vc{};
            vterm_screen_get_cell(m_screen, VTermPos{r, c}, &vc);
            return vc;
        });
    }
    (void)totalRows;
    return matches;
}

int TerminalEmulator::osc_fallback_cb(int command, VTermStringFragment frag, void* user) {
    auto* em = static_cast<TerminalEmulator*>(user);
    if (!em) return 0;
    if (command != 7) {
        return 0;
    }

    constexpr size_t kMaxOscBytes = 1024 * 1024;
    if (frag.initial) {
        em->m_osc_cmd = command;
        em->m_osc_buf.clear();
    }
    if (em->m_osc_cmd != command) return 0;
    if (frag.str && frag.len > 0 && em->m_osc_buf.size() < kMaxOscBytes) {
        const size_t take = std::min(frag.len, kMaxOscBytes - em->m_osc_buf.size());
        em->m_osc_buf.append(frag.str, take);
    }
    if (!frag.final) return 1;

    const std::string payload = std::move(em->m_osc_buf);
    em->m_osc_buf.clear();
    em->m_osc_cmd = -1;

    if (command == 7) {
        // Format: file://[host]/path/to/dir
        constexpr std::string_view kPrefix = "file://";
        if (payload.rfind(kPrefix, 0) == 0) {
            const size_t slash = payload.find('/', kPrefix.size());
            if (slash != std::string::npos) {
                const std::string decoded = decode_percent_uri(payload.substr(slash));
                if (!decoded.empty() && em->on_cwd_change) {
                    em->on_cwd_change(decoded);
                }
            }
        }
        return 1;
    }

    return 0;
}

int TerminalEmulator::selection_set_cb(VTermSelectionMask mask, VTermStringFragment frag, void* user) {
    auto* em = static_cast<TerminalEmulator*>(user);
    if (!em) return 0;
    constexpr size_t kMaxClipBytes = 1024 * 1024;
    if (frag.initial) {
        em->m_sel_osc52_mask = mask;
        em->m_sel_osc52_buf.clear();
    }
    if (frag.str && frag.len > 0 && em->m_sel_osc52_buf.size() < kMaxClipBytes) {
        const size_t take = std::min(frag.len, kMaxClipBytes - em->m_sel_osc52_buf.size());
        em->m_sel_osc52_buf.append(frag.str, take);
    }
    if (!frag.final) return 1;
    const std::string payload = std::move(em->m_sel_osc52_buf);
    em->m_sel_osc52_buf.clear();
    if (!payload.empty() && em->on_clipboard_set) {
        const bool usePrimary = ((em->m_sel_osc52_mask & VTERM_SELECTION_PRIMARY) != 0) &&
                                ((em->m_sel_osc52_mask & VTERM_SELECTION_CLIPBOARD) == 0);
        em->on_clipboard_set(payload, usePrimary);
    }
    return 1;
}

int TerminalEmulator::damage_cb(VTermRect rect, void* user) {
    auto* emulator = static_cast<TerminalEmulator*>(user);
    if (emulator->m_dirty_rects.size() >= MAX_DIRTY_RECTS) {
        VTermPos size{};
        vterm_get_size(emulator->m_vterm, &size.row, &size.col);
        emulator->m_dirty_rects.clear();
        emulator->m_dirty_rects.push_back({0, size.row, 0, size.col});
    } else {
        emulator->m_dirty_rects.push_back(rect);
    }
    if (emulator->on_damage) {
        emulator->on_damage();
    }
    return 1;
}

int TerminalEmulator::moverect_cb(VTermRect dest, VTermRect src, void* user) {
    auto* emulator = static_cast<TerminalEmulator*>(user);
    if (emulator->m_dirty_rects.size() + 2 > MAX_DIRTY_RECTS) {
        VTermPos size{};
        vterm_get_size(emulator->m_vterm, &size.row, &size.col);
        emulator->m_dirty_rects.clear();
        emulator->m_dirty_rects.push_back({0, size.row, 0, size.col});
    } else {
        emulator->m_dirty_rects.push_back(dest);
        emulator->m_dirty_rects.push_back(src);
    }
    if (emulator->on_damage) {
        emulator->on_damage();
    }
    return 1;
}

int TerminalEmulator::movecursor_cb(VTermPos pos, VTermPos oldpos, int visible, void* user) {
    (void)oldpos;
    auto* emulator = static_cast<TerminalEmulator*>(user);
    emulator->m_cursor_row = pos.row;
    emulator->m_cursor_col = pos.col;
    emulator->m_cursor_visible = (visible != 0);
    if (emulator->on_cursor_move) {
        emulator->on_cursor_move(pos.row, pos.col);
    }
    return 1;
}

int TerminalEmulator::settermprop_cb(VTermProp prop, VTermValue* val, void* user) {
    auto* emulator = static_cast<TerminalEmulator*>(user);
    if (!emulator || !val) return 0;

    switch (prop) {
        case VTERM_PROP_CURSORVISIBLE:
            emulator->m_cursor_visible = (val->boolean != 0);
            if (emulator->on_cursor_visible_change) {
                emulator->on_cursor_visible_change(emulator->m_cursor_visible);
            }
            return 1;
        case VTERM_PROP_CURSORBLINK:
            emulator->m_cursor_blink = (val->boolean != 0);
            if (emulator->on_cursor_blink_change) {
                emulator->on_cursor_blink_change(emulator->m_cursor_blink);
            }
            return 1;
        case VTERM_PROP_CURSORSHAPE:
            emulator->m_cursor_shape = val->number;
            if (emulator->on_cursor_shape_change) {
                emulator->on_cursor_shape_change(emulator->m_cursor_shape);
            }
            return 1;
        case VTERM_PROP_ALTSCREEN:
            emulator->m_alt_screen = (val->boolean != 0);
            if (emulator->m_alt_screen && emulator->m_scroll_offset != 0) {
                emulator->m_scroll_offset = 0;
            }
            emulator->mark_all_dirty();
            return 1;
        case VTERM_PROP_REVERSE:
            emulator->m_reverse_screen = (val->boolean != 0);
            emulator->mark_all_dirty();
            return 1;
        case VTERM_PROP_MOUSE:
            emulator->m_mouse_mode = val->number;
            return 1;
        case VTERM_PROP_FOCUSREPORT:
            emulator->m_focus_report = (val->boolean != 0);
            return 1;
        case VTERM_PROP_TITLE: {
            if (val->string.initial) {
                emulator->m_title_buf.clear();
            }
            if (val->string.str && val->string.len > 0) {
                emulator->m_title_buf.append(val->string.str, val->string.len);
                if (emulator->m_title_buf.size() > 512) {
                    emulator->m_title_buf.resize(512);
                }
            }
            if (val->string.final) {
                emulator->m_title = emulator->m_title_buf;
                if (emulator->on_title_change) {
                    emulator->on_title_change(emulator->m_title);
                }
            }
            return 1;
        }
        default:
            return 0;
    }
}

int TerminalEmulator::bell_cb(void* user) {
    auto* emulator = static_cast<TerminalEmulator*>(user);
    if (emulator && emulator->on_bell) {
        emulator->on_bell();
    }
    return 1;
}

int TerminalEmulator::sb_pushline_cb(int cols, const VTermScreenCell* cells, void* user) {
    auto* em = static_cast<TerminalEmulator*>(user);
    std::vector<VTermScreenCell> line(cells, cells + cols);
    em->m_scrollback.push_front(std::move(line));
    em->m_cols_at_push = cols;
    // Keep the user's scrolled viewport anchored while new lines arrive.
    if (em->m_scroll_offset > 0 && em->m_scroll_offset < em->m_max_scrollback) {
        ++em->m_scroll_offset;
    }
    if (static_cast<int>(em->m_scrollback.size()) > em->m_max_scrollback) {
        em->m_scrollback.pop_back();
        if (em->m_scroll_offset > static_cast<int>(em->m_scrollback.size())) {
            em->m_scroll_offset = static_cast<int>(em->m_scrollback.size());
        }
        if (em->on_scrollback_evicted) {
            em->on_scrollback_evicted(1);
        }
    }
    return 1;
}

int TerminalEmulator::sb_popline_cb(int cols, VTermScreenCell* cells, void* user) {
    auto* em = static_cast<TerminalEmulator*>(user);
    if (em->m_scrollback.empty() || cols <= 0 || !cells) {
        return 0;
    }
    auto make_blank_cell = []() {
        VTermScreenCell blank{};
        blank.width = 1;
        blank.fg.type = VTERM_COLOR_DEFAULT_FG;
        blank.bg.type = VTERM_COLOR_DEFAULT_BG;
        return blank;
    };
    const auto& line = em->m_scrollback.front();
    const int n = std::min(cols, static_cast<int>(line.size()));
    for (int i = 0; i < n; ++i) {
        VTermScreenCell c = line[static_cast<size_t>(i)];
        // libvterm 0.3.3 requires width in {1, 2}; width == 0 hangs vterm_set_size().
        if (c.width < 1 || c.width > 2) {
            c.width = 1;
        }
        // Drop orphaned continuation marker if its leading wide cell was lost.
        if (c.chars[0] == static_cast<uint32_t>(-1) &&
            (i == 0 || cells[i - 1].width != 2)) {
            c = make_blank_cell();
        }
        cells[i] = c;
    }
    // If shrinking split a double-width (CJK/emoji) cell at the right edge, replace it.
    if (n > 0 && n == cols && cells[n - 1].width == 2) {
        cells[n - 1] = make_blank_cell();
    }
    // Zero-initialized VTermScreenCell has fg.type/bg.type == 0 (explicit RGB 0,0,0!),
    // which paints solid black rectangles on live rows popped during window maximize/resize.
    for (int i = n; i < cols; ++i) {
        cells[i] = make_blank_cell();
    }
    em->m_scrollback.pop_front();
    if (em->m_scroll_offset > static_cast<int>(em->m_scrollback.size())) {
        em->m_scroll_offset = static_cast<int>(em->m_scrollback.size());
    }
    return 1;
}

int TerminalEmulator::sb_clear_cb(void* user) {
    auto* em = static_cast<TerminalEmulator*>(user);
    if (em) {
        em->m_scrollback.clear();
        em->m_scroll_offset = 0;
    }
    return 1;
}

void TerminalEmulator::output_cb(const char *s, size_t len, void *user) {
    auto* emulator = static_cast<TerminalEmulator*>(user);
    if (emulator->on_output) {
        emulator->on_output(s, len);
    }
}

} // namespace tinexus::terminal
