// SPDX-License-Identifier: GPL-2.0-or-later
#include "terminal/TerminalEmulator.hpp"
#include "terminal/pty_process.hpp"
#include "TerminalConfig.hpp"
#include <cassert>
#include <cerrno>
#include <iostream>
#include <string>
#include <unistd.h>

static void test_scrollback_resize_no_hang() {
    tinexus::terminal::TerminalEmulator emu(28, 106);

    // Fill past MAX_SCROLLBACK (10000) with mixed ASCII, CJK, and emoji double-width chars.
    std::string pad(180, 'x');
    for (int i = 0; i < tinexus::terminal::TerminalEmulator::max_scrollback() + 200; ++i) {
        std::string line = "L" + std::to_string(i) + " \xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C"
                           " \xF0\x9F\x9A\x80\xF0\x9F\x94\xA5 " + pad + "\r\n";
        emu.write_input(line.c_str(), line.size());
    }
    assert(emu.scrollback_size() == tinexus::terminal::TerminalEmulator::max_scrollback());

    // Rapid maximize/restore + odd column counts to trigger wide-char splits and padding.
    const int sizes[][2] = {
        {54, 240}, {28, 106}, {58, 270}, {26, 95}, {50, 210}, {27, 107},
        {60, 240}, {30, 120}, {52, 239}, {27, 106}, {52, 238}, {27, 105},
        {12, 21},  {12, 20},  {12, 19},  {40, 160}
    };
    for (int iter = 0; iter < 30; ++iter) {
        for (const auto& s : sizes) {
            emu.resize(s[0], s[1]);
        }
    }

    // Verify all visible cells have valid widths and no orphaned continuation markers.
    for (int r = 0; r < 40; ++r) {
        for (int c = 0; c < 160; ++c) {
            const auto cell = emu.get_cell(r, c);
            if (cell.codepoint == static_cast<uint32_t>(-1)) {
                assert(c > 0 && emu.get_cell(r, c - 1).width == 2);
            }
            if (cell.width == 2) {
                assert(c < 159);
            }
        }
    }

    // Also test explicit scrollback view + resize with double-width text right at edge.
    tinexus::terminal::TerminalEmulator wide_emu(4, 12);
    for (int i = 0; i < 30; ++i) {
        const std::string line = "A\xE4\xBD\xA0\xE5\xA5\xBD\xF0\x9F\x9A\x80\xF0\x9F\x8E\x89Z\r\n";
        wide_emu.write_input(line.c_str(), line.size());
    }
    wide_emu.scroll_up(10);
    wide_emu.resize(4, 5);
    wide_emu.resize(4, 6);
    wide_emu.resize(4, 7);
    wide_emu.resize(8, 24);
    wide_emu.resize(4, 5);
    wide_emu.resize(8, 30);
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 30; ++c) {
            const auto cell = wide_emu.get_cell(r, c);
            assert(cell.codepoint != static_cast<uint32_t>(-1) || (c > 0 && wide_emu.get_cell(r, c - 1).width == 2));
        }
    }
    std::cout << "[PASS] test_scrollback_resize_no_hang\n";
}

static void test_dirty_rects_bounded() {
    tinexus::terminal::TerminalEmulator emu(24, 80);
    for (int i = 0; i < 500; ++i) {
        const std::string line = "output line " + std::to_string(i) + "\r\n";
        emu.write_input(line.c_str(), line.size());
    }
    assert(emu.dirty_rects().size() <= 256);
    emu.clear_dirty_rects();
    assert(emu.dirty_rects().empty());
    std::cout << "[PASS] test_dirty_rects_bounded\n";
}

static void test_pty_eagain_distinct_from_exit() {
    tinexus::terminal::PtyProcess pty;
    assert(pty.spawn("/bin/sleep", {"5"}, 80, 24));
    char buf[64];
    const ssize_t n = pty.read_bytes(buf, sizeof(buf));
    assert(n == 0);
    assert(errno == EAGAIN || errno == EWOULDBLOCK);
    assert(pty.is_running());
    pty.terminate();
    std::cout << "[PASS] test_pty_eagain_distinct_from_exit\n";
}

