// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::handle_request_set_selection(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_set_selection_listener);
        auto* event = static_cast<struct wlr_seat_request_set_selection_event*>(data);
        wlr_seat_set_selection(self->m_seat, event->source, event->serial);
        log::info("[Clipboard] Selection set on seat0 (source={}, serial={})",
                  static_cast<void*>(event->source), event->serial);
    }

void WlrootsBackend::handle_request_set_primary_selection(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_set_primary_selection_listener);
        auto* event = static_cast<struct wlr_seat_request_set_primary_selection_event*>(data);
        wlr_seat_set_primary_selection(self->m_seat, event->source, event->serial);
        log::info("[Clipboard] Primary selection set on seat0 (source={}, serial={})",
                  static_cast<void*>(event->source), event->serial);
    }

void WlrootsBackend::handle_request_start_drag(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_start_drag_listener);
        auto* event = static_cast<struct wlr_seat_request_start_drag_event*>(data);
        if (!self || !self->m_seat || !event || !event->drag) return;

        if (wlr_seat_validate_pointer_grab_serial(self->m_seat, event->origin, event->serial)) {
            log::info("[DnD] Starting pointer drag (origin={}, serial={})",
                      static_cast<void*>(event->origin), event->serial);
            wlr_seat_start_pointer_drag(self->m_seat, event->drag, event->serial);
        } else {
            log::warn("[DnD] Ignoring request_start_drag: invalid pointer grab serial {} (origin={})",
                      event->serial, static_cast<void*>(event->origin));
            if (event->drag->source) {
                wlr_data_source_destroy(event->drag->source);
            }
        }
    }

void WlrootsBackend::handle_start_drag(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_start_drag_listener);
        auto* drag = static_cast<struct wlr_drag*>(data);
        if (!self || !drag) return;
        self->m_drag_source_set_cursor = false;
        if (self->m_drag_destroy_listener.link.next) {
            wl_list_remove(&self->m_drag_destroy_listener.link);
            self->m_drag_destroy_listener.link.next = nullptr;
        }
        self->m_drag_destroy_listener.notify = [](struct wl_listener* l, void*) {
            WlrootsBackend* b = wl_container_of(l, b, m_drag_destroy_listener);
            if (b->m_drag_destroy_listener.link.next) {
                wl_list_remove(&b->m_drag_destroy_listener.link);
                b->m_drag_destroy_listener.link.next = nullptr;
            }
            b->m_drag_source_set_cursor = false;
            b->m_current_cursor_name = "default";
            b->apply_active_cursor_visual();
        };
        wl_signal_add(&drag->events.destroy, &self->m_drag_destroy_listener);
        if (drag->icon && self->m_drag_icons_tree) {
            wlr_scene_drag_icon_create(self->m_drag_icons_tree, drag->icon);
            wlr_scene_node_set_position(&self->m_drag_icons_tree->node,
                                        static_cast<int>(std::lround(self->m_cursor->x)),
                                        static_cast<int>(std::lround(self->m_cursor->y)));
            for (auto& out : self->m_outputs) {
                if (out && out->get_wlr_output()) {
                    wlr_output_schedule_frame(out->get_wlr_output());
                }
            }
            log::info("[DnD] Mounted drag icon at ({:.1f}, {:.1f})",
                      self->m_cursor->x, self->m_cursor->y);
        }
    }

} // namespace tinexus::comp
