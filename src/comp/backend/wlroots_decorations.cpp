// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::request_move(void* wrapper) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) begin_interactive_move(w);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) begin_xwayland_interactive_move(w);
        }
    }

void WlrootsBackend::request_resize(void* wrapper, uint32_t edges) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) begin_interactive_resize(w, edges);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) begin_xwayland_interactive_resize(w, edges);
        }
    }

void WlrootsBackend::request_maximize(void* wrapper, bool maximize) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) toplevel_set_maximized(w, maximize);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) xwayland_set_maximized(w, maximize);
        }
    }

void WlrootsBackend::request_minimize(void* wrapper, bool minimize) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) toplevel_set_minimized(w, minimize);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) xwayland_set_minimized(w, minimize);
        }
    }

void WlrootsBackend::request_close(void* wrapper) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            close_toplevel_with_fade(static_cast<ToplevelWrapper*>(wrapper));
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            close_xwayland_with_fade(static_cast<XwaylandWrapper*>(wrapper));
        }
    }

bool WlrootsBackend::is_window_maximized(void* wrapper) const {
        auto* base = static_cast<const WindowWrapperBase*>(wrapper);
        if (!base) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<const ToplevelWrapper*>(wrapper);
            return w ? w->is_maximized : false;
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<const XwaylandWrapper*>(wrapper);
            return w ? w->is_maximized : false;
        }
        return false;
    }

void WlrootsBackend::on_decoration_mode_changed(struct wlr_xdg_toplevel* toplevel) {
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel == toplevel) {
                ensure_decoration_mode(w.get());
                break;
            }
        }
    }

void WlrootsBackend::attach_ssd_frame(ToplevelWrapper* wrapper) {
        if (!wrapper || wrapper->frame || !wrapper->toplevel || !wrapper->scene_tree) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;

        struct wlr_scene_tree* parent_tree = nullptr;
        if (wrapper->workspace_id > 0) {
            parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        }
        if (!parent_tree) parent_tree = m_scene_tree_normal;

        TinexusWindowFrame* frame = TinexusDecorationManager::instance().create_frame(toplevel, parent_tree);
        if (!frame || !frame->frame_tree || !frame->client_tree) return;

        // Position root frame tree at current window position
        int cur_x = wrapper->scene_tree->node.x;
        int cur_y = wrapper->scene_tree->node.y;
        wlr_scene_node_set_position(&frame->frame_tree->node, cur_x, cur_y);

        // Reparent client surface scene tree to frame->client_tree
        auto* client_scene = static_cast<struct wlr_scene_tree*>(toplevel->base->data);
        if (client_scene) {
            wlr_scene_node_reparent(&client_scene->node, frame->client_tree);
            wlr_scene_node_set_position(&client_scene->node, 0, 0);
        }

        wrapper->frame = frame;
        wrapper->scene_tree = frame->frame_tree;

        int32_t w = toplevel->base->current.geometry.width;
        int32_t h = toplevel->base->current.geometry.height;
        if (w > 0 && h > 0) {
            frame->update_geometry(w, h);
        }

        log::info("[Decoration] Attached Tinexus SSD frame to toplevel {} (app_id='{}')",
                  static_cast<void*>(toplevel), toplevel->app_id ? toplevel->app_id : "unknown");
    }

void WlrootsBackend::detach_ssd_frame(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->frame || !wrapper->toplevel) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;

        auto* client_scene = static_cast<struct wlr_scene_tree*>(toplevel->base->data);
        if (client_scene) {
            int cur_x = wrapper->frame->frame_tree->node.x;
            int cur_y = wrapper->frame->frame_tree->node.y;
            struct wlr_scene_tree* parent_tree = nullptr;
            if (wrapper->workspace_id > 0) {
                parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
            }
            if (!parent_tree) parent_tree = m_scene_tree_normal;

            wlr_scene_node_reparent(&client_scene->node, parent_tree);
            wlr_scene_node_set_position(&client_scene->node, cur_x, cur_y);
            wrapper->scene_tree = client_scene;
        }

        TinexusDecorationManager::instance().destroy_frame(toplevel);
        wrapper->frame = nullptr;

        log::info("[Decoration] Detached Tinexus SSD frame from toplevel {} (app_id='{}')",
                  static_cast<void*>(toplevel), toplevel->app_id ? toplevel->app_id : "unknown");
    }

