// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

const char* WlrootsBackend::resize_cursor_name_for_edges(uint32_t edges) const noexcept {
        const bool top = (edges & WLR_EDGE_TOP) != 0;
        const bool bot = (edges & WLR_EDGE_BOTTOM) != 0;
        const bool left = (edges & WLR_EDGE_LEFT) != 0;
        const bool right = (edges & WLR_EDGE_RIGHT) != 0;
        if ((top && left) || (bot && right)) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "nwse-resize", m_cursor_scale)) {
                    return "nwse-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if ((top && right) || (bot && left)) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "nesw-resize", m_cursor_scale)) {
                    return "nesw-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if (left || right) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "ew-resize", m_cursor_scale)) {
                    return "ew-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if (top || bot) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "ns-resize", m_cursor_scale)) {
                    return "ns-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        return "default";
    }

void WlrootsBackend::set_cursor_for_resize_edges(uint32_t edges) noexcept {
        set_cursor_shape_xcursor(resize_cursor_name_for_edges(edges));
    }

void WlrootsBackend::apply_active_cursor_visual() noexcept {
        if (!m_cursor) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (!m_pending_launches.empty() && m_cursor_mode == CursorMode::Passthrough &&
            m_current_cursor_name == "default" && !m_is_locked) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (!m_applied_busy_cursor || m_applied_cursor_size_idx != m_cursor_size_idx) {
                    wlr_cursor_set_xcursor(m_cursor, mgr, resolve_busy_cursor_name());
                    m_applied_busy_cursor = true;
                    m_applied_cursor_size_idx = m_cursor_size_idx;
                    m_applied_client_cursor = nullptr;
                    m_applied_cursor_name.clear();
                }
                return;
            }
        }
        if (m_cursor_size_idx == 0 && m_cursor_mode == CursorMode::Passthrough &&
            m_current_cursor_name == "default" && m_client_cursor_surface) {
            if (m_applied_client_cursor != m_client_cursor_surface ||
                m_applied_cursor_size_idx != 0 || m_applied_busy_cursor) {
                wlr_cursor_set_surface(m_cursor, m_client_cursor_surface, m_client_cursor_hx, m_client_cursor_hy);
                m_applied_client_cursor = m_client_cursor_surface;
                m_applied_cursor_size_idx = 0;
                m_applied_busy_cursor = false;
                m_applied_cursor_name.clear();
            }
            return;
        }
        set_cursor_shape_xcursor(m_current_cursor_name.c_str());
    }

const char* WlrootsBackend::resolve_dnd_cursor_name() const noexcept {
        if (!m_seat || !m_seat->drag) return "default";
        struct wlr_xcursor_manager* mgr = active_cursor_mgr();
        auto pick_first = [this, mgr](std::initializer_list<const char*> cands, const char* fallback) -> const char* {
            if (!mgr) return fallback;
            for (const char* c : cands) {
                if (wlr_xcursor_manager_get_xcursor(mgr, c, m_cursor_scale)) {
                    return c;
                }
            }
            return fallback;
        };
        if (!m_seat->drag->focus ||
            (m_seat->drag->source && !m_seat->drag->source->accepted)) {
            return pick_first({"not-allowed", "no-drop", "crossed_circle"}, "default");
        }
        if (m_seat->drag->source) {
            if (m_seat->drag->source->current_dnd_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) {
                return pick_first({"copy", "dnd-copy"}, "default");
            }
            if (m_seat->drag->source->current_dnd_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) {
                return pick_first({"dnd-move", "move"}, "default");
            }
        }
        return "default";
    }

