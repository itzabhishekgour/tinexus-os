// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_SHORTCUT_ENGINE_HPP
#define TINEXUS_COMP_SHORTCUT_ENGINE_HPP

#include <string>
#include <vector>
#include <functional>
#include <cstdint>

namespace tinexus::comp {

struct ShortcutBinding {
    std::string action;
    uint32_t modifiers{0};
    uint32_t keycode{0};
    uint32_t keysym{0};
    uint32_t alt_keysym{0};
    bool allow_shift{false};
};

class ShortcutEngine {
public:
    static ShortcutEngine& instance() noexcept;

    ShortcutEngine();
    ~ShortcutEngine() = default;

    using ShortcutCallback = std::function<void(const std::string& shortcut_name)>;

    void set_shortcut_callback(ShortcutCallback cb);
    void set_inhibited(bool inhibited) noexcept;
    [[nodiscard]] bool is_inhibited() const noexcept { return m_inhibited; }

    void reset_defaults();
    bool load_from_toml(const std::string& custom_path = "");
    bool process_key_event(uint32_t modifiers, uint32_t keycode, bool is_pressed,
                           uint32_t keysym = 0, bool hardware_only = false);

private:
    ShortcutCallback m_callback{nullptr};
    std::vector<ShortcutBinding> m_bindings;
    bool m_inhibited{false};
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_SHORTCUT_ENGINE_HPP
