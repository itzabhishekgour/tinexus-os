// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::handle_new_input(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_input_listener);
        auto* device = static_cast<struct wlr_input_device*>(data);

        log::info("[Input] New input device detected: '{}' (type={})", device->name, static_cast<int>(device->type));

        switch (device->type) {
            case WLR_INPUT_DEVICE_KEYBOARD:
                log::info("[Input] Detected Keyboard: {}", device->name);
                self->setup_keyboard(device);
                break;
            case WLR_INPUT_DEVICE_POINTER:
                log::info("[Input] Detected Pointer: {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TABLET:
                log::info("[Input] Detected Tablet (Pointer): {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TOUCH:
                log::info("[Input] Detected Touchscreen: {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TABLET_PAD:
                log::info("[Input] Detected Tablet Pad: {}", device->name);
                break;
            case WLR_INPUT_DEVICE_SWITCH:
                log::info("[Input] Detected Switch: {}", device->name);
                self->setup_switch(device);
                break;
            default:
                log::info("[Input] Detected Unknown Device: {}", device->name);
                wlr_cursor_attach_input_device(self->m_cursor, device);
                break;
        }

        uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
        if (!self->m_keyboards.empty()) {
            caps |= WL_SEAT_CAPABILITY_KEYBOARD;
        }
        wlr_seat_set_capabilities(self->m_seat, caps);
    }

void WlrootsBackend::init_lock_key_startup_state() noexcept {
        if (m_num_lock_startup_initialized) return;
        m_num_lock_startup_initialized = true;
        m_num_lock_policy = tinexus::common::lockkeys::load_num_lock_policy_from_settings();

        // Check saved per-user state first, then read-only kernel sysfs LED for greeter -> session continuity.
        std::optional<bool> last_state = tinexus::common::lockkeys::load_last_num_lock_state();
        if (!last_state.has_value() && !m_greeter_mode) {
            last_state = tinexus::common::lockkeys::read_sysfs_num_lock_led();
        } else if (m_num_lock_policy == tinexus::common::lockkeys::NumLockStartupPolicy::Last && !m_greeter_mode) {
            if (auto sysfs_led = tinexus::common::lockkeys::read_sysfs_num_lock_led(); sysfs_led.has_value()) {
                last_state = sysfs_led;
            }
        }
        m_num_locked = tinexus::common::lockkeys::resolve_startup_num_lock(
            m_num_lock_policy, last_state.has_value(), last_state.value_or(true));
        log::info("[Input] Lock-key startup: policy={} has_last={} resolved_num_lock={}",
                  tinexus::common::lockkeys::num_lock_startup_policy_to_string(m_num_lock_policy),
                  last_state.has_value(), m_num_locked);
    }

std::pair<bool, bool> WlrootsBackend::probe_device_numpad(struct wlr_input_device* device) noexcept {
        // Returns {known, has_numpad}. If libinput query is unavailable, return {false, true}
        // so the "Num Lock is off" warning is shown conservatively rather than wrongly suppressed.
        if (!device || !wlr_input_device_is_libinput(device)) {
            return {false, true};
        }
        struct libinput_device* ldev = wlr_libinput_get_device_handle(device);
        if (!ldev || !libinput_device_has_capability(ldev, LIBINPUT_DEVICE_CAP_KEYBOARD)) {
            return {false, true};
        }
        static constexpr uint32_t kNumpadKeys[] = {
            KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5,
            KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9, KEY_KP0
        };
        for (uint32_t code : kNumpadKeys) {
            if (libinput_device_keyboard_has_key(ldev, code)) {
                return {true, true};
            }
        }
        return {true, false};
    }

void WlrootsBackend::recompute_has_numpad() noexcept {
        if (m_keyboards.empty()) {
            m_has_numpad = true;
            return;
        }
        bool any_unsure = false;
        bool any_numpad = false;
        for (const auto& kw : m_keyboards) {
            if (!kw) continue;
            if (!kw->numpad_known) any_unsure = true;
            if (kw->has_numpad) any_numpad = true;
        }
        m_has_numpad = (any_unsure || any_numpad);
    }

void WlrootsBackend::read_keyboard_lock_mods(struct wlr_keyboard* kb,
                                 bool& out_caps, bool& out_num, bool& out_scroll) const noexcept {
        out_caps = m_caps_locked;
        out_num = m_num_locked;
        out_scroll = m_scroll_locked;
        if (!kb) return;
        if (kb->xkb_state && kb->keymap) {
            const xkb_mod_index_t caps_idx = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CAPS);
            const xkb_mod_index_t num_idx  = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_NUM);
            if (caps_idx != XKB_MOD_INVALID) {
                out_caps = xkb_state_mod_index_is_active(kb->xkb_state, caps_idx, XKB_STATE_MODS_LOCKED) > 0;
            }
            if (num_idx != XKB_MOD_INVALID) {
                out_num = xkb_state_mod_index_is_active(kb->xkb_state, num_idx, XKB_STATE_MODS_LOCKED) > 0;
            }
        } else {
            out_caps = (kb->modifiers.locked & WLR_MODIFIER_CAPS) != 0;
            out_num  = (kb->modifiers.locked & WLR_MODIFIER_MOD2) != 0;
        }
    }

