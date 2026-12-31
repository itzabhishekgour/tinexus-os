// SPDX-License-Identifier: GPL-2.0-or-later
#include "terminal/TerminalEmulator.hpp"
#include "terminal/pty_process.hpp"
#include <cassert>
#include <cerrno>
#include <iostream>
#include <string>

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

int main() {
    test_scrollback_resize_no_hang();
    test_dirty_rects_bounded();
    test_pty_eagain_distinct_from_exit();
    return 0;
}
