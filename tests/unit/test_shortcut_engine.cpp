// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
#include "comp/input/shortcut_engine.hpp"

namespace {

constexpr uint32_t kModAlt  = (1u << 3);
constexpr uint32_t kModLogo = (1u << 6);

constexpr uint32_t kKeySpace      = 57;
constexpr uint32_t kKeyReturn     = 28;
constexpr uint32_t kKeyF4         = 62;
constexpr uint32_t kKeyVolumeUp   = 115;
constexpr uint32_t kKeyBrightDown = 232;

constexpr uint32_t kSymSpace = 0x0020;
constexpr uint32_t kSymRet   = 0xff0d;
constexpr uint32_t kSymF4    = 0xffc1;

void test_greeter_blocks_desktop_shortcuts_allows_hardware() {
    auto& engine = tinexus::comp::ShortcutEngine::instance();
    engine.reset_defaults();
    engine.set_inhibited(false);

    std::vector<std::string> triggered;
    engine.set_shortcut_callback([&triggered](const std::string& action) {
        triggered.push_back(action);
    });

    // Normal desktop session: Alt+Space toggles launcher
    assert(engine.process_key_event(kModAlt, kKeySpace, true, kSymSpace, false));
    assert(triggered.size() == 1 && triggered.back() == "launcher_toggle");

    // Greeter / hardware_only=true: desktop & launcher shortcuts must be suppressed
    assert(!engine.process_key_event(kModAlt, kKeySpace, true, kSymSpace, true));
    assert(!engine.process_key_event(kModLogo, kKeyReturn, true, kSymRet, true));
    assert(!engine.process_key_event(kModAlt, kKeyF4, true, kSymF4, true));
    assert(triggered.size() == 1);

    // Hardware media/brightness keys still work in greeter mode
    assert(engine.process_key_event(0u, kKeyVolumeUp, true, 0u, true));
    assert(engine.process_key_event(0u, kKeyBrightDown, true, 0u, true));
    assert(triggered.size() == 3);
    assert(triggered[1] == "volume_up");
    assert(triggered[2] == "brightness_down");

    engine.set_shortcut_callback(nullptr);
    std::cout << "[PASS] test_greeter_blocks_desktop_shortcuts_allows_hardware\n";
}

} // namespace

int main() {
    test_greeter_blocks_desktop_shortcuts_allows_hardware();
    return 0;
}