void WlrootsBackend::apply_lock_state_to_keyboard(struct wlr_keyboard* kb, bool notify_seat) noexcept {
        if (!kb) return;
        m_syncing_lock_mods = true;
        uint32_t locked = kb->modifiers.locked;
        uint32_t leds = 0;

        if (kb->keymap && kb->xkb_state) {
            const xkb_mod_index_t caps_idx = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CAPS);
            const xkb_mod_index_t num_idx  = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_NUM);
            if (caps_idx != XKB_MOD_INVALID && caps_idx < 32) {
                const uint32_t mask = (1u << caps_idx);
                if (m_caps_locked) locked |= mask; else locked &= ~mask;
            }
            if (num_idx != XKB_MOD_INVALID && num_idx < 32) {
                const uint32_t mask = (1u << num_idx);
                if (m_num_locked) locked |= mask; else locked &= ~mask;
            }
            xkb_state_update_mask(kb->xkb_state,
                                  kb->modifiers.depressed,
                                  kb->modifiers.latched,
                                  locked,
                                  0, 0,
                                  kb->modifiers.group);
            kb->modifiers.locked = locked;

            const xkb_led_index_t caps_led = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_CAPS);
            const xkb_led_index_t num_led  = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_NUM);
            const xkb_led_index_t scr_led  = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_SCROLL);
            if (caps_led != XKB_LED_INVALID && m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (num_led  != XKB_LED_INVALID && m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (scr_led  != XKB_LED_INVALID && m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
        } else {
            if (m_caps_locked) locked |= WLR_MODIFIER_CAPS; else locked &= ~WLR_MODIFIER_CAPS;
            if (m_num_locked)  locked |= WLR_MODIFIER_MOD2; else locked &= ~WLR_MODIFIER_MOD2;
            kb->modifiers.locked = locked;
            if (m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
        }

        wlr_keyboard_led_update(kb, leds);
        if (notify_seat && m_seat) {
            wlr_seat_set_keyboard(m_seat, kb);
            wlr_seat_keyboard_notify_modifiers(m_seat, &kb->modifiers);
        }
        m_syncing_lock_mods = false;
    }

void WlrootsBackend::sync_all_keyboards_lock_state(struct wlr_keyboard* exclude_kb) noexcept {
        if (m_syncing_lock_mods) return;
        for (const auto& kw : m_keyboards) {
            if (!kw || !kw->keyboard || kw->keyboard == exclude_kb) continue;
            apply_lock_state_to_keyboard(kw->keyboard, false);
        }
        if (m_baseline_keyboard && m_baseline_keyboard != exclude_kb) {
            apply_lock_state_to_keyboard(m_baseline_keyboard, false);
        }
    }

void WlrootsBackend::broadcast_lock_key_state() noexcept {
        const std::string runtime_dir = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!runtime_dir.empty()) {
            // RuntimePaths::get_runtime_dir() already includes the "/tinexus" subdirectory.
            const std::filesystem::path json_path =
                std::filesystem::path(runtime_dir) / "lock-keys.json";
            tinexus::common::lockkeys::write_runtime_lock_keys_json_atomic(
                json_path, m_caps_locked, m_num_locked, m_has_numpad);
        }
        const std::string line = tinexus::common::lockkeys::format_lock_ctl_keys_line(
            m_caps_locked, m_num_locked, m_has_numpad);
        for (const auto& conn : m_lock_ctl_clients) {
            if (conn && conn->subscribed_keys && conn->fd >= 0) {
                send_lock_ctl_reply(conn->fd, line);
            }
        }
    }

void WlrootsBackend::setup_keyboard(struct wlr_input_device* device) {
        if (!device) return;
        auto* keyboard = wlr_keyboard_from_input_device(device);
        if (!keyboard) return;
        init_lock_key_startup_state();

        auto wrapper = std::make_unique<KeyboardWrapper>();
        wrapper->keyboard = keyboard;
        wrapper->backend = this;
        const auto [np_known, np_has] = probe_device_numpad(device);
        wrapper->numpad_known = np_known;
        wrapper->has_numpad = np_has;

        struct xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        if (context) {
            struct xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
            if (keymap) {
                wlr_keyboard_set_keymap(keyboard, keymap);
                xkb_keymap_unref(keymap);
            } else {
                log::warn("[Input] Failed to compile XKB keymap for keyboard '{}'",
                          device->name ? device->name : "unknown");
            }
            xkb_context_unref(context);
        } else {
            log::warn("[Input] Failed to create XKB context for keyboard '{}'",
                      device->name ? device->name : "unknown");
        }
        wlr_keyboard_set_repeat_info(keyboard, 25, 600);

        wrapper->modifiers.notify = handle_keyboard_modifiers;
        wl_signal_add(&keyboard->events.modifiers, &wrapper->modifiers);

        wrapper->key.notify = handle_keyboard_key;
        wl_signal_add(&keyboard->events.key, &wrapper->key);

        wrapper->destroy.notify = handle_keyboard_destroy;
        wl_signal_add(&device->events.destroy, &wrapper->destroy);

        wlr_seat_set_keyboard(m_seat, keyboard);
        m_keyboards.push_back(std::move(wrapper));
        recompute_has_numpad();

        // Apply canonical lock state & LEDs without losing state on hotplug / reconnect.
        apply_lock_state_to_keyboard(keyboard, true);
        broadcast_lock_key_state();

        // Immediately re-assert keyboard focus to the active surface (e.g. lockscreen or active window)
        FocusManager::instance().reassert_keyboard_focus();
    }

void WlrootsBackend::handle_keyboard_modifiers(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, modifiers);
        if (!wrapper || !wrapper->backend) return;
        WlrootsBackend* self = wrapper->backend;
        if (!self->m_syncing_lock_mods) {
            bool caps = self->m_caps_locked;
            bool num = self->m_num_locked;
            bool scroll = self->m_scroll_locked;
            self->read_keyboard_lock_mods(wrapper->keyboard, caps, num, scroll);
            const bool caps_changed = (caps != self->m_caps_locked);
            const bool num_changed  = (num  != self->m_num_locked);
            self->m_caps_locked = caps;
            self->m_num_locked  = num;
            self->m_scroll_locked = scroll;

            // Update LEDs on the active keyboard too so hardware LEDs always match XKB state.
            uint32_t leds = 0;
            if (self->m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (self->m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (self->m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
            wlr_keyboard_led_update(wrapper->keyboard, leds);

            if (caps_changed || num_changed) {
                if (num_changed) {
                    tinexus::common::lockkeys::save_last_num_lock_state_atomic(self->m_num_locked);
                }
                self->sync_all_keyboards_lock_state(wrapper->keyboard);
                self->broadcast_lock_key_state();
            }
        }
        SeatManager::instance().notify_keyboard_modifiers(wrapper->keyboard);
    }

void WlrootsBackend::handle_keyboard_key(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, key);
        auto* event = static_cast<struct wlr_keyboard_key_event*>(data);
        if (wrapper && wrapper->backend) {
            wrapper->backend->note_user_activity();
        }

        // XKB keycode = evdev keycode + 8
        uint32_t keycode = event->keycode + 8;
        bool is_pressed = (event->state == WL_KEYBOARD_KEY_STATE_PRESSED);

        // Resolve XKB keysym for diagnostics and shortcut detection
        xkb_keysym_t primary_sym = XKB_KEY_NoSymbol;
        if (wrapper->keyboard->xkb_state) {
            const xkb_keysym_t* syms;
            int nsyms = xkb_state_key_get_syms(
                wrapper->keyboard->xkb_state, keycode, &syms);
            if (nsyms > 0) {
                primary_sym = syms[0];
                log::debug("[Keyboard] Key sym={} state={}",
                           primary_sym, static_cast<uint32_t>(event->state));
            }
        } else {
            log::warn("[Keyboard] xkb_state is NULL! Cannot resolve keycode {}", keycode);
        }

        // VT switching (Ctrl+Alt+F1..F12): must work regardless of lock state
        if (is_pressed &&
            primary_sym >= XKB_KEY_XF86Switch_VT_1 &&
            primary_sym <= XKB_KEY_XF86Switch_VT_12) {
            unsigned int vt = static_cast<unsigned int>(primary_sym - XKB_KEY_XF86Switch_VT_1 + 1);
            if (wrapper->backend && wrapper->backend->m_wlr_session) {
                log::info("[Keyboard] Switching to VT {}", vt);
                wlr_session_change_vt(wrapper->backend->m_wlr_session, vt);
            }
            return;
        }

        // Commit Alt+Tab MRU choice once Alt modifier key is released
        const bool is_alt_release = !is_pressed && (
            event->keycode == 56 || event->keycode == 100 ||
            primary_sym == XKB_KEY_Alt_L || primary_sym == XKB_KEY_Alt_R ||
            primary_sym == XKB_KEY_Meta_L || primary_sym == XKB_KEY_Meta_R);
        if (is_alt_release && !wrapper->backend->m_alttab_snapshot.empty()) {
            const uint8_t commit_idx = static_cast<uint8_t>(std::min<size_t>(
                wrapper->backend->m_alttab_index,
                std::min<size_t>(wrapper->backend->m_alttab_snapshot.size(),
                                 tinexus::ipcd::protocol::kMaxAltTabEntries) - 1));
            wrapper->backend->select_alttab_index(commit_idx, true);
        }

        // Interactive Alt+Tab HUD navigation with Left/Right/Up/Down arrows, Enter, and Escape
        if (!wrapper->backend->m_is_locked && !wrapper->backend->m_greeter_mode &&
            !wrapper->backend->m_alttab_snapshot.empty() && is_pressed) {
            if (primary_sym == XKB_KEY_Right || primary_sym == XKB_KEY_Down ||
                event->keycode == 106 /* KEY_RIGHT */ || event->keycode == 108 /* KEY_DOWN */) {
                wrapper->backend->cycle_focus(false);
                return;
            }
            if (primary_sym == XKB_KEY_Left || primary_sym == XKB_KEY_Up ||
                event->keycode == 105 /* KEY_LEFT */ || event->keycode == 103 /* KEY_UP */) {
                wrapper->backend->cycle_focus(true);
                return;
            }
            if (primary_sym == XKB_KEY_Return || primary_sym == XKB_KEY_KP_Enter ||
                event->keycode == 28 /* KEY_ENTER */) {
                const uint8_t commit_idx = static_cast<uint8_t>(std::min<size_t>(
                    wrapper->backend->m_alttab_index,
                    std::min<size_t>(wrapper->backend->m_alttab_snapshot.size(),
                                     tinexus::ipcd::protocol::kMaxAltTabEntries) - 1));
                wrapper->backend->select_alttab_index(commit_idx, true);
                return;
            }
            if (primary_sym == XKB_KEY_Escape || event->keycode == 1 /* KEY_ESC */) {
                wrapper->backend->cancel_pending_close();
                wrapper->backend->m_thumb_slow_mode = false;
                wrapper->backend->m_alttab_snapshot.clear();
                wrapper->backend->m_alttab_index = 0;
                wrapper->backend->m_alttab_total_eligible = 0;
                wrapper->backend->broadcast_alttab_state(false);
                return;
            }
        }

        // ── Global shortcut interception (Alt+Space → launcher, single Super tap → AppGridOverview) ──
        // SECURITY: when locked, ALL shortcuts are suppressed — keys go to lock client only.
        // In greeter mode (SDDM xdg-shell login), block all desktop/session shortcuts while
        // preserving hardware volume/brightness keys and typing into the greeter password box.
        if (!wrapper->backend->m_is_locked) {
            uint32_t wlr_mods = wlr_keyboard_get_modifiers(wrapper->keyboard);
            const uint32_t non_super_mods =
                wlr_mods & (WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
            const bool is_super_key =
                (primary_sym == XKB_KEY_Super_L || primary_sym == XKB_KEY_Super_R ||
                 primary_sym == XKB_KEY_Meta_L  || primary_sym == XKB_KEY_Meta_R  ||
                 event->keycode == 125 /* KEY_LEFTMETA */ || event->keycode == 126 /* KEY_RIGHTMETA */);

            if (wrapper->backend->m_greeter_mode) {
                wrapper->backend->m_super_tap_candidate = false;
            } else if (is_pressed) {
                if (is_super_key) {
                    if (non_super_mods == 0) {
                        wrapper->backend->m_super_tap_candidate = true;
                    }
                } else {
                    // Any non-Super key press cancels single-Super tap (e.g. Super+V, Super+1, Super+Tab)
                    wrapper->backend->m_super_tap_candidate = false;
                }
            } else if (is_super_key) {
                const bool fire_app_grid = wrapper->backend->m_super_tap_candidate;
                wrapper->backend->m_super_tap_candidate = false;
                if (fire_app_grid && !ShortcutEngine::instance().is_inhibited() && TinexusServer::instance()) {
                    log::info("[Keyboard] Single Super key tap — toggling AppGridOverview");
                    TinexusServer::instance()->notify_app_grid_requested();
                }
            }

            if (ShortcutEngine::instance().process_key_event(
                    wlr_mods, event->keycode, is_pressed, primary_sym, wrapper->backend->m_greeter_mode)) {
                wrapper->backend->m_super_tap_candidate = false;
                log::info("[Keyboard] Global shortcut intercepted — swallowing key event.");
                return;
            }
        } else {
            wrapper->backend->m_super_tap_candidate = false;
            // Lock mode safety: ensure focus is strictly on lock surface, or cleared if none
            if (wrapper->backend->m_lock_surface == nullptr) {
                if (FocusManager::instance().keyboard_focus() != nullptr) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                }
                return;
            }
            if (FocusManager::instance().keyboard_focus() != wrapper->backend->m_lock_surface) {
                log::warn("[Keyboard] Session locked but keyboard focus lost! Re-asserting lock surface focus.");
                FocusManager::instance().set_keyboard_focus(wrapper->backend->m_lock_surface);
            }
        }

        // Forward normal key to focused client via seat
        SeatManager::instance().notify_keyboard_key(
            wrapper->keyboard,
            event->time_msec,
            event->keycode,
            static_cast<uint32_t>(event->state));
    }

void WlrootsBackend::setup_pointer(struct wlr_input_device* device) {
        auto wrapper = std::make_unique<PointerWrapper>();
        wrapper->device = device;
        wrapper->backend = this;

        wrapper->destroy.notify = handle_pointer_destroy;
        wl_signal_add(&device->events.destroy, &wrapper->destroy);

        wlr_cursor_attach_input_device(m_cursor, device);
        configure_pointer_device(device);
        m_pointers.push_back(std::move(wrapper));
    }

void WlrootsBackend::handle_pointer_destroy(struct wl_listener* listener, void* data) {
        PointerWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        if (!wrapper) return;
        WlrootsBackend* self = wrapper->backend;

        const char* dev_name = (wrapper->device && wrapper->device->name) ? wrapper->device->name : "unknown";
        log::info("[Input] Pointer device destroyed: '{}'", dev_name);
        if (self && self->m_cursor && wrapper->device) {
            wlr_cursor_detach_input_device(self->m_cursor, wrapper->device);
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (self) {
            for (auto it = self->m_pointers.begin(); it != self->m_pointers.end(); ++it) {
                if (it->get() == wrapper) {
                    self->m_pointers.erase(it);
                    break;
                }
            }
        }
    }

void WlrootsBackend::handle_keyboard_destroy(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        if (!wrapper) return;
        WlrootsBackend* self = wrapper->backend;

        if (wrapper->modifiers.link.next) {
            wl_list_remove(&wrapper->modifiers.link);
            wrapper->modifiers.link.next = nullptr;
        }
        if (wrapper->key.link.next) {
            wl_list_remove(&wrapper->key.link);
            wrapper->key.link.next = nullptr;
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (self) {
            for (auto it = self->m_keyboards.begin(); it != self->m_keyboards.end(); ++it) {
                if (it->get() == wrapper) {
                    self->m_keyboards.erase(it);
                    break;
                }
            }
            self->recompute_has_numpad();
            if (self->m_seat) {
                if (!self->m_keyboards.empty() && self->m_keyboards.back() && self->m_keyboards.back()->keyboard) {
                    self->apply_lock_state_to_keyboard(self->m_keyboards.back()->keyboard, true);
                } else if (self->m_baseline_keyboard) {
                    self->apply_lock_state_to_keyboard(self->m_baseline_keyboard, true);
                }
            }
            self->broadcast_lock_key_state();
        }
    }

void WlrootsBackend::handle_cursor_motion(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_motion_listener);
        auto* event = static_cast<struct wlr_pointer_motion_event*>(data);
        self->note_user_activity();
        wlr_cursor_move(self->m_cursor, &event->pointer->base, event->delta_x, event->delta_y);
        self->update_cursor_shake_detector(self->m_cursor->x, self->m_cursor->y);
        self->process_cursor_motion(event->time_msec);
    }

void WlrootsBackend::handle_cursor_motion_absolute(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_motion_absolute_listener);
        auto* event = static_cast<struct wlr_pointer_motion_absolute_event*>(data);
        self->note_user_activity();
        wlr_cursor_warp_absolute(self->m_cursor, &event->pointer->base, event->x, event->y);
        self->update_cursor_shake_detector(self->m_cursor->x, self->m_cursor->y);
        self->process_cursor_motion(event->time_msec);
    }

void WlrootsBackend::resolve_move_drag(int raw_x, int raw_y, struct wlr_output* out,
                           int& out_x, int& out_y, SnapMode& out_snap) const {
        out_x = raw_x;
        out_y = raw_y;
        out_snap = SnapMode::None;
        if (!out) {
            return;
        }

        const OutputGeometry out_geom = get_output_geometry(out);
        const WorkArea wa = out_geom.work_area();
        const bool has_output_above =
            m_output_layout &&
            (wlr_output_layout_output_at(m_output_layout, m_cursor->x,
                                         static_cast<double>(out_geom.global_y) - 1.0) != nullptr);

        if (!has_output_above && wa.height > 0) {
            out_y = std::max(raw_y, wa.y);
            const bool moving_up = (m_cursor->y < m_grab_y - 2.0);
            const bool touched_top_bar = (raw_y <= wa.y) && moving_up;
            const bool cursor_at_very_top = (m_cursor->y <= static_cast<double>(wa.y) + 4.0);
            if (touched_top_bar || cursor_at_very_top) {
                const int corner_thresh = 64;
                if (m_cursor->x <= out_geom.global_x + corner_thresh) {
                    out_snap = SnapMode::TopLeft;
                    return;
                }
                if (m_cursor->x >= out_geom.global_x + out_geom.logical_width - corner_thresh) {
                    out_snap = SnapMode::TopRight;
                    return;
                }
                out_snap = SnapMode::Top;
                return;
            }
        }

        out_snap = detect_snap_zone(m_cursor->x, m_cursor->y, out);
    }

void WlrootsBackend::process_cursor_motion(uint32_t time) {
        FocusManager::instance().set_skip_overlay_tree(nullptr);

        if (m_cursor_mode == CursorMode::Move && m_grabbed_toplevel != nullptr) {
            // Drag > 8px triggers un-snap / un-maximize
            double drag_dist = std::hypot(m_cursor->x - m_grab_x, m_cursor->y - m_grab_y);
            if (drag_dist > 8.0) {
                if (m_grabbed_toplevel->state_machine.state() == WindowState::Maximized) {
                    toplevel_set_maximized(m_grabbed_toplevel, false, false);
                    const auto& norm = m_grabbed_toplevel->state_machine.geometry().normal_geom;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (norm.width / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                } else if (m_grabbed_toplevel->state_machine.snap_mode() != SnapMode::None) {
                    toplevel_restore_snap(m_grabbed_toplevel, false);
                    const auto& norm = m_grabbed_toplevel->state_machine.geometry().normal_geom;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (norm.width / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                }
            }

            const int raw_x = m_grab_geo_x + static_cast<int>(m_cursor->x - m_grab_x);
            const int raw_y = m_grab_geo_y + static_cast<int>(m_cursor->y - m_grab_y);
            struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
            if (!out) out = get_output_for_toplevel(m_grabbed_toplevel);

            int new_x = raw_x;
            int new_y = raw_y;
            resolve_move_drag(raw_x, raw_y, out, new_x, new_y, m_pending_snap);

            wlr_scene_node_set_position(&m_grabbed_toplevel->scene_tree->node, new_x, new_y);
            if (m_grabbed_toplevel->state_machine.state() == WindowState::Normal &&
                m_grabbed_toplevel->state_machine.snap_mode() == SnapMode::None) {
                m_grabbed_toplevel->state_machine.update_floating_geometry(
                    new_x,
                    new_y,
                    m_grabbed_toplevel->state_machine.geometry().current_geom.width,
                    m_grabbed_toplevel->state_machine.geometry().current_geom.height
                );
            }

            update_snap_preview(m_pending_snap, out);
            return;
        } else if (m_cursor_mode == CursorMode::Move && m_grab_xwayland != nullptr) {
            double drag_dist = std::hypot(m_cursor->x - m_grab_x, m_cursor->y - m_grab_y);
            if (drag_dist > 8.0) {
                if (m_grab_xwayland->is_maximized) {
                    xwayland_set_maximized(m_grab_xwayland, false, false);
                    int32_t rw = m_grab_xwayland->saved_width > 0 ? m_grab_xwayland->saved_width : 800;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (rw / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                } else if (m_grab_xwayland->state_machine.snap_mode() != SnapMode::None) {
                    AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(m_grab_xwayland));
                    m_grab_xwayland->state_machine.request_restore();
                    m_grab_xwayland->is_maximized = false;
                    if (m_grab_xwayland->foreign_handle) {
                        wlr_foreign_toplevel_handle_v1_set_maximized(m_grab_xwayland->foreign_handle, false);
                    }
                    wlr_xwayland_surface_set_maximized(m_grab_xwayland->xsurface, false, false);
                    const auto& norm = m_grab_xwayland->state_machine.geometry().normal_geom;
                    int32_t rw = norm.width > 0 ? norm.width : (m_grab_xwayland->saved_width > 0 ? m_grab_xwayland->saved_width : 800);
                    int32_t rh = norm.height > 0 ? norm.height : (m_grab_xwayland->saved_height > 0 ? m_grab_xwayland->saved_height : 600);
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (rw / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                    wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, m_grab_geo_x, m_grab_geo_y, rw, rh);
                    if (m_grab_xwayland->frame) {
                        m_grab_xwayland->frame->set_maximized(false);
                        m_grab_xwayland->frame->set_tiled(false);
                        m_grab_xwayland->frame->update_geometry(rw, rh);
                    }
                    if (m_grab_xwayland->scene_tree) {
                        apply_window_visual_transform_xy(m_grab_xwayland->scene_tree, m_grab_xwayland->frame, 1.0, 1.0, 1.0);
                    }
                }
            }

            const int raw_x = m_grab_geo_x + static_cast<int>(m_cursor->x - m_grab_x);
            const int raw_y = m_grab_geo_y + static_cast<int>(m_cursor->y - m_grab_y);
            struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
            if (!out) out = get_output_for_xwayland(m_grab_xwayland);

            int new_x = raw_x;
            int new_y = raw_y;
            resolve_move_drag(raw_x, raw_y, out, new_x, new_y, m_pending_snap);

            if (m_grab_xwayland->scene_tree) {
                wlr_scene_node_set_position(&m_grab_xwayland->scene_tree->node, new_x, new_y);
            }
            if (m_grab_xwayland->xsurface) {
                wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, new_x, new_y,
                                               m_grab_xwayland->xsurface->width,
                                               m_grab_xwayland->xsurface->height);
            }
            if (m_grab_xwayland->state_machine.state() == WindowState::Normal &&
                m_grab_xwayland->state_machine.snap_mode() == SnapMode::None) {
                m_grab_xwayland->state_machine.update_floating_geometry(
                    new_x,
                    new_y,
                    m_grab_xwayland->xsurface->width > 0 ? m_grab_xwayland->xsurface->width : 800,
                    m_grab_xwayland->xsurface->height > 0 ? m_grab_xwayland->xsurface->height : 600
                );
            }

            update_snap_preview(m_pending_snap, out);
            return;
        } else if (m_cursor_mode == CursorMode::Resize && m_grab_xwayland != nullptr) {
            double dx = m_cursor->x - m_grab_x;
            double dy = m_cursor->y - m_grab_y;
            int32_t init_x = m_grab_geo_x;
            int32_t init_y = m_grab_geo_y;
            int32_t init_w = m_grab_geobox.width;
            int32_t init_h = m_grab_geobox.height;
            int32_t new_x = init_x;
            int32_t new_y = init_y;
            int32_t new_w = init_w;
            int32_t new_h = init_h;

            if (m_grab_edges & WLR_EDGE_RIGHT) {
                new_w = std::clamp(init_w + static_cast<int32_t>(dx), 100, 32767);
            } else if (m_grab_edges & WLR_EDGE_LEFT) {
                new_w = std::clamp(init_w - static_cast<int32_t>(dx), 100, 32767);
                new_x = init_x + (init_w - new_w);
            }
            if (m_grab_edges & WLR_EDGE_BOTTOM) {
                new_h = std::clamp(init_h + static_cast<int32_t>(dy), 100, 32767);
            } else if (m_grab_edges & WLR_EDGE_TOP) {
                new_h = std::clamp(init_h - static_cast<int32_t>(dy), 100, 32767);
                new_y = init_y + (init_h - new_h);
            }
            if (m_grab_xwayland->scene_tree) {
                wlr_scene_node_set_position(&m_grab_xwayland->scene_tree->node, new_x, new_y);
            }
            if (m_grab_xwayland->xsurface) {
                wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, new_x, new_y, new_w, new_h);
            }
            if (m_grab_xwayland->frame) {
                m_grab_xwayland->frame->update_geometry(new_w, new_h);
            }
            return;
        } else if (m_cursor_mode == CursorMode::Resize && m_grabbed_toplevel != nullptr) {
            double dx = m_cursor->x - m_grab_x;
            double dy = m_cursor->y - m_grab_y;

            int32_t init_x = m_grab_geo_x;
            int32_t init_y = m_grab_geo_y;
            int32_t init_w = m_grab_geobox.width;
            int32_t init_h = m_grab_geobox.height;

            int32_t new_x = init_x;
            int32_t new_y = init_y;
            int32_t new_w = init_w;
            int32_t new_h = init_h;

            int32_t min_w = std::max(100, m_grabbed_toplevel->toplevel->current.min_width);
            int32_t min_h = std::max(100, m_grabbed_toplevel->toplevel->current.min_height);
            int32_t max_w = m_grabbed_toplevel->toplevel->current.max_width > 0 ?
                            m_grabbed_toplevel->toplevel->current.max_width : 32767;
            int32_t max_h = m_grabbed_toplevel->toplevel->current.max_height > 0 ?
                            m_grabbed_toplevel->toplevel->current.max_height : 32767;

            if (m_grab_edges & WLR_EDGE_RIGHT) {
                new_w = std::clamp(init_w + static_cast<int32_t>(dx), min_w, max_w);
            } else if (m_grab_edges & WLR_EDGE_LEFT) {
                new_w = std::clamp(init_w - static_cast<int32_t>(dx), min_w, max_w);
                new_x = init_x + (init_w - new_w);
            }

            if (m_grab_edges & WLR_EDGE_BOTTOM) {
                new_h = std::clamp(init_h + static_cast<int32_t>(dy), min_h, max_h);
            } else if (m_grab_edges & WLR_EDGE_TOP) {
                new_h = std::clamp(init_h - static_cast<int32_t>(dy), min_h, max_h);
                new_y = init_y + (init_h - new_h);
            }

            if (m_grabbed_toplevel->scene_tree) {
                wlr_scene_node_set_position(&m_grabbed_toplevel->scene_tree->node, new_x, new_y);
            }
            if (m_grabbed_toplevel->toplevel && is_xdg_surface_initialized(m_grabbed_toplevel->toplevel->base)) {
                wlr_xdg_toplevel_set_size(m_grabbed_toplevel->toplevel, std::max(0, new_w), std::max(0, new_h));
                if (m_grabbed_toplevel->state_machine.state() == WindowState::Normal &&
                    m_grabbed_toplevel->state_machine.snap_mode() == SnapMode::None) {
                    m_grabbed_toplevel->state_machine.update_floating_geometry(new_x, new_y, new_w, new_h);
                }
                wlr_xdg_surface_schedule_configure(m_grabbed_toplevel->toplevel->base);
            }
            return;
        }

        // [3D.3] Scene-graph hit-test → FocusManager handles pointer enter/motion/leave
        PickResult pick{nullptr, 0.0, 0.0};
        if (m_is_locked) {
            if (m_lock_surface != nullptr) {
                const PickResult raw_pick = FocusManager::instance().pick_surface(
                    m_cursor->x, m_cursor->y);
                if (raw_pick.surface == m_lock_surface ||
                    (raw_pick.surface && raw_pick.surface->resource && m_lock_surface->resource &&
                     wl_resource_get_client(raw_pick.surface->resource) ==
                         wl_resource_get_client(m_lock_surface->resource))) {
                    pick = raw_pick;
                }
            }
            FocusManager::instance().update_pointer_focus(pick, time);
        } else {
            pick = FocusManager::instance().pick_surface(
                m_cursor->x, m_cursor->y);
            if (pick.surface) {
                if (auto* xdg_s = wlr_xdg_surface_try_from_wlr_surface(pick.surface);
                    xdg_s && xdg_s->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL && xdg_s->toplevel) {
                    ToplevelWrapper* hw = find_wrapper_for_xdg_toplevel(xdg_s->toplevel);
                    if (hw && find_blocking_modal_descendant(hw) != nullptr) {
                        pick = PickResult{nullptr, 0.0, 0.0};
                    }
                }
            }
            if (!FocusManager::instance().update_grabbed_pointer_motion(
                    m_cursor->x, m_cursor->y, pick, time)) {
                FocusManager::instance().update_pointer_focus(pick, time);
            }
        }

        // Update SSD window control hover state and CSD/SSD resize edge cursor when in passthrough
        const bool in_drag = (m_seat && m_seat->drag != nullptr);
        if (m_is_locked) {
            if (m_current_cursor_name != "default") {
                m_current_cursor_name = "default";
                apply_active_cursor_visual();
            }
        } else if (in_drag) {
            // Preserve drag-source cursor or compositor DnD feedback without resetting to "default"
            if (!m_drag_source_set_cursor || !m_client_cursor_surface) {
                set_cursor_shape_xcursor(resolve_dnd_cursor_name());
            }
        } else if (m_cursor_mode == CursorMode::Passthrough && m_scene) {
            double hx = 0.0, hy = 0.0;
            struct wlr_scene_node* hover_node = nullptr;
            const bool blocked_by_ov = is_point_blocked_by_overlay(m_cursor->x, m_cursor->y, false);
            if (m_overlay_scene && blocked_by_ov) {
                hover_node = wlr_scene_node_at(
                    &m_overlay_scene->tree.node, m_cursor->x, m_cursor->y, &hx, &hy);
            }
            if (!hover_node) {
                hover_node = wlr_scene_node_at(
                    &m_scene->tree.node, m_cursor->x, m_cursor->y, &hx, &hy);
            }
            HitTarget ht = TinexusDecorationManager::instance().handle_cursor_motion(
                hover_node, m_cursor->x, m_cursor->y);
            const bool over_layer_shell = is_surface_layer_shell(pick.surface);
            uint32_t hover_edges = WLR_EDGE_NONE;
            if (!over_layer_shell) {
                switch (ht) {
                    case HitTarget::BorderTop:         hover_edges = WLR_EDGE_TOP; break;
                    case HitTarget::BorderBottom:      hover_edges = WLR_EDGE_BOTTOM; break;
                    case HitTarget::BorderLeft:        hover_edges = WLR_EDGE_LEFT; break;
                    case HitTarget::BorderRight:       hover_edges = WLR_EDGE_RIGHT; break;
                    case HitTarget::BorderTopLeft:     hover_edges = WLR_EDGE_TOP | WLR_EDGE_LEFT; break;
                    case HitTarget::BorderTopRight:    hover_edges = WLR_EDGE_TOP | WLR_EDGE_RIGHT; break;
                    case HitTarget::BorderBottomLeft:  hover_edges = WLR_EDGE_BOTTOM | WLR_EDGE_LEFT; break;
                    case HitTarget::BorderBottomRight: hover_edges = WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT; break;
                    default: break;
                }
                if (hover_edges == WLR_EDGE_NONE && !blocked_by_ov && !m_is_locked) {
                    WindowWrapperBase* unused_target = nullptr;
                    hover_edges = detect_resize_edges(
                        m_cursor->x, m_cursor->y, WorkspaceManager::instance().active_workspace_id(),
                        hover_node, unused_target);
                }
            }
            if (hover_edges != WLR_EDGE_NONE) {
                set_cursor_for_resize_edges(hover_edges);
            } else if (over_layer_shell) {
                // Keep active client cursor steady on layer-shell surfaces (e.g., Dock icons)
                // unless returning from a resize border or showing shake/launch cursor feedback.
                if (!m_pending_launches.empty() || m_cursor_size_idx > 0 || m_current_cursor_name != "default") {
                    m_current_cursor_name = "default";
                    apply_active_cursor_visual();
                }
            } else {
                m_current_cursor_name = "default";
                apply_active_cursor_visual();
            }
        }

        if (m_drag_icons_tree && m_seat && m_seat->drag && m_seat->drag->icon) {
            wlr_scene_node_set_position(&m_drag_icons_tree->node,
                                        static_cast<int>(std::lround(m_cursor->x)),
                                        static_cast<int>(std::lround(m_cursor->y)));
        }

        // [3D.4] Update internal position tracker (lightweight)
        CursorManager::instance().update_position(m_cursor->x, m_cursor->y);
    }

void WlrootsBackend::handle_cursor_button(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_button_listener);
        auto* event = static_cast<struct wlr_pointer_button_event*>(data);
        self->note_user_activity();

        // Click-to-focus: on button press, find window from clicked scene node, focus & raise it
        if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
            self->m_super_tap_candidate = false;
            FocusManager::instance().set_skip_overlay_tree(nullptr);
            if (self->m_is_locked) {
                if (self->m_lock_surface != nullptr) {
                    FocusManager::instance().set_keyboard_focus(self->m_lock_surface);
                } else {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                    FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, event->time_msec);
                    return;
                }
            } else {
                const bool blocked_by_ov = self->is_point_blocked_by_overlay(self->m_cursor->x, self->m_cursor->y, false);
                const bool exclusive_overlay = self->has_exclusive_overlay_surface();
                double sx{0.0}, sy{0.0};
                struct wlr_scene_node* node = nullptr;
                if (self->m_overlay_scene && blocked_by_ov) {
                    node = wlr_scene_node_at(
                        &self->m_overlay_scene->tree.node,
                        self->m_cursor->x, self->m_cursor->y, &sx, &sy);
                }
                if (!node) {
                    node = wlr_scene_node_at(
                        &self->m_scene->tree.node,
                        self->m_cursor->x, self->m_cursor->y, &sx, &sy);
                }
                if (!blocked_by_ov && !exclusive_overlay && event->button == 0x110 /* BTN_LEFT */) {
                    WindowWrapperBase* resize_target = nullptr;
                    const uint32_t edges = self->detect_resize_edges(
                        self->m_cursor->x, self->m_cursor->y,
                        WorkspaceManager::instance().active_workspace_id(), node, resize_target);
                    if (edges != WLR_EDGE_NONE && resize_target != nullptr) {
                        log::debug("[Resize] Click at ({:.1f}, {:.1f}) node={} -> target={} edges=0x{:x}",
                                   self->m_cursor->x, self->m_cursor->y,
                                   static_cast<void*>(node), static_cast<void*>(resize_target), edges);
                        if (resize_target->wrapper_type == WrapperType::NativeToplevel) {
                            auto* rt = static_cast<ToplevelWrapper*>(resize_target);
                            if (ToplevelWrapper* modal = self->find_blocking_modal_descendant(rt)) {
                                self->focus_toplevel(modal);
                                return;
                            }
                            self->focus_toplevel(rt);
                        } else if (resize_target->wrapper_type == WrapperType::Xwayland) {
                            self->focus_xwayland(static_cast<XwaylandWrapper*>(resize_target));
                        }
                        self->request_resize(resize_target, edges);
                        return;
                    }
                }
                if (node) {
                    ToplevelWrapper* clicked_wrapper = self->find_toplevel_from_node(node);
                    if (clicked_wrapper != nullptr) {
                        if (ToplevelWrapper* modal = self->find_blocking_modal_descendant(clicked_wrapper)) {
                            log::info("[XDGDialog] Blocked pointer click on parent '{}' — focusing modal dialog",
                                      (clicked_wrapper->toplevel && clicked_wrapper->toplevel->app_id)
                                          ? clicked_wrapper->toplevel->app_id : "unknown");
                            if (!exclusive_overlay) {
                                self->focus_toplevel(modal);
                            }
                            return;
                        }
                        const char* app_name = (clicked_wrapper->toplevel && clicked_wrapper->toplevel->app_id)
                            ? clicked_wrapper->toplevel->app_id : "unknown";
                        log::info("[Window] Click at ({:.1f}, {:.1f}) focused toplevel '{}' ({})",
                                  self->m_cursor->x, self->m_cursor->y,
                                  app_name, static_cast<void*>(clicked_wrapper));
                        if (!exclusive_overlay) {
                            self->focus_toplevel(clicked_wrapper);
                        }

                        // If clicked window has an SSD frame, check if titlebar/window controls consume the event
                        if (clicked_wrapper->frame != nullptr) {
                            bool handled = TinexusDecorationManager::instance().handle_cursor_button(
                                node, self->m_cursor->x, self->m_cursor->y,
                                event->button, event->state, clicked_wrapper);
                            if (handled) {
                                return; // Consumed by Tinexus SSD titlebar or window controls!
                            }
                        }
                    } else {
                        XwaylandWrapper* clicked_xwayland = self->find_xwayland_from_node(node);
                        if (clicked_xwayland != nullptr) {
                            log::info("[XWayland] Click at ({:.1f}, {:.1f}) focused X11 window ({})",
                                      self->m_cursor->x, self->m_cursor->y,
                                      static_cast<void*>(clicked_xwayland));
                            self->focus_xwayland(clicked_xwayland);

                            // If clicked XWayland window has an SSD frame, check if titlebar/window controls consume the event
                            if (clicked_xwayland->frame != nullptr) {
                                bool handled = TinexusDecorationManager::instance().handle_cursor_button(
                                    node, self->m_cursor->x, self->m_cursor->y,
                                    event->button, event->state, clicked_xwayland);
                                if (handled) {
                                    return; // Consumed by Tinexus SSD titlebar or window controls!
                                }
                            }
                        } else {
                            // Check if click hit a layer-shell surface with keyboard interactivity (e.g. Launcher)
                            bool found_layer = false;
                            for (auto* ls : self->m_layer_surfaces) {
                                if (ls && ls->layer_surface && ls->layer_surface->surface && ls->scene_layer) {
                                    struct wlr_scene_node* cur = node;
                                    while (cur) {
                                        if (cur == &ls->scene_layer->tree->node) {
                                            if (ls->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
                                                log::info("[LayerShell] Click focused layer surface '{}'",
                                                          ls->layer_surface->wl_namespace ? ls->layer_surface->wl_namespace : "unnamed");
                                                FocusManager::instance().set_keyboard_focus(ls->layer_surface->surface);
                                            } else if (!exclusive_overlay) {
                                                // Clicking a non-keyboard-interactive layer (wallpaper/dock) must unfocus
                                                // interactive overlays like tinexus-shell flyouts so they dismiss cleanly.
                                                self->m_active_toplevel = nullptr;
                                                self->m_active_xwayland = nullptr;
                                                FocusManager::instance().set_keyboard_focus(nullptr);
                                            }
                                            found_layer = true;
                                            break;
                                        }
                                        cur = cur->parent ? &cur->parent->node : nullptr;
                                    }
                                    if (found_layer) break;
                                }
                            }
                            if (!found_layer && !exclusive_overlay) {
                                if (self->m_cursor->y <= 60.0) {
                                    log::debug("[Window] Click at ({:.1f}, {:.1f}) hit non-toplevel node {}",
                                               self->m_cursor->x, self->m_cursor->y, static_cast<void*>(node));
                                }
                                // Clear active window & keyboard focus when clicking desktop background / non-interactive layer
                                self->m_active_toplevel = nullptr;
                                self->m_active_xwayland = nullptr;
                                FocusManager::instance().set_keyboard_focus(nullptr);
                            }
                        }
                    }
                } else if (!self->has_exclusive_overlay_surface()) {
                    // Click hit empty background area with no node
                    self->m_active_toplevel = nullptr;
                    self->m_active_xwayland = nullptr;
                    FocusManager::instance().set_keyboard_focus(nullptr);
                }
            }
        } else if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            if (self->m_cursor_mode == CursorMode::Move) {
                if (self->m_grabbed_toplevel != nullptr) {
                    if (self->m_pending_snap == SnapMode::Top) {
                        self->toplevel_set_maximized(self->m_grabbed_toplevel, true);
                    } else if (self->m_pending_snap != SnapMode::None) {
                        self->toplevel_set_snap(self->m_grabbed_toplevel, self->m_pending_snap);
                    }
                    if (!self->m_grabbed_toplevel->is_fullscreen) {
                        self->restore_window_node(self->m_grabbed_toplevel->scene_tree, self->m_grabbed_toplevel->workspace_id);
                    }
                    self->m_pending_snap = SnapMode::None;
                    self->update_snap_preview(SnapMode::None, nullptr);
                } else if (self->m_grab_xwayland != nullptr) {
                    if (self->m_pending_snap == SnapMode::Top) {
                        self->xwayland_set_maximized(self->m_grab_xwayland, true);
                    } else if (self->m_pending_snap != SnapMode::None) {
                        self->xwayland_set_snap(self->m_grab_xwayland, self->m_pending_snap);
                    }
                    if (!self->m_grab_xwayland->is_fullscreen) {
                        self->restore_window_node(self->m_grab_xwayland->scene_tree, self->m_grab_xwayland->workspace_id);
                    }
                    self->m_pending_snap = SnapMode::None;
                    self->update_snap_preview(SnapMode::None, nullptr);
                }
            } else if (self->m_cursor_mode == CursorMode::Resize && self->m_grabbed_toplevel != nullptr) {
                if (self->m_grabbed_toplevel->toplevel &&
                    is_xdg_surface_initialized(self->m_grabbed_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_resizing(self->m_grabbed_toplevel->toplevel, false);
                    wlr_xdg_surface_schedule_configure(self->m_grabbed_toplevel->toplevel->base);
                }
            }

            if (self->m_cursor_mode != CursorMode::Passthrough) {
                log::info("[Window] Ended grab");
                self->m_cursor_mode = CursorMode::Passthrough;
                self->m_grabbed_toplevel = nullptr;
                self->m_grab_xwayland = nullptr;
                self->m_grab_edges = 0;
                self->m_current_cursor_name = "default";
                self->apply_active_cursor_visual();
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_workspace_windows_state();
                }
            }
        }

        auto filter_locked_pick = [self](const PickResult& raw) -> PickResult {
            if (!self->m_is_locked) return raw;
            if (self->m_lock_surface != nullptr && raw.surface != nullptr &&
                (raw.surface == self->m_lock_surface ||
                 (raw.surface->resource && self->m_lock_surface->resource &&
                  wl_resource_get_client(raw.surface->resource) ==
                      wl_resource_get_client(self->m_lock_surface->resource)))) {
                return raw;
            }
            return PickResult{nullptr, 0.0, 0.0};
        };

        if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
            // Refresh pointer enter/motion at current cursor coords before delivering press,
            // so newly mapped overlay modals under a stationary cursor receive button clicks.
            if (!FocusManager::instance().has_pointer_grab()) {
                const PickResult pick = filter_locked_pick(
                    FocusManager::instance().pick_surface(self->m_cursor->x, self->m_cursor->y));
                FocusManager::instance().update_pointer_focus(pick, event->time_msec);
            }
            FocusManager::instance().handle_pointer_button(self->m_cursor->x, self->m_cursor->y, true);
        }

        if (self->m_is_locked && self->m_lock_surface == nullptr) {
            return;
        }

        SeatManager::instance().notify_button(
            event->time_msec, event->button,
            static_cast<uint32_t>(event->state));

        if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            FocusManager::instance().handle_pointer_button(self->m_cursor->x, self->m_cursor->y, false);
            if (!FocusManager::instance().has_pointer_grab()) {
                const PickResult pick = filter_locked_pick(
                    FocusManager::instance().pick_surface(self->m_cursor->x, self->m_cursor->y));
                FocusManager::instance().update_pointer_focus(pick, event->time_msec);
            }
        }
    }

void WlrootsBackend::handle_cursor_axis(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_axis_listener);
        auto* event = static_cast<struct wlr_pointer_axis_event*>(data);
        self->note_user_activity();
        self->process_cursor_motion(event->time_msec);
        if (self->m_is_locked && self->m_lock_surface == nullptr) {
            return;
        }
        SeatManager::instance().notify_axis(
            event->time_msec,
            static_cast<uint32_t>(event->orientation),
            event->delta,
            event->delta_discrete,
            static_cast<uint32_t>(event->source),
            static_cast<uint32_t>(event->relative_direction));
    }

void WlrootsBackend::handle_cursor_frame(struct wl_listener* listener, void* data) {
        SeatManager::instance().notify_frame();
    }

} // namespace tinexus::comp