void WlrootsBackend::handle_seat_request_cursor(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_cursor_listener);
        auto* event = static_cast<struct wlr_seat_pointer_request_set_cursor_event*>(data);
        if (!self || !self->m_seat || !event) return;
        struct wlr_seat_client* focused = self->m_seat->pointer_state.focused_client;
        const bool is_drag_source_client =
            (self->m_seat->drag != nullptr && self->m_seat->drag->seat_client == event->seat_client);
        if (focused != event->seat_client && !is_drag_source_client) {
            return;
        }
        if (is_drag_source_client && event->surface != nullptr) {
            self->m_drag_source_set_cursor = true;
        }
        if (self->m_client_cursor_destroy_listener.link.next) {
            wl_list_remove(&self->m_client_cursor_destroy_listener.link);
            self->m_client_cursor_destroy_listener.link.next = nullptr;
        }
        self->m_client_cursor_surface = event->surface;
        self->m_client_cursor_hx = event->hotspot_x;
        self->m_client_cursor_hy = event->hotspot_y;
        self->m_applied_client_cursor = nullptr;
        if (self->m_client_cursor_surface) {
            self->m_client_cursor_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_client_cursor_destroy_listener);
                if (b->m_client_cursor_destroy_listener.link.next) {
                    wl_list_remove(&b->m_client_cursor_destroy_listener.link);
                    b->m_client_cursor_destroy_listener.link.next = nullptr;
                }
                b->m_client_cursor_surface = nullptr;
                b->m_applied_client_cursor = nullptr;
            };
            wl_signal_add(&self->m_client_cursor_surface->events.destroy, &self->m_client_cursor_destroy_listener);
        }
        if (self->m_cursor_size_idx > 0 || self->m_shake_magnify_target) {
            self->apply_active_cursor_visual();
        } else if (self->m_cursor_mode == CursorMode::Passthrough &&
                   self->m_current_cursor_name == "default" &&
                   self->m_pending_launches.empty()) {
            if (self->m_client_cursor_surface) {
                wlr_cursor_set_surface(self->m_cursor, self->m_client_cursor_surface,
                                       self->m_client_cursor_hx, self->m_client_cursor_hy);
                self->m_applied_client_cursor = self->m_client_cursor_surface;
                self->m_applied_cursor_size_idx = 0;
                self->m_applied_busy_cursor = false;
                self->m_applied_cursor_name.clear();
            } else {
                self->set_cursor_shape_xcursor("default");
            }
        }
    }

int WlrootsBackend::handle_cursor_shake_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        if (self->m_shake_magnify_target && (now_ms - self->m_last_shake_ms) >= 950) {
            self->m_shake_magnify_target = false;
        }
        const size_t prev_idx = self->m_cursor_size_idx;
        if (self->m_shake_magnify_target) {
            if (self->m_cursor_size_idx + 1 < kCursorSizeSteps.size()) {
                ++self->m_cursor_size_idx;
            }
        } else {
            if (self->m_cursor_size_idx > 0) {
                --self->m_cursor_size_idx;
            }
        }
        if (self->m_cursor_size_idx != prev_idx) {
            if (prev_idx == 0 && self->m_cursor_size_idx > 0) {
                log::info("[Cursor] Shake-to-magnify triggered (size {}px -> {}px)",
                          kCursorSizeSteps[0], kCursorSizeSteps[self->m_cursor_size_idx]);
            } else if (prev_idx > 0 && self->m_cursor_size_idx == 0) {
                log::info("[Cursor] Shake-to-magnify restored to {}px", kCursorSizeSteps[0]);
            }
            self->apply_active_cursor_visual();
        }
        if (self->m_shake_magnify_target || self->m_cursor_size_idx > 0) {
            if (self->m_cursor_shake_timer) {
                wl_event_source_timer_update(self->m_cursor_shake_timer, 24);
            }
        }
        return 0;
    }