static void test_theme_palettes_and_true_black() {
    tinexus::terminal::TerminalEmulator emu(10, 40);

    // Explicit truecolor pure black (RGB 0,0,0) must remain (0,0,0) and not default_fg/bg.
    const std::string blackSeq = "\x1b[38;2;0;0;0;48;2;0;0;0mX\x1b[0m";
    emu.write_input(blackSeq.c_str(), blackSeq.size());
    const auto cell = emu.get_cell(0, 0);
    assert(cell.codepoint == 'X');
    assert(!cell.attrs.default_fg && cell.attrs.fg_red == 0 && cell.attrs.fg_green == 0 && cell.attrs.fg_blue == 0);
    assert(!cell.attrs.default_bg && cell.attrs.bg_red == 0 && cell.attrs.bg_green == 0 && cell.attrs.bg_blue == 0);

    // ANSI yellow (color 3) must differ meaningfully between dark and light themes.
    emu.set_theme_colors(true);
    const std::string yellowSeq = "\r\n\x1b[33mY\x1b[0m";
    emu.write_input(yellowSeq.c_str(), yellowSeq.size());
    const auto darkY = emu.get_cell(1, 0);
    emu.set_theme_colors(false);
    const auto lightY = emu.get_cell(1, 0);
    assert(darkY.attrs.fg_red != lightY.attrs.fg_red || darkY.attrs.fg_green != lightY.attrs.fg_green);
    std::cout << "[PASS] test_theme_palettes_and_true_black\n";
}

static void test_graphemes_and_wide_cells() {
    tinexus::terminal::TerminalEmulator emu(10, 40);
    // Combining non-spacing mark 'e' + U+0301 (acute) + CJK '你' (U+4F60, width 2)
    // (Note: libvterm 0.3.3 combines Mn marks into chars[]; spacing Mc marks like
    // Devanagari U+093F are placed in the next cell until full HarfBuzz shaping.)
    const std::string text = "e\xCC\x81\xE4\xBD\xA0";
    emu.write_input(text.c_str(), text.size());

    const auto comb = emu.get_cell(0, 0);
    assert(comb.chars[0] == 'e');
    assert(comb.chars[1] == 0x0301);

    bool foundWide = false;
    bool foundCont = false;
    for (int c = 0; c < 10; ++c) {
        const auto cell = emu.get_cell(0, c);
        if (cell.codepoint == 0x4F60 && cell.width == 2) {
            foundWide = true;
            assert(c + 1 < 10 && emu.get_cell(0, c + 1).is_continuation());
            foundCont = true;
        }
    }
    assert(foundWide && foundCont);
    std::cout << "[PASS] test_graphemes_and_wide_cells\n";
}

static void test_osc_title_cursor_bell_and_mouse() {
    tinexus::terminal::TerminalEmulator emu(10, 40);
    std::string gotTitle;
    int bells = 0;
    bool lastVisible = true;
    int lastShape = 0;
    std::string outBuf;

    emu.on_title_change = [&](const std::string& t) { gotTitle = t; };
    emu.on_bell = [&]() { ++bells; };
    emu.on_cursor_visible_change = [&](bool v) { lastVisible = v; };
    emu.on_cursor_shape_change = [&](int s) { lastShape = s; };
    emu.on_output = [&](const char* d, size_t n) { outBuf.append(d, n); };

    // Dynamic OSC 0 title + BEL + cursor hide + underline cursor (DECSCUSR 4) + SGR mouse + focus report
    const std::string seq = "\x1b]0;Tinexus Test Title\x07\x07\x1b[?25l\x1b[4 q\x1b[?1000;1006h\x1b[?1004h";
    emu.write_input(seq.c_str(), seq.size());

    assert(gotTitle == "Tinexus Test Title");
    assert(bells >= 1);
    assert(!lastVisible);
    assert(lastShape == VTERM_PROP_CURSORSHAPE_UNDERLINE);
    assert(emu.mouse_mode() != VTERM_PROP_MOUSE_NONE);

    outBuf.clear();
    emu.send_mouse_button(2, 5, 1, true, VTERM_MOD_NONE);
    assert(outBuf.find("\x1b[<") != std::string::npos);

    outBuf.clear();
    emu.send_focus(true);
    assert(outBuf == "\x1b[I");
    outBuf.clear();
    emu.send_focus(false);
    assert(outBuf == "\x1b[O");
    std::cout << "[PASS] test_osc_title_cursor_bell_and_mouse\n";
}

static void test_bracketed_paste() {
    tinexus::terminal::TerminalEmulator emu(10, 40);
    std::string outBuf;
    emu.on_output = [&](const char* d, size_t n) { outBuf.append(d, n); };

    // Enable bracketed paste mode
    const std::string on = "\x1b[?2004h";
    emu.write_input(on.c_str(), on.size());
    outBuf.clear();
    emu.paste_text("line1\nline2", 11);
    assert(outBuf == "\x1b[200~line1\rline2\x1b[201~");

    // Disable bracketed paste mode
    const std::string off = "\x1b[?2004l";
    emu.write_input(off.c_str(), off.size());
    outBuf.clear();
    emu.paste_text("a\nb", 3);
    assert(outBuf == "a\rb");
    std::cout << "[PASS] test_bracketed_paste\n";
}

