// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/input/shortcut_engine.hpp"
#include "common/logger.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

namespace tinexus::comp {

namespace {

constexpr uint32_t MOD_SHIFT = (1u << 0);
constexpr uint32_t MOD_CTRL  = (1u << 2);
constexpr uint32_t MOD_ALT   = (1u << 3);
constexpr uint32_t MOD_LOGO  = (1u << 6);

constexpr uint32_t KEY_ESCAPE        = 1;
constexpr uint32_t KEY_1             = 2;
constexpr uint32_t KEY_3             = 4;
constexpr uint32_t KEY_4             = 5;
constexpr uint32_t KEY_9             = 10;
constexpr uint32_t KEY_MINUS         = 12;
constexpr uint32_t KEY_EQUAL         = 13;
constexpr uint32_t KEY_BACKSPACE     = 14;
constexpr uint32_t KEY_TAB           = 15;
constexpr uint32_t KEY_Q             = 16;
constexpr uint32_t KEY_E             = 18;
constexpr uint32_t KEY_R             = 19;
constexpr uint32_t KEY_T             = 20;
constexpr uint32_t KEY_RETURN        = 28;
constexpr uint32_t KEY_K             = 37;
constexpr uint32_t KEY_L             = 38;
constexpr uint32_t KEY_F             = 33;
constexpr uint32_t KEY_SPACE         = 57;
constexpr uint32_t KEY_V             = 47;
constexpr uint32_t KEY_F1            = 59;
constexpr uint32_t KEY_F4            = 62;
constexpr uint32_t KEY_F10           = 68;
constexpr uint32_t KEY_F11           = 87;
constexpr uint32_t KEY_F12           = 88;
constexpr uint32_t KEY_SYSRQ         = 99;
constexpr uint32_t KEY_UP            = 103;
constexpr uint32_t KEY_LEFT          = 105;
constexpr uint32_t KEY_RIGHT         = 106;
constexpr uint32_t KEY_DOWN          = 108;
constexpr uint32_t KEY_DELETE        = 111;
constexpr uint32_t KEY_MUTE          = 113;
constexpr uint32_t KEY_VOLUMEDOWN    = 114;
constexpr uint32_t KEY_VOLUMEUP      = 115;
constexpr uint32_t KEY_BRIGHTNESSDOWN= 232;
constexpr uint32_t KEY_BRIGHTNESSUP  = 233;

constexpr uint32_t SYM_space         = 0x0020;
constexpr uint32_t SYM_numbersign    = 0x0023;
constexpr uint32_t SYM_dollar        = 0x0024;
constexpr uint32_t SYM_3             = 0x0033;
constexpr uint32_t SYM_4             = 0x0034;
constexpr uint32_t SYM_K             = 0x004b;
constexpr uint32_t SYM_k             = 0x006b;
constexpr uint32_t SYM_F4            = 0xffc1;
constexpr uint32_t SYM_Return        = 0xff0d;
constexpr uint32_t SYM_Tab           = 0xff09;
constexpr uint32_t SYM_ISO_Left_Tab  = 0xfe20;
constexpr uint32_t SYM_Escape        = 0xff1b;
constexpr uint32_t SYM_BackSpace     = 0xff08;
constexpr uint32_t SYM_Delete        = 0xffff;
constexpr uint32_t SYM_Left          = 0xff51;
constexpr uint32_t SYM_Up            = 0xff52;
constexpr uint32_t SYM_Right         = 0xff53;
constexpr uint32_t SYM_Down          = 0xff54;
constexpr uint32_t SYM_Print         = 0xff61;
constexpr uint32_t SYM_AudioLowerVol = 0x1008ff11;
constexpr uint32_t SYM_AudioMute     = 0x1008ff12;
constexpr uint32_t SYM_AudioRaiseVol = 0x1008ff13;
constexpr uint32_t SYM_MonBrightDown = 0x1008ff03;
constexpr uint32_t SYM_MonBrightUp   = 0x1008ff02;

std::string trim_copy(std::string s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string lower_copy(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

bool parse_combo_string(const std::string& combo, const std::string& action, ShortcutBinding& out) {
    std::stringstream ss(combo);
    std::string tok;
    uint32_t mods = 0;
    std::string key_tok;

    while (std::getline(ss, tok, '+')) {
        std::string t = lower_copy(trim_copy(tok));
        if (t.empty()) continue;
        if (t == "ctrl" || t == "control") {
            mods |= MOD_CTRL;
        } else if (t == "shift") {
            mods |= MOD_SHIFT;
        } else if (t == "alt" || t == "meta" || t == "mod1") {
            mods |= MOD_ALT;
        } else if (t == "super" || t == "win" || t == "logo" || t == "mod4") {
            mods |= MOD_LOGO;
        } else {
            key_tok = t;
        }
    }

    if (key_tok.empty()) return false;

    out = ShortcutBinding{};
    out.action = action;
    out.modifiers = mods;

    if (key_tok.size() == 1 && key_tok[0] >= 'a' && key_tok[0] <= 'z') {
        static const std::unordered_map<char, uint32_t> kAlphaEvdev = {
            {'q', 16}, {'w', 17}, {'e', 18}, {'r', 19}, {'t', 20}, {'y', 21}, {'u', 22}, {'i', 23},
            {'o', 24}, {'p', 25}, {'a', 30}, {'s', 31}, {'d', 32}, {'f', 33}, {'g', 34}, {'h', 35},
            {'j', 36}, {'k', 37}, {'l', 38}, {'z', 44}, {'x', 45}, {'c', 46}, {'v', 47}, {'b', 48},
            {'n', 49}, {'m', 50}
        };
        auto it = kAlphaEvdev.find(key_tok[0]);
        if (it != kAlphaEvdev.end()) out.keycode = it->second;
        out.keysym = static_cast<uint32_t>(key_tok[0]);
        out.alt_keysym = static_cast<uint32_t>(std::toupper(static_cast<unsigned char>(key_tok[0])));
        return true;
    }

    if (key_tok.size() == 1 && key_tok[0] >= '0' && key_tok[0] <= '9') {
        static constexpr uint32_t kShiftDigitSyms[10] = {
            ')', '!', '@', '#', '$', '%', '^', '&', '*', '('
        };
        out.keycode = (key_tok[0] == '0') ? 11u : static_cast<uint32_t>(KEY_1 + static_cast<uint32_t>(key_tok[0] - '1'));
        // indices validated 0..9 below
        out.keysym = static_cast<uint32_t>(key_tok[0]);
        out.alt_keysym = kShiftDigitSyms[static_cast<size_t>(key_tok[0] - '0')];
        return true;
    }

    if (key_tok.size() >= 2 && key_tok[0] == 'f' && key_tok.size() <= 3 &&
        std::isdigit(static_cast<unsigned char>(key_tok[1]))) {
        try {
            int fn = std::stoi(key_tok.substr(1));
            if (fn >= 1 && fn <= 12) {
                if (fn <= 10) out.keycode = static_cast<uint32_t>(KEY_F1 + static_cast<uint32_t>(fn - 1));
                else if (fn == 11) out.keycode = KEY_F11;
                else out.keycode = KEY_F12;
                out.keysym = static_cast<uint32_t>(0xffbe + (fn - 1));
                return true;
            }
        } catch (...) {}
    }

    if (key_tok == "space") { out.keycode = KEY_SPACE; out.keysym = SYM_space; return true; }
    if (key_tok == "return" || key_tok == "enter") { out.keycode = KEY_RETURN; out.keysym = SYM_Return; return true; }
    if (key_tok == "tab") { out.keycode = KEY_TAB; out.keysym = SYM_Tab; out.alt_keysym = SYM_ISO_Left_Tab; return true; }
    if (key_tok == "escape" || key_tok == "esc") { out.keycode = KEY_ESCAPE; out.keysym = SYM_Escape; return true; }
    if (key_tok == "backspace") { out.keycode = KEY_BACKSPACE; out.keysym = SYM_BackSpace; return true; }
    if (key_tok == "delete" || key_tok == "del") { out.keycode = KEY_DELETE; out.keysym = SYM_Delete; return true; }
    if (key_tok == "insert" || key_tok == "ins") { out.keycode = 110u; out.keysym = 0xff63u; return true; }
    if (key_tok == "home") { out.keycode = 102u; out.keysym = 0xff50u; return true; }
    if (key_tok == "end") { out.keycode = 107u; out.keysym = 0xff57u; return true; }
    if (key_tok == "pageup" || key_tok == "prior") { out.keycode = 104u; out.keysym = 0xff55u; return true; }
    if (key_tok == "pagedown" || key_tok == "next") { out.keycode = 109u; out.keysym = 0xff56u; return true; }
    if (key_tok == "left") { out.keycode = KEY_LEFT; out.keysym = SYM_Left; return true; }
    if (key_tok == "right") { out.keycode = KEY_RIGHT; out.keysym = SYM_Right; return true; }
    if (key_tok == "up") { out.keycode = KEY_UP; out.keysym = SYM_Up; return true; }
    if (key_tok == "down") { out.keycode = KEY_DOWN; out.keysym = SYM_Down; return true; }
    if (key_tok == "print" || key_tok == "printscreen" || key_tok == "sysrq") {
        out.keycode = KEY_SYSRQ;
        out.keysym = SYM_Print;
        return true;
    }
    if (key_tok == "minus" || key_tok == "-") { out.keycode = KEY_MINUS; out.keysym = '-'; out.alt_keysym = '_'; return true; }
    if (key_tok == "underscore" || key_tok == "_") { out.modifiers |= MOD_SHIFT; out.keycode = KEY_MINUS; out.keysym = '-'; out.alt_keysym = '_'; return true; }
    if (key_tok == "equal" || key_tok == "=") { out.keycode = KEY_EQUAL; out.keysym = '='; out.alt_keysym = '+'; return true; }
    if (key_tok == "plus" || key_tok == "+") { out.modifiers |= MOD_SHIFT; out.keycode = KEY_EQUAL; out.keysym = '='; out.alt_keysym = '+'; return true; }
    if (key_tok.size() == 1) {
        static constexpr const char* kShiftSyms = ")!@#$%^&*(";
        for (uint32_t d = 0; d < 10; ++d) {
            if (key_tok[0] == kShiftSyms[d]) {
                out.modifiers |= MOD_SHIFT;
                out.keycode = (d == 0) ? 11u : static_cast<uint32_t>(KEY_1 + (d - 1));
                out.keysym = static_cast<uint32_t>('0' + d);
                out.alt_keysym = static_cast<uint32_t>(kShiftSyms[d]);
                return true;
            }
        }
    }

    return false;
}

} // namespace

ShortcutEngine::ShortcutEngine() {
    reset_defaults();
}

ShortcutEngine& ShortcutEngine::instance() noexcept {
    static ShortcutEngine s_instance;
    return s_instance;
}

void ShortcutEngine::set_shortcut_callback(ShortcutCallback cb) {
    m_callback = std::move(cb);
}

void ShortcutEngine::set_inhibited(bool inhibited) noexcept {
    if (m_inhibited != inhibited) {
        m_inhibited = inhibited;
        log::info("ShortcutEngine: global shortcut interception {}", inhibited ? "PAUSED (recording)" : "ACTIVE");
    }
}

void ShortcutEngine::reset_defaults() {
    m_bindings.clear();
    auto add = [&](const std::string& action, uint32_t mods, uint32_t kc, uint32_t ks, uint32_t alt_ks = 0, bool allow_shift = false) {
        ShortcutBinding b;
        b.action = action;
        b.modifiers = mods;
        b.keycode = kc;
        b.keysym = ks;
        b.alt_keysym = alt_ks;
        b.allow_shift = allow_shift;
        m_bindings.push_back(std::move(b));
    };

    // Launcher: Alt+Space primary (avoids browser/editor Ctrl+K & IDE Ctrl+Space conflicts)
    add("launcher_toggle", MOD_ALT, KEY_SPACE, SYM_space);

    // Session & Window Management
    add("lock_screen", MOD_LOGO, KEY_L, 'l', 'L');
    add("snap_left", MOD_LOGO, KEY_LEFT, SYM_Left);
    add("snap_right", MOD_LOGO, KEY_RIGHT, SYM_Right);
    add("maximize", MOD_LOGO, KEY_UP, SYM_Up);
    add("restore", MOD_LOGO, KEY_DOWN, SYM_Down);
    add("fullscreen", MOD_LOGO, KEY_F, 'f', 'F');
    add("close_window", MOD_ALT, KEY_F4, SYM_F4);
    add("close_window", MOD_LOGO, KEY_Q, 'q', 'Q');

    // App Launchers
    add("open_terminal", MOD_LOGO, KEY_RETURN, SYM_Return);
    add("open_files", MOD_LOGO, KEY_E, 'e', 'E');
    add("clipboard_history", MOD_LOGO, KEY_V, 'v', 'V');

    // Switchers & Spaces
    add("alttab_prev", MOD_ALT | MOD_SHIFT, KEY_TAB, SYM_Tab, SYM_ISO_Left_Tab);
    add("alttab_prev", MOD_ALT | MOD_CTRL, KEY_TAB, SYM_Tab, SYM_ISO_Left_Tab);
    add("alttab_next", MOD_ALT, KEY_TAB, SYM_Tab);
    add("workspace_overview_toggle", MOD_LOGO, KEY_TAB, SYM_Tab);

    // Screenshots
    add("screenshot_area", MOD_SHIFT, KEY_SYSRQ, SYM_Print);
    add("screenshot_full", 0u, KEY_SYSRQ, SYM_Print);
    add("screenshot_full", MOD_LOGO | MOD_SHIFT, KEY_3, SYM_3, SYM_numbersign);
    add("screenshot_area", MOD_LOGO | MOD_SHIFT, KEY_4, SYM_4, SYM_dollar);

    // Workspaces 1–9 & linear desktop stepping (Win+Ctrl+Left/Right)
    add("workspace_prev", MOD_LOGO | MOD_CTRL, KEY_LEFT, SYM_Left);
    add("workspace_next", MOD_LOGO | MOD_CTRL, KEY_RIGHT, SYM_Right);
    for (uint32_t i = 0; i < 9; ++i) {
        add("workspace_switch_" + std::to_string(i + 1),
            MOD_LOGO, KEY_1 + i, static_cast<uint32_t>('1' + i));
    }
}

bool ShortcutEngine::load_from_toml(const std::string& custom_path) {
    reset_defaults();

    std::vector<std::filesystem::path> candidates;
    if (!custom_path.empty()) {
        candidates.emplace_back(custom_path);
    } else {
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
            candidates.emplace_back(std::filesystem::path(xdg) / "tinexus" / "shortcuts.toml");
        }
        if (const char* home = std::getenv("HOME"); home && *home) {
            candidates.emplace_back(std::filesystem::path(home) / ".config" / "tinexus" / "shortcuts.toml");
        }
        candidates.emplace_back("/etc/tinexus/defaults/shortcuts.toml");
    }

    std::filesystem::path chosen;
    std::error_code ec;
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p, ec)) {
            chosen = p;
            break;
        }
    }
    if (chosen.empty()) {
        return false;
    }

    std::ifstream in(chosen);
    if (!in.is_open()) {
        return false;
    }

    std::string line;
    size_t loaded_overrides = 0;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        line = trim_copy(line);
        if (line.empty() || line.front() == '[') continue;

        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string action = trim_copy(line.substr(0, eq));
        std::string raw_val = trim_copy(line.substr(eq + 1));
        if (raw_val.size() >= 2 &&
            ((raw_val.front() == '"' && raw_val.back() == '"') ||
             (raw_val.front() == '\'' && raw_val.back() == '\''))) {
            raw_val = raw_val.substr(1, raw_val.size() - 2);
        }
        if (action.empty() || raw_val.empty()) continue;

        std::vector<ShortcutBinding> parsed;
        std::stringstream ss(raw_val);
        std::string part;
        while (std::getline(ss, part, ',')) {
            ShortcutBinding b;
            if (parse_combo_string(part, action, b)) {
                parsed.push_back(std::move(b));
            }
        }
        if (parsed.empty()) continue;

        m_bindings.erase(
            std::remove_if(m_bindings.begin(), m_bindings.end(), [&](const ShortcutBinding& existing) {
                return existing.action == action;
            }),
            m_bindings.end());
        m_bindings.insert(m_bindings.begin(), parsed.begin(), parsed.end());
        ++loaded_overrides;
    }

    log::info("ShortcutEngine: loaded {} shortcut override(s) from '{}'", loaded_overrides, chosen.string());
    return loaded_overrides > 0;
}