void WlrootsBackend::update_cursor_shake_detector(double new_x, double new_y) noexcept {
        if (m_cursor_mode != CursorMode::Passthrough) {
            m_shake_dir = 0;
            m_shake_seg_dist = 0.0;
            m_shake_seg_dy = 0.0;
            m_shake_opp_accum = 0.0;
            m_shake_reversals.clear();
            m_shake_last_x = new_x;
            m_shake_last_y = new_y;
            return;
        }
        const int64_t now_ms = monotonic_ms();
        if (!m_shake_has_prev) {
            m_shake_has_prev = true;
            m_shake_last_x = new_x;
            m_shake_last_y = new_y;
            m_shake_seg_start_ms = now_ms;
            m_shake_last_motion_ms = now_ms;
            return;
        }
        const double dx = new_x - m_shake_last_x;
        const double dy = new_y - m_shake_last_y;
        m_shake_last_x = new_x;
        m_shake_last_y = new_y;

        if ((now_ms - m_shake_last_motion_ms) > 320) {
            m_shake_reversals.clear();
            m_shake_dir = 0;
            m_shake_seg_dist = 0.0;
            m_shake_seg_dy = 0.0;
            m_shake_opp_accum = 0.0;
            m_shake_seg_start_ms = now_ms;
        }
        if (dx == 0.0 && dy == 0.0) {
            return;
        }
        m_shake_last_motion_ms = now_ms;

        const int step_dir = (dx > 0.0) ? 1 : ((dx < 0.0) ? -1 : 0);
        if (step_dir == 0) {
            m_shake_seg_dy += std::abs(dy);
            return;
        }
        if (m_shake_dir == 0) {
            m_shake_dir = step_dir;
            m_shake_seg_dist = std::abs(dx);
            m_shake_seg_dy = std::abs(dy);
            m_shake_opp_accum = 0.0;
            m_shake_seg_start_ms = now_ms;
            return;
        }
        if (step_dir == m_shake_dir) {
            m_shake_seg_dist += std::abs(dx);
            m_shake_seg_dy += std::abs(dy);
            m_shake_opp_accum = 0.0;
            // Sustained unidirectional travel is deliberate panning, not a shake: clear stale reversals.
            if (m_shake_seg_dist > 360.0 || (now_ms - m_shake_seg_start_ms) > 360) {
                m_shake_reversals.clear();
            }
            return;
        }

        // Accumulate opposite-direction sub-pixel reports before committing a reversal so
        // 1000Hz high-polling mice and trackpads integrate smoothly without polluting vertical drift.
        m_shake_opp_accum += std::abs(dx);
        if (m_shake_opp_accum < 3.0) {
            return;
        }

        const double seg_ms = static_cast<double>(std::max<int64_t>(1, now_ms - m_shake_seg_start_ms));
        const double speed = m_shake_seg_dist / seg_ms;
        if (m_shake_seg_dist >= 22.0 && speed >= 0.35 && m_shake_seg_dist > (m_shake_seg_dy * 1.10)) {
            m_shake_reversals.push_back(now_ms);
            while (!m_shake_reversals.empty() && (now_ms - m_shake_reversals.front()) > 450) {
                m_shake_reversals.pop_front();
            }
            if (m_shake_reversals.size() >= 4) {
                const bool already_magnifying = m_shake_magnify_target;
                m_last_shake_ms = now_ms;
                m_shake_magnify_target = true;
                if (!already_magnifying && m_cursor_shake_timer) {
                    wl_event_source_timer_update(m_cursor_shake_timer, 16);
                }
            }
        } else if ((now_ms - m_shake_seg_start_ms) > 300) {
            m_shake_reversals.clear();
        }
        m_shake_dir = step_dir;
        m_shake_seg_dist = m_shake_opp_accum;
        m_shake_seg_dy = std::abs(dy);
        m_shake_opp_accum = 0.0;
        m_shake_seg_start_ms = now_ms;
    }

bool WlrootsBackend::is_fullscreen_space_active_on_cursor(double cx, double cy) noexcept {
        struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, cx, cy);
        if (!out) out = get_primary_output();
        if (!out) return false;
        OutputCompositeInfo info{};
        query_output_composite_info(out, info);
        return info.fullscreen_active;
    }

bool WlrootsBackend::is_point_blocked_by_overlay(double cx, double cy, bool skip_top_tree) const noexcept {
        if (!m_overlay_scene) return false;
        double hx = 0.0, hy = 0.0;
        struct wlr_scene_node* child = nullptr;
        wl_list_for_each_reverse(child, &m_overlay_scene->tree.children, link) {
            if (!child->enabled) continue;
            if (m_drag_icons_tree && child == &m_drag_icons_tree->node) continue;
            if (skip_top_tree && m_scene_tree_top && child == &m_scene_tree_top->node) continue;
            if (wlr_scene_node_at(child, cx - child->x, cy - child->y, &hx, &hy)) {
                return true;
            }
        }
        return false;
    }

bool WlrootsBackend::is_node_occluding_non_window(struct wlr_scene_node* node) const noexcept {
        for (struct wlr_scene_node* cur = node; cur != nullptr;
             cur = (cur->parent ? &cur->parent->node : nullptr)) {
            if ((m_scene_tree_popup && cur == &m_scene_tree_popup->node) ||
                (m_scene_tree_top && cur == &m_scene_tree_top->node) ||
                (m_scene_tree_overlay && cur == &m_scene_tree_overlay->node)) {
                return true;
            }
            if ((m_scene_tree_background && cur == &m_scene_tree_background->node) ||
                (m_scene_tree_bottom && cur == &m_scene_tree_bottom->node)) {
                return false;
            }
        }
        return false;
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_window_wrapper_from_node(struct wlr_scene_node* node) const noexcept {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr;
             cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& t : m_toplevels) {
                if (t && t->scene_tree && &t->scene_tree->node == cur) {
                    return t.get();
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && xw->scene_tree && &xw->scene_tree->node == cur) {
                    return xw.get();
                }
            }
        }
        return nullptr;
    }