static void test_scrollback_anchor_and_clear() {
    tinexus::terminal::TerminalEmulator emu(5, 20);
    for (int i = 0; i < 30; ++i) {
        const std::string l = "row " + std::to_string(i) + "\r\n";
        emu.write_input(l.c_str(), l.size());
    }
    emu.scroll_up(5);
    const int before = emu.scroll_offset();
    assert(before == 5);
    const std::string extra = "new1\r\nnew2\r\n";
    emu.write_input(extra.c_str(), extra.size());
    // Viewport stays anchored as new lines push into scrollback.
    assert(emu.scroll_offset() == before + 2);

    // CSI 3 J clears scrollback buffer.
    const std::string clr = "\x1b[3J";
    emu.write_input(clr.c_str(), clr.size());
    assert(emu.scrollback_size() == 0);
    assert(emu.scroll_offset() == 0);
    std::cout << "[PASS] test_scrollback_anchor_and_clear\n";
}

static void test_colorterm_and_exit_code() {
    tinexus::terminal::PtyProcess pty;
    assert(pty.spawn("/bin/sh", {"-c", "printf '%s' \"$COLORTERM\"; exit 42"}, 80, 24));
    std::string out;
    char buf[128];
    for (int i = 0; i < 100; ++i) {
        const ssize_t n = pty.read_bytes(buf, sizeof(buf));
        if (n > 0) out.append(buf, static_cast<size_t>(n));
        if (!pty.is_running() && n <= 0) break;
        usleep(10000);
    }
    assert(out.find("truecolor") != std::string::npos);
    assert(pty.exit_code() == 42);
    std::cout << "[PASS] test_colorterm_and_exit_code\n";
}

static void test_osc7_and_osc52_and_search() {
    tinexus::terminal::TerminalEmulator emu(5, 40);
    std::string gotCwd;
    std::string gotClip;
    bool gotPrimary = true;
    emu.on_cwd_change = [&](const std::string& p) { gotCwd = p; };
    emu.on_clipboard_set = [&](const std::string& t, bool prim) {
        gotClip = t;
        gotPrimary = prim;
    };

    // OSC 7 with percent-encoded space
    const std::string osc7 = "\x1b]7;file://host/tmp/my%20dir\x07";
    emu.write_input(osc7.c_str(), osc7.size());
    assert(gotCwd == "/tmp/my dir");

    // OSC 52 read query '?' MUST be ignored (security)
    const std::string osc52Query = "\x1b]52;c;?\x07";
    emu.write_input(osc52Query.c_str(), osc52Query.size());
    assert(gotClip.empty());

    // OSC 52 write base64("hello") == "aGVsbG8="
    const std::string osc52Write = "\x1b]52;c;aGVsbG8=\x07";
    emu.write_input(osc52Write.c_str(), osc52Write.size());
    assert(gotClip == "hello" && !gotPrimary);

    // Scrollback search (case-insensitive & case-sensitive)
    for (int i = 0; i < 12; ++i) {
        const std::string l = (i == 2 ? "Found NEEDLE here\r\n" : (i == 9 ? "Another needle\r\n" : "filler line\r\n"));
        emu.write_input(l.c_str(), l.size());
    }
    const auto ci = emu.find_text("needle", false);
    assert(ci.size() == 2);
    const auto cs = emu.find_text("NEEDLE", true);
    assert(cs.size() == 1);
    emu.scroll_to_abs_row(cs[0].abs_row, 5);
    assert(emu.scroll_offset() > 0);
    std::cout << "[PASS] test_osc7_and_osc52_and_search\n";
}

static void test_terminal_config_parser() {
    const std::string raw = R"(
        # comment
        font_family = "Fira Code" # trailing comment
        font_size = 99
        scrollback = 50
        padding_x = 16
        padding_y = 12
        cursor_shape = "bar"
        cursor_blink = false
        opacity = 0.2
    )";
    const auto cfg = tinexus::terminal::parse_terminal_config(raw);
    assert(cfg.font_family == "Fira Code");
    assert(cfg.font_size == 32);     // clamped max
    assert(cfg.scrollback == 1000);  // clamped min
    assert(cfg.padding_x == 16);
    assert(cfg.padding_y == 12);
    assert(cfg.cursor_shape == "bar");
    assert(!cfg.cursor_blink);
    assert(cfg.opacity >= 0.59 && cfg.opacity <= 0.61); // clamped min 0.60
    assert(!cfg.visual_bell); // default OFF

    // Round-trip serialization preserves visual_bell & sanitizes quotes.
    tinexus::terminal::TerminalConfig edited = cfg;
    edited.visual_bell = true;
    edited.font_family = "JetBrains \"Mono\"";
    const auto roundTrip = tinexus::terminal::parse_terminal_config(
        tinexus::terminal::serialize_terminal_config(edited));
    assert(roundTrip.visual_bell);
    assert(roundTrip.font_family.find('"') == std::string::npos);
    assert(roundTrip.cursor_shape == "bar");
    std::cout << "[PASS] test_terminal_config_parser\n";
}

