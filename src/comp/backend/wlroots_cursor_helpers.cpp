// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

struct wlr_xcursor_manager* WlrootsBackend::active_cursor_mgr() const noexcept {
        if (m_cursor_size_idx < m_cursor_size_mgrs.size() && m_cursor_size_mgrs[m_cursor_size_idx]) {
            return m_cursor_size_mgrs[m_cursor_size_idx];
        }
        return m_cursor_mgr;
    }

int64_t WlrootsBackend::monotonic_ms() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000 + (ts.tv_nsec / 1000000);
    }

void WlrootsBackend::set_cursor_shape_xcursor(const char* name) noexcept {
        if (!m_cursor) return;
        const char* resolved = (name && *name) ? name : "default";
        m_current_cursor_name = resolved;
        if (!m_applied_busy_cursor && m_applied_client_cursor == nullptr &&
            m_applied_cursor_size_idx == m_cursor_size_idx &&
            m_applied_cursor_name == m_current_cursor_name) {
            return;
        }
        if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
            if (!wlr_xcursor_manager_get_xcursor(mgr, resolved, m_cursor_scale)) {
                resolved = wlr_xcursor_manager_get_xcursor(mgr, "left_ptr", m_cursor_scale)
                    ? "left_ptr" : "default";
            }
            wlr_cursor_set_xcursor(m_cursor, mgr, resolved);
            m_applied_cursor_name = m_current_cursor_name;
            m_applied_cursor_size_idx = m_cursor_size_idx;
            m_applied_client_cursor = nullptr;
            m_applied_busy_cursor = false;
        }
    }

const char* WlrootsBackend::resolve_busy_cursor_name() const noexcept {
        static constexpr const char* kCandidates[] = {
            "progress", "left_ptr_watch", "watch", "wait"
        };
        if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
            for (const char* cand : kCandidates) {
                if (wlr_xcursor_manager_get_xcursor(mgr, cand, m_cursor_scale)) {
                    return cand;
                }
            }
        }
        return "default";
    }

void WlrootsBackend::invalidate_client_cursor() noexcept {
        if (m_client_cursor_destroy_listener.link.next) {
            wl_list_remove(&m_client_cursor_destroy_listener.link);
            m_client_cursor_destroy_listener.link.next = nullptr;
        }
        m_client_cursor_surface = nullptr;
        m_applied_client_cursor = nullptr;
    }

bool WlrootsBackend::is_surface_layer_shell(struct wlr_surface* surface) const noexcept {
        if (!surface) return false;
        for (const auto* ls : m_layer_surfaces) {
            if (ls && ls->layer_surface && ls->layer_surface->surface == surface) {
                return true;
            }
        }
        return false;
    }

std::string WlrootsBackend::extract_canonical_launch_id_impl(const std::string& raw) {
        return extract_canonical_launch_id(raw);
    }

void WlrootsBackend::prune_expired_launches_locked(int64_t now_ms) noexcept {
        std::erase_if(m_pending_launches, [now_ms](const PendingLaunch& p) {
            return now_ms >= p.deadline_ms;
        });
    }

int WlrootsBackend::handle_paste_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down || !self->m_paste_pending || self->m_is_locked) {
            if (self) self->m_paste_pending = false;
            return 0;
        }
        struct wlr_surface* kf = FocusManager::instance().keyboard_focus();
        if (kf && wlr_layer_surface_v1_try_from_wlr_surface(kf) != nullptr) {
            if (++self->m_paste_attempts < 20 && self->m_paste_timer) {
                wl_event_source_timer_update(self->m_paste_timer, 15);
                return 0;
            }
            self->m_paste_pending = false;
            log::warn("[Clipboard] Aborting Ctrl+V paste synthesis: layer surface still holds keyboard focus.");
            return 0;
        }
        if (!kf) {
            self->restore_top_window_focus();
            kf = FocusManager::instance().keyboard_focus();
            if (!kf) {
                self->m_paste_pending = false;
                log::debug("[Clipboard] No focused target window for Ctrl+V paste synthesis.");
                return 0;
            }
        }
        self->m_paste_pending = false;
        struct wlr_keyboard* kb = wlr_seat_get_keyboard(self->m_seat);
        if (!kb) kb = self->m_baseline_keyboard;
        if (!self->m_seat || !kb) return 0;

        wlr_seat_set_keyboard(self->m_seat, kb);
        FocusManager::instance().reassert_keyboard_focus();

        struct wlr_keyboard_modifiers orig_mods = kb->modifiers;
        struct wlr_keyboard_modifiers paste_mods = orig_mods;
        xkb_mod_index_t ctrl_idx = kb->keymap ? xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CTRL) : XKB_MOD_INVALID;
        const uint32_t ctrl_mask = (ctrl_idx != XKB_MOD_INVALID && ctrl_idx < 32) ? (1u << ctrl_idx) : WLR_MODIFIER_CTRL;
        paste_mods.depressed |= ctrl_mask;

        const uint32_t t_ms = static_cast<uint32_t>(monotonic_ms());
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms, 29 /* KEY_LEFTCTRL */, WL_KEYBOARD_KEY_STATE_PRESSED);
        wlr_seat_keyboard_notify_modifiers(self->m_seat, &paste_mods);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 1, 47 /* KEY_V */, WL_KEYBOARD_KEY_STATE_PRESSED);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 2, 47 /* KEY_V */, WL_KEYBOARD_KEY_STATE_RELEASED);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 3, 29 /* KEY_LEFTCTRL */, WL_KEYBOARD_KEY_STATE_RELEASED);
        wlr_seat_keyboard_notify_modifiers(self->m_seat, &orig_mods);
        log::info("[Clipboard] Synthesized Ctrl+V paste to focused surface={}", static_cast<void*>(kf));
        return 0;
    }

