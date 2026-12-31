// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::setup_foreign_toplevel_for_native(ToplevelWrapper* wrapper) {
        if (!wrapper) return;
        if (m_ext_foreign_toplevel_list && !wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->toplevel ? wrapper->toplevel->title : nullptr;
            ext_st.app_id = wrapper->toplevel ? wrapper->toplevel->app_id : nullptr;
            wrapper->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(m_ext_foreign_toplevel_list, &ext_st);
        }
        if (!m_foreign_toplevel_mgr || wrapper->foreign_handle) return;
        wrapper->foreign_handle = wlr_foreign_toplevel_handle_v1_create(m_foreign_toplevel_mgr);
        if (!wrapper->foreign_handle) return;

        if (wrapper->toplevel->title) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->toplevel->title);
        }
        if (wrapper->toplevel->app_id) {
            wlr_foreign_toplevel_handle_v1_set_app_id(wrapper->foreign_handle, wrapper->toplevel->app_id);
        }

        struct wlr_output* out = get_output_for_toplevel(wrapper);
        if (out) {
            wlr_foreign_toplevel_handle_v1_output_enter(wrapper->foreign_handle, out);
        }

        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, wrapper->is_maximized);
        wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, wrapper->is_fullscreen);
        wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle,
            wrapper->state_machine.state() == WindowState::Minimized);
        wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, m_active_toplevel == wrapper);

        wrapper->foreign_request_maximize.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_maximize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_maximized_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_maximized(w, ev ? ev->maximized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_maximize, &wrapper->foreign_request_maximize);

        wrapper->foreign_request_minimize.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_minimize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_minimized_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_minimized(w, ev ? ev->minimized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_minimize, &wrapper->foreign_request_minimize);

        wrapper->foreign_request_activate.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_activate);
            if (w && w->backend) w->backend->activate_wrapper_common(w);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_activate, &wrapper->foreign_request_activate);

        wrapper->foreign_request_fullscreen.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_fullscreen);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_fullscreen(w, ev ? ev->fullscreen : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_fullscreen, &wrapper->foreign_request_fullscreen);

        wrapper->foreign_request_close.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_close);
            if (!w || !w->toplevel || !w->backend) return;
            if (ToplevelWrapper* modal = w->backend->find_blocking_modal_descendant(w)) {
                log::info("[XDGDialog] Blocked foreign close request on parent with active modal child");
                w->backend->focus_toplevel(modal);
                return;
            }
            wlr_xdg_toplevel_send_close(w->toplevel);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_close, &wrapper->foreign_request_close);
    }

void WlrootsBackend::setup_foreign_toplevel_for_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper) return;
        if (m_ext_foreign_toplevel_list && !wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->xsurface ? wrapper->xsurface->title : nullptr;
            ext_st.app_id = wrapper->xsurface ? wrapper->xsurface->c_class : nullptr;
            wrapper->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(m_ext_foreign_toplevel_list, &ext_st);
        }
        if (!m_foreign_toplevel_mgr || wrapper->foreign_handle) return;
        wrapper->foreign_handle = wlr_foreign_toplevel_handle_v1_create(m_foreign_toplevel_mgr);
        if (!wrapper->foreign_handle) return;

        if (wrapper->xsurface->title) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->xsurface->title);
        }
        if (wrapper->xsurface->c_class) {
            wlr_foreign_toplevel_handle_v1_set_app_id(wrapper->foreign_handle, wrapper->xsurface->c_class);
        }

        struct wlr_output* out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
        if (out) {
            wlr_foreign_toplevel_handle_v1_output_enter(wrapper->foreign_handle, out);
        }

        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, wrapper->is_maximized);
        wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, wrapper->is_fullscreen);
        wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle,
            wrapper->state_machine.state() == WindowState::Minimized);
        wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, m_active_xwayland == wrapper);

        wrapper->foreign_request_maximize.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_maximize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_maximized_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_maximized(w, ev ? ev->maximized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_maximize, &wrapper->foreign_request_maximize);

        wrapper->foreign_request_minimize.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_minimize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_minimized_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_minimized(w, ev ? ev->minimized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_minimize, &wrapper->foreign_request_minimize);

        wrapper->foreign_request_activate.notify = [](struct wl_listener* l, void* /*data*/) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_activate);
            if (w && w->backend) w->backend->activate_wrapper_common(w);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_activate, &wrapper->foreign_request_activate);

        wrapper->foreign_request_fullscreen.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_fullscreen);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_fullscreen(w, ev ? ev->fullscreen : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_fullscreen, &wrapper->foreign_request_fullscreen);

        wrapper->foreign_request_close.notify = [](struct wl_listener* l, void* /*data*/) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_close);
            if (w && w->xsurface) wlr_xwayland_surface_close(w->xsurface);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_close, &wrapper->foreign_request_close);
    }