static void test_abs_row_access_and_eviction() {
    tinexus::terminal::TerminalEmulator emu(4, 20);
    int evictedCount = 0;
    emu.on_scrollback_evicted = [&](int n) { evictedCount += n; };
    emu.set_max_scrollback(1000);

    for (int i = 0; i < 1010; ++i) {
        const std::string l = "L" + std::to_string(i) + "\r\n";
        emu.write_input(l.c_str(), l.size());
    }
    assert(evictedCount > 0);
    assert(emu.total_lines() == emu.scrollback_size() + 4);
    // Scroll up and confirm abs_row mapping stays aligned with get_cell(visualRow, col).
    emu.scroll_up(15);
    const int absTop = emu.visual_row_to_abs_row(0);
    const auto viaVisual = emu.get_cell(0, 0);
    const auto viaAbs = emu.get_cell_abs(absTop, 0);
    assert(viaVisual.codepoint == viaAbs.codepoint);
    (void)viaVisual;
    (void)viaAbs;
    std::cout << "[PASS] test_abs_row_access_and_eviction\n";
}

static void test_scrollback_wide_resize_default_bg() {
    // Regression: after widening/maximizing, scrollback rows saved at the old narrower
    // width have fewer columns than the new viewport. Cells past line.size() MUST
    // report default_bg=true (never default_bg=false + RGB 0,0,0 solid black box!).
    tinexus::terminal::TerminalEmulator emu(6, 40);
    for (int i = 0; i < 20; ++i) {
        const std::string l = "line " + std::to_string(i) + "\r\n";
        emu.write_input(l.c_str(), l.size());
    }
    emu.resize(10, 120);
    emu.scroll_up(8);
    const auto pastEnd = emu.get_cell(0, 80);
    assert(pastEnd.attrs.default_fg);
    assert(pastEnd.attrs.default_bg);
    const auto pastEndAbs = emu.get_cell_abs(0, 80);
    assert(pastEndAbs.attrs.default_fg);
    assert(pastEndAbs.attrs.default_bg);
    // Also verify LIVE rows popped back from scrollback by libvterm's sb_popline_cb
    // during maximize/resize (scroll_offset == 0): padded columns past old width MUST
    // have default_fg=true and default_bg=true (never RGB 0,0,0 solid black box!).
    emu.reset_scroll();
    assert(emu.scroll_offset() == 0);
    const auto poppedLive = emu.get_cell(0, 80);
    assert(poppedLive.attrs.default_fg);
    assert(poppedLive.attrs.default_bg);
    (void)pastEnd;
    (void)pastEndAbs;
    (void)poppedLive;
    std::cout << "[PASS] test_scrollback_wide_resize_default_bg\n";
}

static void test_shrink_scrollback_fires_evicted() {
    tinexus::terminal::TerminalEmulator emu(4, 40);
    emu.set_max_scrollback(5000);
    for (int i = 0; i < 1500; ++i) {
        const std::string l = "row " + std::to_string(i) + "\r\n";
        emu.write_input(l.c_str(), l.size());
    }
    const int before = emu.scrollback_size();
    assert(before > 1000);
    int evictedTotal = 0;
    emu.on_scrollback_evicted = [&](int n) { evictedTotal += n; };
    emu.set_max_scrollback(1000);
    assert(emu.scrollback_size() == 1000);
    assert(evictedTotal == before - 1000);
    (void)before;
    (void)evictedTotal;
    std::cout << "[PASS] test_shrink_scrollback_fires_evicted\n";
}

int main() {
    test_scrollback_resize_no_hang();
    test_dirty_rects_bounded();
    test_pty_eagain_distinct_from_exit();
    test_theme_palettes_and_true_black();
    test_graphemes_and_wide_cells();
    test_osc_title_cursor_bell_and_mouse();
    test_bracketed_paste();
    test_scrollback_anchor_and_clear();
    test_colorterm_and_exit_code();
    test_osc7_and_osc52_and_search();
    test_terminal_config_parser();
    test_abs_row_access_and_eviction();
    test_scrollback_wide_resize_default_bg();
    test_shrink_scrollback_fires_evicted();
    return 0;
}
