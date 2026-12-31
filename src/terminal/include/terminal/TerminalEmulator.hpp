// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_TERMINAL_EMULATOR_HPP
#define TINEXUS_TERMINAL_EMULATOR_HPP

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include <functional>
#include <vterm.h>

namespace tinexus::terminal {

struct CellAttrs {
    bool bold{false};
    bool italic{false};
    bool underline{false};
    uint8_t underline_style{0}; // 0=off, 1=single, 2=double, 3=curly
    bool blink{false};
    bool reverse{false};
    bool conceal{false};
    bool strike{false};
    bool default_fg{false};
    bool default_bg{false};
    uint8_t fg_red{0}, fg_green{0}, fg_blue{0};
    uint8_t bg_red{0}, bg_green{0}, bg_blue{0};
};

struct TerminalCell {
    uint32_t codepoint{0};
    std::array<uint32_t, VTERM_MAX_CHARS_PER_CELL> chars{};
    CellAttrs attrs;
    uint8_t width{1};

    [[nodiscard]] bool is_continuation() const noexcept {
        return codepoint == static_cast<uint32_t>(-1);
    }
};

struct SearchMatch {
    int abs_row{0};
    int start_col{0};
    int end_col{0}; // inclusive
};

class TerminalEmulator {
public:
    TerminalEmulator(int rows, int cols);
    ~TerminalEmulator();

    void resize(int rows, int cols);
    void write_input(const char* data, size_t len);

    void send_key(VTermKey key, VTermModifier mod);
    void send_unichar(uint32_t c, VTermModifier mod);
    void paste_text(const char* data, size_t len);
    void send_mouse_button(int row, int col, int button, bool pressed, VTermModifier mod);
    void send_mouse_move(int row, int col, VTermModifier mod);
    void send_focus(bool focused);
    void set_theme_colors(bool dark);

    std::function<void(const char*, size_t)> on_output;
    std::function<void()> on_damage;
    std::function<void(int row, int col)> on_cursor_move;  // fires when cursor position changes
    std::function<void(const std::string& title)> on_title_change;
    std::function<void(bool visible)> on_cursor_visible_change;
    std::function<void(bool blink)> on_cursor_blink_change;
    std::function<void(int shape)> on_cursor_shape_change;
    std::function<void()> on_bell;
    std::function<void(const std::string& cwd)> on_cwd_change;
    std::function<void(const std::string& text, bool use_primary)> on_clipboard_set;
    std::function<void(int evicted)> on_scrollback_evicted;

    TerminalCell get_cell(int row, int col) const;
    TerminalCell get_cell_abs(int abs_row, int col) const;
    int total_lines() const noexcept;
    void get_cursor_pos(int& row, int& col) const;
    std::vector<SearchMatch> find_text(const std::string& needle, bool case_sensitive) const;
    int visual_row_to_abs_row(int visual_row) const noexcept;
    void scroll_to_abs_row(int abs_row, int viewport_rows);
    void set_max_scrollback(int max_lines);
    [[nodiscard]] int max_scrollback_limit() const noexcept { return m_max_scrollback; }

    [[nodiscard]] bool cursor_visible() const noexcept { return m_cursor_visible; }
    [[nodiscard]] bool cursor_blink() const noexcept { return m_cursor_blink; }
    [[nodiscard]] int cursor_shape() const noexcept { return m_cursor_shape; }
    void set_cursor_blink(bool blink) noexcept { m_cursor_blink = blink; }
    void set_cursor_shape(int shape) noexcept { m_cursor_shape = shape; }
    [[nodiscard]] int mouse_mode() const noexcept { return m_mouse_mode; }
    [[nodiscard]] bool alt_screen() const noexcept { return m_alt_screen; }
    [[nodiscard]] bool reverse_screen() const noexcept { return m_reverse_screen; }
    [[nodiscard]] bool focus_report() const noexcept { return m_focus_report; }
    [[nodiscard]] const std::string& title() const noexcept { return m_title; }
    