uint32_t WlrootsBackend::detect_resize_edges(double cx, double cy, uint32_t active_ws,
                                 struct wlr_scene_node* topmost_node,
                                 WindowWrapperBase*& out_wrapper) const noexcept {
        static_assert(WLR_EDGE_NONE == tinexus::comp::resize_edge::None);
        static_assert(WLR_EDGE_TOP == tinexus::comp::resize_edge::Top);
        static_assert(WLR_EDGE_BOTTOM == tinexus::comp::resize_edge::Bottom);
        static_assert(WLR_EDGE_LEFT == tinexus::comp::resize_edge::Left);
        static_assert(WLR_EDGE_RIGHT == tinexus::comp::resize_edge::Right);

        out_wrapper = nullptr;

        WindowWrapperBase* topmost_owner = find_window_wrapper_from_node(topmost_node);
        const bool topmost_non_window_occluder =
            (topmost_owner == nullptr) && is_node_occluding_non_window(topmost_node);

        // Build front-to-back window list directly from the wlroots scene graph so stacking
        // order (native + XWayland mixed) and maximized/fullscreen occluders are always exact.
        std::vector<tinexus::comp::ResizeHitCandidate> front_to_back;
        front_to_back.reserve(m_toplevels.size() + m_xwayland_surfaces.size());

        auto try_append_node = [&](struct wlr_scene_node* node) {
            if (!node || !node->enabled) return;
            for (const auto& t : m_toplevels) {
                if (!t || !t->toplevel || !t->toplevel->base || !t->scene_tree) continue;
                if (&t->scene_tree->node != node) continue;
                if (t->is_closing || t->workspace_id != active_ws ||
                    t->state_machine.state() == WindowState::Minimized) {
                    return;
                }
                const int32_t gw = t->toplevel->base->current.geometry.width;
                const int32_t gh = t->toplevel->base->current.geometry.height;
                if (gw <= 0 || gh <= 0) return;
                const int32_t total_w = t->frame ? (gw + 2) : gw;
                const int32_t total_h = t->frame ? (gh + 30) : gh;
                front_to_back.push_back({
                    t.get(), t->scene_tree->node.x, t->scene_tree->node.y,
                    total_w, total_h, t->frame != nullptr,
                    !(t->is_fullscreen || t->is_maximized)
                });
                return;
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (!xw || !xw->xsurface || !xw->scene_tree) continue;
                if (&xw->scene_tree->node != node) continue;
                if (xw->is_closing || xw->workspace_id != active_ws ||
                    xw->state_machine.state() == WindowState::Minimized) {
                    return;
                }
                const int32_t gw = xw->xsurface->width;
                const int32_t gh = xw->xsurface->height;
                if (gw <= 0 || gh <= 0) return;
                const int32_t total_w = xw->frame ? (gw + 2) : gw;
                const int32_t total_h = xw->frame ? (gh + 30) : gh;
                front_to_back.push_back({
                    xw.get(), xw->scene_tree->node.x, xw->scene_tree->node.y,
                    total_w, total_h, xw->frame != nullptr,
                    !(xw->is_fullscreen || xw->is_maximized)
                });
                return;
            }
        };

        auto append_tree_front_to_back = [&](struct wlr_scene_tree* tree) {
            if (!tree || !tree->node.enabled) return;
            struct wlr_scene_node* child = nullptr;
            wl_list_for_each_reverse(child, &tree->children, link) {
                try_append_node(child);
            }
        };

        append_tree_front_to_back(m_scene_tree_fullscreen);
        if (struct wlr_scene_tree* ws_tree = WorkspaceManager::instance().get_workspace_scene_tree(active_ws)) {
            append_tree_front_to_back(ws_tree);
        }
        append_tree_front_to_back(m_scene_tree_normal);

        void* hit_ptr = nullptr;
        const uint32_t edges = tinexus::comp::detect_resize_edges_front_to_back(
            front_to_back, cx, cy, topmost_owner, topmost_non_window_occluder, hit_ptr);
        out_wrapper = static_cast<WindowWrapperBase*>(hit_ptr);
        return edges;
    }

} // namespace tinexus::comp