void WlrootsBackend::attach_xwayland_ssd_frame(XwaylandWrapper* wrapper) {
        if (!wrapper || wrapper->frame || !wrapper->xsurface || !wrapper->scene_tree) return;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;

        struct wlr_scene_tree* parent_tree = nullptr;
        if (wrapper->workspace_id > 0) {
            parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        }
        if (!parent_tree) parent_tree = m_scene_tree_normal;

        TinexusWindowFrame* frame = TinexusDecorationManager::instance().create_xwayland_frame(xsurface, parent_tree);
        if (!frame || !frame->frame_tree || !frame->client_tree) return;

        // Position root frame tree at current window position
        int cur_x = wrapper->scene_tree->node.x;
        int cur_y = wrapper->scene_tree->node.y;
        wlr_scene_node_set_position(&frame->frame_tree->node, cur_x, cur_y);

        // Reparent client surface scene tree to frame->client_tree
        struct wlr_scene_tree* client_scene = wrapper->client_scene_tree;
        if (!client_scene) return;
        wlr_scene_node_reparent(&client_scene->node, frame->client_tree);
        wlr_scene_node_set_position(&client_scene->node, 0, 0);

        wrapper->frame = frame;
        wrapper->scene_tree = frame->frame_tree;

        int32_t w = xsurface->width > 0 ? xsurface->width : 800;
        int32_t h = xsurface->height > 0 ? xsurface->height : 600;
        frame->update_geometry(w, h);

        log::info("[Decoration] Attached Tinexus SSD frame to XWayland surface {} (class='{}', title='{}')",
                  static_cast<void*>(xsurface),
                  xsurface->c_class ? xsurface->c_class : "unknown",
                  xsurface->title ? xsurface->title : "");
    }

void WlrootsBackend::detach_xwayland_ssd_frame(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->frame || !wrapper->xsurface) return;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;

        struct wlr_scene_tree* client_scene = wrapper->client_scene_tree;
        if (client_scene && wrapper->frame->frame_tree) {
            int cur_x = wrapper->frame->frame_tree->node.x;
            int cur_y = wrapper->frame->frame_tree->node.y;
            struct wlr_scene_tree* parent_tree = nullptr;
            if (wrapper->workspace_id > 0) {
                parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
            }
            if (!parent_tree) parent_tree = m_scene_tree_normal;

            wlr_scene_node_reparent(&client_scene->node, parent_tree);
            wlr_scene_node_set_position(&client_scene->node, cur_x, cur_y);
            wrapper->scene_tree = client_scene;
        } else {
            // Client subsurface tree was already destroyed by wlroots on wl_surface destroy.
            wrapper->scene_tree = nullptr;
        }

        TinexusDecorationManager::instance().destroy_xwayland_frame(xsurface);
        wrapper->frame = nullptr;

        log::info("[Decoration] Detached Tinexus SSD frame from XWayland surface {} (class='{}')",
                  static_cast<void*>(xsurface),
                  xsurface->c_class ? xsurface->c_class : "unknown");
    }

void WlrootsBackend::ensure_decoration_mode(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        const char* app_id = toplevel->app_id;

        bool is_native = TinexusDecorationManager::is_native_csd_app(app_id);
        bool is_browser_csd_default = TinexusDecorationManager::is_default_csd_browser(app_id);
        bool client_wants_csd = TinexusDecorationManager::instance().client_wants_csd(toplevel);
        bool client_wants_ssd = TinexusDecorationManager::instance().client_wants_ssd(toplevel);

        bool should_have_ssd = false;
        // 1. Native Tinexus apps or clients that explicitly negotiated CLIENT_SIDE
        //    must NEVER have an SSD frame.
        if (is_native || client_wants_csd) {
            should_have_ssd = false;
        } else if (client_wants_ssd) {
            // 2. Client (including browsers with system title bar enabled) explicitly
            //    requested SERVER_SIDE via zxdg_decoration_manager_v1.
            should_have_ssd = true;
        } else if (is_browser_csd_default) {
            // 3. External browsers expressing no preference draw their own CSD tab bar.
            should_have_ssd = false;
        } else {
            // 4. Client genuinely advertised no preference at all or lacks decoration protocol (e.g. foot, mpv) -> attach SSD
            should_have_ssd = true;
        }

        if (should_have_ssd && !wrapper->frame) {
            attach_ssd_frame(wrapper);
        } else if (!should_have_ssd && wrapper->frame) {
            // Immediately detach any pre-existing or stale SSD frame if mode resolved to CLIENT_SIDE
            detach_ssd_frame(wrapper);
        }
    }

} // namespace tinexus::comp