    const std::vector<VTermRect>& dirty_rects() const { return m_dirty_rects; }
    void clear_dirty_rects() { m_dirty_rects.clear(); }
    // Push a single rect directly — used by TerminalWidget for cursor/selection dirty tracking
    void dirty_rects_push(const VTermRect& r) { m_dirty_rects.push_back(r); }
    void mark_all_dirty();

    // Scrollback buffer navigation.
    // scroll_up(n): move viewport n lines into history (positive = older output).
    // scroll_down(n): move viewport n lines toward live screen.
    // scroll_offset(): current number of lines scrolled above live screen (0 = live view).
    void scroll_up(int lines);
    void scroll_down(int lines);
    void set_scroll_offset(int offset);
    int scroll_offset() const noexcept { return m_scroll_offset; }
    void reset_scroll() noexcept;
    void clear_scrollback();
    int scrollback_size() const noexcept { return static_cast<int>(m_scrollback.size()); }
    static constexpr int max_scrollback() noexcept { return MAX_SCROLLBACK; }

private:
    static constexpr int MAX_SCROLLBACK = 10000;
    static constexpr size_t MAX_DIRTY_RECTS = 256;

    std::vector<VTermRect> m_dirty_rects;
    VTerm* m_vterm{nullptr};
    VTermScreen* m_screen{nullptr};
    VTermState* m_state{nullptr};

    // Scrollback buffer: each entry is one full screen-row of VTermScreenCells.
    // Front of deque = most recently scrolled-off line (just above live screen).
    // Back of deque = oldest line.
    std::deque<std::vector<VTermScreenCell>> m_scrollback;
    // How many lines above the live screen we are currently viewing.
    // 0 = live view, m_scrollback.size() = oldest visible.
    int m_scroll_offset{0};
    int m_cols_at_push{0};  // column count when lines were pushed (for consistency)
    int m_cursor_row{0};
    int m_cursor_col{0};
    bool m_cursor_visible{true};
    bool m_cursor_blink{true};
    int m_cursor_shape{VTERM_PROP_CURSORSHAPE_BLOCK};
    int m_mouse_mode{VTERM_PROP_MOUSE_NONE};
    bool m_alt_screen{false};
    bool m_reverse_screen{false};
    bool m_focus_report{false};
    bool m_dark_theme{true};
    std::string m_title;
    std::string m_title_buf;

    static int damage_cb(VTermRect rect, void* user);
    static int moverect_cb(VTermRect dest, VTermRect src, void* user);
    static int movecursor_cb(VTermPos pos, VTermPos oldpos, int visible, void* user);
    static int settermprop_cb(VTermProp prop, VTermValue* val, void* user);
    static int bell_cb(void* user);
    static int sb_pushline_cb(int cols, const VTermScreenCell* cells, void* user);
    static int sb_popline_cb(int cols, VTermScreenCell* cells, void* user);
    static int sb_clear_cb(void* user);
    static int osc_fallback_cb(int command, VTermStringFragment frag, void* user);
    static int selection_set_cb(VTermSelectionMask mask, VTermStringFragment frag, void* user);
    static void output_cb(const char *s, size_t len, void *user);

    int m_max_scrollback{MAX_SCROLLBACK};
    std::string m_osc_buf;
    int m_osc_cmd{-1};
    std::string m_sel_osc52_buf;
    std::vector<char> m_osc52_scratch;
    VTermSelectionMask m_sel_osc52_mask{};

    TerminalCell convert_vterm_cell(const VTermScreenCell& vcell) const;
    // Helper to read a cell from the scrollback deque (no libvterm involved)
    TerminalCell get_scrollback_cell(int scrollback_row, int col) const;
};

} // namespace tinexus::terminal

#endif // TINEXUS_TERMINAL_EMULATOR_HPP