void WlrootsBackend::synthesize_paste() noexcept {
        if (m_shutting_down || m_is_locked || !m_paste_timer) return;
        m_paste_pending = true;
        m_paste_attempts = 0;
        wl_event_source_timer_update(m_paste_timer, 20);
    }

int WlrootsBackend::handle_launch_cursor_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        self->prune_expired_launches_locked(now_ms);
        if (self->m_pending_launches.empty()) {
            self->m_current_cursor_name = "default";
            self->apply_active_cursor_visual();
        } else if (self->m_launch_cursor_timer) {
            int64_t min_rem = 8000;
            for (const auto& p : self->m_pending_launches) {
                min_rem = std::min(min_rem, std::max<int64_t>(50, p.deadline_ms - now_ms));
            }
            wl_event_source_timer_update(self->m_launch_cursor_timer, static_cast<int>(min_rem));
        }
        return 0;
    }

void WlrootsBackend::notify_app_launching_impl(const std::string& app_id, uint32_t target_workspace_id) noexcept {
        if (m_shutting_down) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        const std::string canon = extract_canonical_launch_id_impl(app_id);
        if (canon.empty()) return;
        uint32_t valid_ws = 0;
        if (target_workspace_id > 0) {
            const Workspace* ws = WorkspaceManager::instance().get_workspace(target_workspace_id);
            if (ws && ws->kind == WorkspaceKind::Desktop) {
                valid_ws = target_workspace_id;
            } else {
                log::warn("[Workspace] Ignoring invalid target_workspace_id={} for launching app '{}'",
                          target_workspace_id, canon);
            }
        }
        const int64_t ttl_ms = (valid_ws > 0) ? 12000 : 8000;
        const std::vector<std::string> aliases = resolve_desktop_startup_wm_classes(
            canon, default_desktop_application_dirs());
        bool found = false;
        for (auto& p : m_pending_launches) {
            if (p.canonical_app_id == canon) {
                p.aliases = aliases;
                p.deadline_ms = now_ms + ttl_ms;
                p.target_workspace_id = valid_ws;
                found = true;
                break;
            }
        }
        if (!found) {
            m_pending_launches.push_back({canon, aliases, now_ms + ttl_ms, valid_ws});
        }
        if (m_launch_cursor_timer) {
            wl_event_source_timer_update(m_launch_cursor_timer, static_cast<int>(ttl_ms));
        }
        apply_active_cursor_visual();
    }

void WlrootsBackend::notify_app_launching(const std::string& app_id) noexcept {
        notify_app_launching_impl(app_id, 0);
    }

void WlrootsBackend::notify_app_launching_on_workspace(const std::string& app_id, uint32_t target_workspace_id) noexcept {
        log::info("[Workspace] Registering pending launch for app='{}' -> target_workspace={}",
                  app_id, target_workspace_id);
        notify_app_launching_impl(app_id, target_workspace_id);
    }

[[nodiscard]] uint32_t WlrootsBackend::take_pending_launch_workspace(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return 0;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (m_pending_launches.empty()) return 0;
        const std::string canon = get_canonical_app_id(mapped_app_id);
        if (!canon.empty()) {
            for (const auto& p : m_pending_launches) {
                if (now_ms >= p.deadline_ms || p.target_workspace_id == 0) continue;
                if (pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon)) {
                    return p.target_workspace_id;
                }
            }
        }
        // Fallback when only one workspace-targeted launch is pending (same rule as clear_pending_launch_for_app).
        if (m_pending_launches.size() == 1 && m_pending_launches[0].target_workspace_id > 0 &&
            now_ms < m_pending_launches[0].deadline_ms) {
            return m_pending_launches[0].target_workspace_id;
        }
        return 0;
    }

[[nodiscard]] bool WlrootsBackend::matches_pending_launch(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return false;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (m_pending_launches.empty()) return false;
        const std::string canon = get_canonical_app_id(mapped_app_id);
        if (canon.empty()) {
            log::info("[Diffusion] Unmatched pending launch (empty canonical app_id, pending={})",
                      m_pending_launches.size());
            return false;
        }
        for (const auto& p : m_pending_launches) {
            if (now_ms >= p.deadline_ms) continue;
            if (pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon)) {
                return true;
            }
        }
        log::info("[Diffusion] No exact pending launch match for app_id='{}' (pending={})",
                  canon, m_pending_launches.size());
        return false;
    }

void WlrootsBackend::clear_pending_launch_for_app(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        const std::string canon = get_canonical_app_id(mapped_app_id);
        const size_t before = m_pending_launches.size();
        if (!canon.empty()) {
            std::erase_if(m_pending_launches, [&canon](const PendingLaunch& p) {
                return pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon);
            });
        }
        if (m_pending_launches.size() == before && m_pending_launches.size() == 1) {
            m_pending_launches.clear();
        }
        if (m_pending_launches.size() != before) {
            if (m_pending_launches.empty() && m_launch_cursor_timer) {
                wl_event_source_timer_update(m_launch_cursor_timer, 0);
            }
            m_current_cursor_name = "default";
            apply_active_cursor_visual();
        }
    }

} // namespace tinexus::comp