bool ShortcutEngine::process_key_event(uint32_t modifiers, uint32_t keycode, bool is_pressed,
                                       uint32_t keysym, bool hardware_only) {
    if (!is_pressed || !m_callback) return false;

    // Hardware media & brightness keys are always handled
    if (keycode == KEY_VOLUMEUP || keysym == SYM_AudioRaiseVol) {
        log::info("ShortcutEngine: volume_up (keycode={}, keysym=0x{:x})", keycode, keysym);
        m_callback("volume_up");
        return true;
    }
    if (keycode == KEY_VOLUMEDOWN || keysym == SYM_AudioLowerVol) {
        log::info("ShortcutEngine: volume_down (keycode={}, keysym=0x{:x})", keycode, keysym);
        m_callback("volume_down");
        return true;
    }
    if (keycode == KEY_MUTE || keysym == SYM_AudioMute) {
        log::info("ShortcutEngine: volume_mute (keycode={}, keysym=0x{:x})", keycode, keysym);
        m_callback("volume_mute");
        return true;
    }
    if (keycode == KEY_BRIGHTNESSUP || keysym == SYM_MonBrightUp) {
        log::info("ShortcutEngine: brightness_up (keycode={}, keysym=0x{:x})", keycode, keysym);
        m_callback("brightness_up");
        return true;
    }
    if (keycode == KEY_BRIGHTNESSDOWN || keysym == SYM_MonBrightDown) {
        log::info("ShortcutEngine: brightness_down (keycode={}, keysym=0x{:x})", keycode, keysym);
        m_callback("brightness_down");
        return true;
    }

    if (hardware_only || m_inhibited) {
        return false;
    }

    constexpr uint32_t kTrackedMods = MOD_SHIFT | MOD_CTRL | MOD_ALT | MOD_LOGO;
    const uint32_t clean_mods = modifiers & kTrackedMods;

    for (const auto& b : m_bindings) {
        const uint32_t effective_mods = b.allow_shift ? (clean_mods & ~MOD_SHIFT) : clean_mods;
        if (effective_mods != b.modifiers) continue;

        const bool key_matches =
            (b.keycode != 0 && keycode == b.keycode) ||
            (b.keysym != 0 && keysym == b.keysym) ||
            (b.alt_keysym != 0 && keysym == b.alt_keysym);

        if (key_matches) {
            log::info("ShortcutEngine: {} (keycode={}, keysym=0x{:x}, mods={})",
                      b.action, keycode, keysym, clean_mods);
            m_callback(b.action);
            return true;
        }
    }

    return false;
}

} // namespace tinexus::comp