void WlrootsBackend::cleanup_foreign_toplevel_native(ToplevelWrapper* wrapper) {
        if (!wrapper) return;
        if (wrapper->ext_foreign_handle) {
            wlr_ext_foreign_toplevel_handle_v1_destroy(wrapper->ext_foreign_handle);
            wrapper->ext_foreign_handle = nullptr;
        }
        if (!wrapper->foreign_handle) return;
        if (wrapper->foreign_request_maximize.link.next) { wl_list_remove(&wrapper->foreign_request_maximize.link); wrapper->foreign_request_maximize.link.next = nullptr; }
        if (wrapper->foreign_request_minimize.link.next) { wl_list_remove(&wrapper->foreign_request_minimize.link); wrapper->foreign_request_minimize.link.next = nullptr; }
        if (wrapper->foreign_request_activate.link.next) { wl_list_remove(&wrapper->foreign_request_activate.link); wrapper->foreign_request_activate.link.next = nullptr; }
        if (wrapper->foreign_request_fullscreen.link.next) { wl_list_remove(&wrapper->foreign_request_fullscreen.link); wrapper->foreign_request_fullscreen.link.next = nullptr; }
        if (wrapper->foreign_request_close.link.next) { wl_list_remove(&wrapper->foreign_request_close.link); wrapper->foreign_request_close.link.next = nullptr; }
        wlr_foreign_toplevel_handle_v1_destroy(wrapper->foreign_handle);
        wrapper->foreign_handle = nullptr;
    }

void WlrootsBackend::cleanup_foreign_toplevel_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper) return;
        if (wrapper->ext_foreign_handle) {
            wlr_ext_foreign_toplevel_handle_v1_destroy(wrapper->ext_foreign_handle);
            wrapper->ext_foreign_handle = nullptr;
        }
        if (!wrapper->foreign_handle) return;
        if (wrapper->foreign_request_maximize.link.next) { wl_list_remove(&wrapper->foreign_request_maximize.link); wrapper->foreign_request_maximize.link.next = nullptr; }
        if (wrapper->foreign_request_minimize.link.next) { wl_list_remove(&wrapper->foreign_request_minimize.link); wrapper->foreign_request_minimize.link.next = nullptr; }
        if (wrapper->foreign_request_activate.link.next) { wl_list_remove(&wrapper->foreign_request_activate.link); wrapper->foreign_request_activate.link.next = nullptr; }
        if (wrapper->foreign_request_fullscreen.link.next) { wl_list_remove(&wrapper->foreign_request_fullscreen.link); wrapper->foreign_request_fullscreen.link.next = nullptr; }
        if (wrapper->foreign_request_close.link.next) { wl_list_remove(&wrapper->foreign_request_close.link); wrapper->foreign_request_close.link.next = nullptr; }
        wlr_foreign_toplevel_handle_v1_destroy(wrapper->foreign_handle);
        wrapper->foreign_handle = nullptr;
    }

} // namespace tinexus::comp
