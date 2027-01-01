// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::handle_toplevel_set_app_id(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_app_id);
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        log::info("[XDGShell] toplevel set_app_id: app_id='{}'", app_id);
        if (wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->toplevel->title;
            ext_st.app_id = wrapper->toplevel->app_id;
            wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
        }
        wrapper->backend->ensure_decoration_mode(wrapper);

        bool is_launcher = (std::string(app_id) == "tinexus-launcher" ||
                            std::string(app_id) == "launcher" ||
                            std::string(app_id) == tinexus::common::dbus::service::Launcher);
        if (is_launcher && wrapper->scene_tree && wrapper->backend && wrapper->backend->m_scene_tree_top) {
            wlr_scene_node_reparent(&wrapper->scene_tree->node, wrapper->backend->m_scene_tree_top);
            WorkspaceManager::instance().remove_window_from_workspace(
                reinterpret_cast<uint64_t>(wrapper));
            wrapper->backend->position_launcher_toplevel(wrapper, 640);
        } else if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
    }

void WlrootsBackend::handle_toplevel_set_title(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_title);
        if (!wrapper || !wrapper->toplevel) return;
        const char* title = wrapper->toplevel->title ? wrapper->toplevel->title : "";
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, title);
        }
        if (wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = title;
            ext_st.app_id = wrapper->toplevel->app_id;
            wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
        }
        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        std::string title_str = *title ? std::string(title) : app_id_str;
        WorkspaceManager::instance().update_fullscreen_space_label(
            reinterpret_cast<uint64_t>(wrapper), title_str);
        if (TinexusServer::instance()) {
            if (wrapper->backend && wrapper->backend->m_active_toplevel == wrapper) {
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            } else {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_new_xdg_toplevel(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_xdg_surface_listener);
        auto* xdg_toplevel = static_cast<struct wlr_xdg_toplevel*>(data);
        if (!self || !xdg_toplevel || !xdg_toplevel->base || !xdg_toplevel->base->surface) {
            log::warn("[XDGShell] Ignoring null xdg_toplevel or uninitialized base surface");
            return;
        }

        log::info("[XDGShell] New XDG toplevel surface created (app_id='{}')",
                  xdg_toplevel->app_id ? xdg_toplevel->app_id : "unknown");

        auto wrapper = std::make_unique<ToplevelWrapper>();
        wrapper->toplevel = xdg_toplevel;
        wrapper->backend  = self;

        // Bug 2: Register surface with SurfaceManager to track lifecycle
        pid_t client_pid = -1;
        if (xdg_toplevel->base && xdg_toplevel->base->resource) {
            struct wl_client* client = wl_resource_get_client(xdg_toplevel->base->resource);
            if (client) {
                wl_client_get_credentials(client, &client_pid, nullptr, nullptr);
            }
        }
        wrapper->surface_id = SurfaceManager::instance().create_surface(
            client_pid,
            xdg_toplevel->app_id ? xdg_toplevel->app_id : ""
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::XdgToplevel);

        bool is_launcher = (xdg_toplevel->app_id &&
            (std::string(xdg_toplevel->app_id) == "tinexus-launcher" ||
             std::string(xdg_toplevel->app_id) == "launcher" ||
             std::string(xdg_toplevel->app_id) == tinexus::common::dbus::service::Launcher));

        // Assign to currently active workspace
        auto& ws_mgr = WorkspaceManager::instance();
        wrapper->workspace_id = ws_mgr.active_workspace_id();
        struct wlr_scene_tree* parent_tree = is_launcher ? self->m_scene_tree_top : ws_mgr.get_workspace_scene_tree(wrapper->workspace_id);
        if (!parent_tree) {
            parent_tree = is_launcher ? self->m_scene_tree_top : self->m_scene_tree_normal;
        }
        if (!parent_tree) {
            parent_tree = &self->m_scene->tree;
        }

        wrapper->scene_tree = wlr_scene_xdg_surface_create(parent_tree, xdg_toplevel->base);
        if (!wrapper->scene_tree) {
            log::error("[XDGShell] Failed to create scene tree node for toplevel!");
            return;
        }
        xdg_toplevel->base->data = wrapper->scene_tree;
        wrapper->frame = nullptr;

        if (!is_launcher) {
            ws_mgr.add_window_to_workspace(wrapper->workspace_id, reinterpret_cast<uint64_t>(wrapper.get()));
        }

        // Position window cleanly inside preferred spawn output's work area
        if (is_launcher) {
            self->position_launcher_toplevel(wrapper.get(), 640);
        } else {
            struct wlr_output* spawn_out = self->get_preferred_spawn_output();
            if (spawn_out) {
                set_wrapper_assigned_output(wrapper.get(), spawn_out);
            }
        }

        // map fires when the surface first attaches a buffer (i.e. is ready to show)
        wrapper->map.notify = handle_toplevel_map;
        wl_signal_add(&xdg_toplevel->base->surface->events.map, &wrapper->map);

        // unmap fires if the client unmaps without destroying the toplevel
        wrapper->unmap.notify = handle_toplevel_unmap;
        wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &wrapper->unmap);

        // commit fires on client commits (needed to send configure on initial_commit)
        wrapper->commit.notify = handle_toplevel_commit;
        wl_signal_add(&xdg_toplevel->base->surface->events.commit, &wrapper->commit);

        // set_app_id fires when the client updates or initializes its app_id
        wrapper->set_app_id.notify = handle_toplevel_set_app_id;
        wl_signal_add(&xdg_toplevel->events.set_app_id, &wrapper->set_app_id);

        // set_title fires when the client updates its window title
        wrapper->set_title.notify = handle_toplevel_set_title;
        wl_signal_add(&xdg_toplevel->events.set_title, &wrapper->set_title);

        // set_parent fires when toplevel updates or links to parent window
        wrapper->set_parent.notify = handle_toplevel_set_parent;
        wl_signal_add(&xdg_toplevel->events.set_parent, &wrapper->set_parent);

        if (struct wlr_xdg_dialog_v1* existing_dlg = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(xdg_toplevel)) {
            self->attach_xdg_dialog(wrapper.get(), existing_dlg);
        }

        // destroy — clean up our wrapper
        wrapper->destroy.notify = handle_toplevel_destroy;
        wl_signal_add(&xdg_toplevel->events.destroy, &wrapper->destroy);

        // State request listeners
        wrapper->request_maximize.notify = handle_toplevel_request_maximize;
        wl_signal_add(&xdg_toplevel->events.request_maximize, &wrapper->request_maximize);

        wrapper->request_fullscreen.notify = handle_toplevel_request_fullscreen;
        wl_signal_add(&xdg_toplevel->events.request_fullscreen, &wrapper->request_fullscreen);

        wrapper->request_minimize.notify = handle_toplevel_request_minimize;
        wl_signal_add(&xdg_toplevel->events.request_minimize, &wrapper->request_minimize);

        wrapper->request_move.notify = handle_toplevel_request_move;
        wl_signal_add(&xdg_toplevel->events.request_move, &wrapper->request_move);

        wrapper->request_resize.notify = handle_toplevel_request_resize;
        wl_signal_add(&xdg_toplevel->events.request_resize, &wrapper->request_resize);

        self->m_toplevels.push_back(std::move(wrapper));
    }

void WlrootsBackend::handle_popup_commit(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, commit);
        if (wrapper->popup && wrapper->popup->base && wrapper->popup->base->initial_commit) {
            if (wrapper->backend) {
                wrapper->backend->unconstrain_popup(wrapper->popup);
            }
            log::info("[XDGShell] Initial commit for popup: popup={} base_surface={} — scheduling configure",
                      static_cast<void*>(wrapper->popup),
                      static_cast<void*>(wrapper->popup->base->surface));
            wlr_xdg_surface_schedule_configure(wrapper->popup->base);
        }
        if (wrapper->scene_tree && wrapper->backend && wrapper->backend->m_active_toplevel) {
            if (wrapper->backend->m_active_toplevel->opacity < 1.0) {
                double op = wrapper->backend->m_active_toplevel->opacity;
                wlr_scene_node_for_each_buffer(&wrapper->scene_tree->node, set_buffer_opacity, &op);
            }
        }
    }

void WlrootsBackend::handle_popup_reposition(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, reposition);
        if (wrapper->popup && is_xdg_surface_initialized(wrapper->popup->base)) {
            if (wrapper->backend) {
                wrapper->backend->unconstrain_popup(wrapper->popup);
            }
            log::debug("[XDGShell] Popup reposition requested: popup={} base_surface={} — scheduling configure",
                       static_cast<void*>(wrapper->popup),
                       static_cast<void*>(wrapper->popup->base->surface));
            wlr_xdg_surface_schedule_configure(wrapper->popup->base);
        }
    }

void WlrootsBackend::handle_popup_destroy(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        log::info("[XDGShell] Popup destroyed: wrapper={} popup={} base_surface={}",
                  static_cast<void*>(wrapper),
                  static_cast<void*>(wrapper->popup),
                  static_cast<void*>(wrapper->popup && wrapper->popup->base ? wrapper->popup->base->surface : nullptr));

        if (wrapper->commit.link.next) {
            wl_list_remove(&wrapper->commit.link);
            wrapper->commit.link.next = nullptr;
        }
        if (wrapper->reposition.link.next) {
            wl_list_remove(&wrapper->reposition.link);
            wrapper->reposition.link.next = nullptr;
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (wrapper->backend) {
            auto it = std::find(wrapper->backend->m_popups.begin(), wrapper->backend->m_popups.end(), wrapper);
            if (it != wrapper->backend->m_popups.end()) {
                wrapper->backend->m_popups.erase(it);
            }
        }

        delete wrapper;
    }

void WlrootsBackend::handle_new_xdg_popup(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_xdg_popup_listener);
        auto* xdg_popup = static_cast<struct wlr_xdg_popup*>(data);
        if (!xdg_popup || !xdg_popup->base || !xdg_popup->base->surface) {
            log::warn("[XDGShell] Received invalid or null xdg_popup; ignoring");
            return;
        }

        // Circular parentage / self-parenting guard
        if (xdg_popup->parent == xdg_popup->base->surface) {
            log::error("[XDGShell] Circular popup hierarchy detected: popup is its own parent!");
            return;
        }

        log::info("[XDGShell] New XDG popup created: popup={} parent_surface={} base_surface={}",
                  static_cast<void*>(xdg_popup),
                  static_cast<void*>(xdg_popup->parent),
                  static_cast<void*>(xdg_popup->base ? xdg_popup->base->surface : nullptr));

        struct wlr_xdg_surface* parent_xdg = wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
        struct wlr_scene_tree* parent_tree = nullptr;

        if (parent_xdg && parent_xdg->data) {
            parent_tree = static_cast<struct wlr_scene_tree*>(parent_xdg->data);
        } else {
            struct wlr_layer_surface_v1* parent_layer = wlr_layer_surface_v1_try_from_wlr_surface(xdg_popup->parent);
            if (parent_layer && parent_layer->data) {
                parent_tree = static_cast<struct wlr_scene_tree*>(parent_layer->data);
            }
        }

        if (!parent_tree) {
            log::warn("[XDGShell] Could not determine popup parent scene tree; attaching to dedicated popup layer");
            parent_tree = self->m_scene_tree_popup ? self->m_scene_tree_popup : (self->m_scene_tree_top ? self->m_scene_tree_top : self->m_scene_tree_normal);
        }

        struct wlr_scene_tree* scene_tree = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);
        if (!scene_tree) {
            log::error("[XDGShell] wlr_scene_xdg_surface_create failed for popup");
            return;
        }

        xdg_popup->base->data = scene_tree;

        auto* wrapper = new PopupWrapper();
        wrapper->popup = xdg_popup;
        wrapper->scene_tree = scene_tree;
        wrapper->backend = self;
        self->m_popups.push_back(wrapper);

        wrapper->commit.notify = handle_popup_commit;
        wl_signal_add(&xdg_popup->base->surface->events.commit, &wrapper->commit);

        wrapper->destroy.notify = handle_popup_destroy;
        wl_signal_add(&xdg_popup->events.destroy, &wrapper->destroy);

        wrapper->reposition.notify = handle_popup_reposition;
        wl_signal_add(&xdg_popup->events.reposition, &wrapper->reposition);
    }

void WlrootsBackend::handle_toplevel_map(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, map);
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->surface) {
            return;
        }
        struct wlr_surface* surface = wrapper->toplevel->base->surface;
        wrapper->close_diffusion_triggered = false;
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        log::info("[XDGShell] Toplevel mapped — app_id='{}' surface={}",
                  app_id, static_cast<void*>(surface));
        if (wrapper->backend) {
            wrapper->backend->dismiss_splash_curtain("xdg-toplevel");
        }

        // Initialize state machine with initial mapped position and geometry
        int32_t init_w = wrapper->toplevel->base->current.geometry.width;
        int32_t init_h = wrapper->toplevel->base->current.geometry.height;
        if (init_w <= 0) init_w = 800;
        if (init_h <= 0) init_h = 600;

        bool is_launcher = (std::string(app_id) == "tinexus-launcher" ||
                            std::string(app_id) == "launcher" ||
                            std::string(app_id) == tinexus::common::dbus::service::Launcher);
        if (is_launcher) {
            if (wrapper->scene_tree && wrapper->backend && wrapper->backend->m_scene_tree_top) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, wrapper->backend->m_scene_tree_top);
                WorkspaceManager::instance().remove_window_from_workspace(
                    reinterpret_cast<uint64_t>(wrapper));
                if (wrapper->backend->m_is_locked) {
                    wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
                }
            }
            if (wrapper->backend) {
                wrapper->backend->position_launcher_toplevel(wrapper, init_w);
            }
            int cx = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
            int cy = wrapper->scene_tree ? wrapper->scene_tree->node.y : 32;
            wrapper->state_machine.update_floating_geometry(cx, cy, init_w, init_h);
        } else {
            auto* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
            if (!out && wrapper->backend) {
                out = wrapper->backend->get_output_for_toplevel(wrapper);
            }
            if (out && wrapper->backend) {
                set_wrapper_assigned_output(wrapper, out);
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0 && wrapper->scene_tree) {
                    if (!wrapper->is_maximized && !wrapper->is_fullscreen &&
                        wrapper->state_machine.snap_mode() == SnapMode::None) {
                        bool placed_on_parent = false;
                        if (wrapper->toplevel && wrapper->toplevel->parent) {
                            for (const auto& candidate : wrapper->backend->m_toplevels) {
                                if (!candidate || candidate.get() == wrapper || !candidate->scene_tree ||
                                    !candidate->toplevel || !candidate->toplevel->base ||
                                    !candidate->toplevel->base->surface || !candidate->toplevel->base->surface->mapped) {
                                    continue;
                                }
                                if (candidate->toplevel == wrapper->toplevel->parent) {
                                    const auto& cg = candidate->state_machine.geometry().current_geom;
                                    int32_t pw = cg.width;
                                    int32_t ph = cg.height;
                                    if (pw <= 0 || ph <= 0) {
                                        const struct wlr_box& pbox = candidate->toplevel->base->geometry;
                                        if (pw <= 0) pw = pbox.width;
                                        if (ph <= 0) ph = pbox.height;
                                    }
                                    const int32_t px = candidate->scene_tree->node.x;
                                    const int32_t py = candidate->scene_tree->node.y;
                                    int32_t cx = px + (pw - init_w) / 2;
                                    int32_t cy = py + (ph - init_h) / 2;
                                    const int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                                    const int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                                    cx = std::clamp(cx, wa.x, std::max(wa.x, max_x));
                                    cy = std::clamp(cy, wa.y, std::max(wa.y, max_y));
                                    wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
                                    placed_on_parent = true;
                                    break;
                                }
                            }
                        }
                        if (!placed_on_parent) {
                            const auto [cx, cy] = wrapper->backend->compute_cascade_position(
                                out, init_w, init_h, wrapper->workspace_id, wrapper);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
                        }
                    } else {
                        int32_t cur_x = wrapper->scene_tree->node.x;
                        int32_t cur_y = wrapper->scene_tree->node.y;
                        int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                        int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                        cur_x = std::clamp(cur_x, wa.x, std::max(wa.x, max_x));
                        cur_y = std::clamp(cur_y, wa.y, std::max(wa.y, max_y));
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, cur_x, cur_y);
                    }
                }
            }
            if (!wrapper->is_maximized && !wrapper->is_fullscreen &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree ? wrapper->scene_tree->node.x : 0,
                    wrapper->scene_tree ? wrapper->scene_tree->node.y : 0,
                    init_w,
                    init_h
                );
            }
        }
        auto* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out && wrapper->backend) {
            out = wrapper->backend->get_output_for_toplevel(wrapper);
        }
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            wlr_fractional_scale_v1_notify_scale(surface, out->scale);
        }

        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        const bool is_transient = (wrapper->toplevel->parent != nullptr);
        const bool diffusion_eligible = !is_launcher && !is_transient &&
                                    !wrapper->is_fullscreen &&
                                    !wrapper->backend->m_is_locked &&
                                    wrapper->backend->matches_pending_launch(app_id_str);
        const uint32_t launch_target_ws = (!is_launcher && !is_transient && !wrapper->is_fullscreen && wrapper->backend)
            ? wrapper->backend->take_pending_launch_workspace(app_id_str)
            : 0;
        if (!is_launcher && wrapper->backend) {
            wrapper->backend->clear_pending_launch_for_app(app_id_str);
        }
        bool launched_in_bg_ws = false;
        const bool launched_from_overview = (launch_target_ws > 0);
        if (launch_target_ws > 0 && wrapper->backend && wrapper->scene_tree) {
            auto& ws_mgr = WorkspaceManager::instance();
            const Workspace* target_ws = ws_mgr.get_workspace(launch_target_ws);
            struct wlr_scene_tree* target_tree = ws_mgr.get_workspace_scene_tree(launch_target_ws);
            if (target_ws && target_ws->kind == WorkspaceKind::Desktop && target_tree) {
                if (wrapper->workspace_id != launch_target_ws) {
                    wrapper->workspace_id = launch_target_ws;
                    wrapper->restore_workspace_id = launch_target_ws;
                    ws_mgr.add_window_to_workspace(launch_target_ws, reinterpret_cast<uint64_t>(wrapper));
                    wrapper->backend->restore_window_node(wrapper->scene_tree, launch_target_ws);
                    wlr_scene_node_set_enabled(&target_tree->node,
                                               target_ws->is_active || ws_mgr.has_active_animation());
                    log::info("[Workspace] Routed newly mapped native toplevel '{}' directly to workspace {}",
                              app_id_str, launch_target_ws);
                }
                launched_in_bg_ws = (launch_target_ws != ws_mgr.active_workspace_id());
            }
        }
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_started(app_id_str);
        }

        if (wrapper->is_fullscreen) {
            if (WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper)) == 0) {
                wrapper->is_fullscreen = false;
                wrapper->backend->toplevel_set_fullscreen(wrapper, true);
            } else {
                OutputGeometry out_geom = wrapper->backend->get_output_geometry(out);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, out_geom.global_x, out_geom.global_y);
            }
        } else if (wrapper->toplevel && wrapper->scene_tree && !wrapper->backend->m_is_locked && !is_launcher) {
            const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            const int32_t total_w = init_w + (wrapper->frame ? 2 : 0);
            const int32_t total_h = init_h + (wrapper->frame ? 30 : 0);
            const int32_t geom_x = (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0)
                ? wrapper->toplevel->base->current.geometry.x : 0;
            const int32_t geom_y = (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0)
                ? wrapper->toplevel->base->current.geometry.y : 0;
            if (launched_in_bg_ws || launched_from_overview) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(init_w, init_h);
                }
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                wrapper->opacity = 1.0;
            } else {
            bool started_diffusion = false;
            bool deferred_max_diffusion = false;
            if (diffusion_eligible && out && wrapper->backend) {
                if (wrapper->is_maximized) {
                    const WorkArea wa = wrapper->backend->get_output_work_area(out);
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    int32_t buf_w = init_w;
                    int32_t buf_h = init_h;
                    get_scene_tree_max_buffer_size(wrapper->scene_tree, buf_w, buf_h);
                    const bool size_ready = (wa.width > 0 && wa.height > 0 &&
                                             std::abs(init_w - client_wa.width) <= 2 &&
                                             std::abs(init_h - client_wa.height) <= 2 &&
                                             std::abs(buf_w - client_wa.width) <= 2 &&
                                             std::abs(buf_h - client_wa.height) <= 2);
                    if (size_ready) {
                        AnimationManager::instance().cancel_animation(anim_id);
                        if (wrapper->frame) {
                            wrapper->frame->update_geometry(init_w, init_h);
                        }
                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, wa.x, wa.y);
                        const DiffusionRect max_rect{
                            static_cast<double>(wa.x),
                            static_cast<double>(wa.y),
                            static_cast<double>(wa.width),
                            static_cast<double>(wa.height)
                        };
                        started_diffusion = wrapper->backend->start_diffusion_open_animation(
                            anim_id, wrapper->scene_tree, out, max_rect, DiffusionPadding{}, geom_x, geom_y, false);
                    } else if (wa.width > 0 && wa.height > 0) {
                        wrapper->backend->defer_maximized_diffusion(
                            anim_id, wrapper->scene_tree, out, wa, client_wa, false);
                        deferred_max_diffusion = true;
                        started_diffusion = true;
                    }
                } else {
                    if (wrapper->frame) {
                        wrapper->frame->update_geometry(init_w, init_h);
                    }
                    const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                             wrapper->frame->shadow_tree->node.enabled);
                    const DiffusionPadding pad = has_shadow
                        ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowTop),
                                       static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowBottom)}
                        : DiffusionPadding{};
                    const DiffusionRect win_rect{
                        static_cast<double>(wrapper->scene_tree->node.x + geom_x),
                        static_cast<double>(wrapper->scene_tree->node.y + geom_y),
                        static_cast<double>(total_w),
                        static_cast<double>(total_h)
                    };
                    started_diffusion = wrapper->backend->start_diffusion_open_animation(
                        anim_id, wrapper->scene_tree, out, win_rect, pad, geom_x, geom_y, false);
                }
            }
            (void)deferred_max_diffusion;
            if (!started_diffusion) {
                const int32_t target_x = wrapper->scene_tree->node.x;
                const int32_t target_y = wrapper->scene_tree->node.y;
                constexpr double kStartScale = 0.94;
                constexpr int32_t kOpenLiftPx = 10;
                const int32_t init_ox = static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t init_oy = static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));

                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x + init_ox, target_y + kOpenLiftPx + init_oy);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Open,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.250,
                    .start_geom = {target_x, target_y + kOpenLiftPx, total_w, total_h},
                    .target_geom = {target_x, target_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [total_w, total_h](const WindowAnimation& a) {
                        auto* w = static_cast<ToplevelWrapper*>(a.target_handle);
                        if (!w || !w->scene_tree) return;
                        const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                        const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                        wlr_scene_node_set_position(&w->scene_tree->node, a.current_geom.x + ox, a.current_geom.y + oy);
                        apply_window_visual_transform(w->scene_tree, w->frame, a.current_scale, a.current_opacity);
                        w->opacity = a.current_opacity;
                    },
                    .on_complete = [target_x, target_y](const WindowAnimation& a) {
                        auto* w = static_cast<ToplevelWrapper*>(a.target_handle);
                        if (!w || !w->scene_tree) return;
                        wlr_scene_node_set_position(&w->scene_tree->node, target_x, target_y);
                        apply_window_visual_transform(w->scene_tree, w->frame, 1.0, 1.0);
                        w->opacity = 1.0;
                    }
                });
            }
            }
        }

        if (!is_launcher && wrapper->backend && wrapper->backend->m_foreign_toplevel_mgr && !wrapper->foreign_handle) {
            wrapper->backend->setup_foreign_toplevel_for_native(wrapper);
        }

        if (wrapper->backend && wrapper->toplevel && wrapper->toplevel->parent) {
            log::info("[XDGDialog] set_parent app_id='{}' -> parent_app_id='{}' modal={}",
                      wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                      wrapper->toplevel->parent->app_id ? wrapper->toplevel->parent->app_id : "unknown",
                      is_toplevel_modal(wrapper));
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, wrapper->toplevel->parent, nullptr);
            if (!launched_in_bg_ws && !launched_from_overview && is_toplevel_mapped_live(wrapper)) {
                wrapper->backend->raise_family_above(wrapper);
            }
        }
        if (launched_in_bg_ws || launched_from_overview) {
            wrapper->backend->capture_window_thumbnail(wrapper, true);
            wrapper->backend->schedule_workspace_windows_notify();
            wrapper->backend->mark_all_outputs_overlay_dirty(true);
            wrapper->backend->schedule_all_outputs_frame();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        } else {
            wrapper->backend->focus_toplevel(wrapper);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_toplevel_unmap(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        if (!wrapper) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (wrapper->backend) {
            wrapper->backend->try_start_close_diffusion_for_toplevel(wrapper);
            wrapper->backend->discard_pending_close_snapshot(anim_id);
            wrapper->backend->cleanup_diffusion_state(anim_id, false);
        }
        AnimationManager::instance().cancel_animation(anim_id);
    }

void WlrootsBackend::handle_toplevel_commit(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, commit);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        if (!toplevel || !toplevel->base) return;
        if (toplevel->base->initial_commit) {
            log::info("[XDGShell] Initial commit for toplevel — configuring initial geometry and states");
            TinexusDecorationManager::instance().apply_pending_decoration_mode(toplevel);
            wrapper->backend->ensure_decoration_mode(wrapper);
            struct wlr_output* out = wrapper->backend->get_output_for_toplevel(wrapper);
            if (out) {
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0 &&
                    is_xdg_surface_initialized(toplevel->base) &&
                    xdg_shell_version(toplevel) >= 4) {
                    wlr_xdg_toplevel_set_bounds(toplevel, std::max(100, wa.width), std::max(100, wa.height));
                }
                if (toplevel->base->surface) {
                    wlr_fractional_scale_v1_notify_scale(toplevel->base->surface, out->scale);
                }
            }
            if (wrapper->is_maximized || toplevel->requested.maximized) {
                wrapper->backend->toplevel_set_maximized(wrapper, true, false);
            } else if (wrapper->is_fullscreen || toplevel->requested.fullscreen) {
                wrapper->is_fullscreen = false;
                wrapper->backend->toplevel_set_fullscreen(wrapper, true);
            } else if (is_xdg_surface_initialized(toplevel->base)) {
                wlr_xdg_surface_schedule_configure(toplevel->base);
            }
        }
        if (toplevel && toplevel->base) {
            int32_t cur_w = toplevel->base->current.geometry.width;
            int32_t cur_h = toplevel->base->current.geometry.height;
            if (cur_w > 0 && cur_h > 0) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(cur_w, cur_h);
                }
                if (wrapper->backend && wrapper->backend->has_pending_max_diffusion(reinterpret_cast<uint64_t>(wrapper))) {
                    wrapper->backend->maybe_trigger_pending_max_diffusion(
                        reinterpret_cast<uint64_t>(wrapper), cur_w, cur_h, false);
                }
                if (cur_w != wrapper->last_notified_w || cur_h != wrapper->last_notified_h ||
                    wrapper->is_maximized != wrapper->last_notified_max) {
                    wrapper->last_notified_w = cur_w;
                    wrapper->last_notified_h = cur_h;
                    wrapper->last_notified_max = wrapper->is_maximized;
                    if (wrapper->backend) {
                        wrapper->backend->schedule_workspace_windows_notify();
                    }
                }
            }
        }
        if (wrapper->scene_tree) {
            const WindowAnimation* active_anim =
                AnimationManager::instance().get_animation(reinterpret_cast<uint64_t>(wrapper));
            if (active_anim && !active_anim->finished) {
                if (active_anim->type == WindowAnimationType::OpenDiffusion) {
                    // Keep the real window untouched while diffusion renders its snapshot.
                    // Size changes finish with the old snapshot and reveal the new real size at t=1.
                } else if (active_anim->type == WindowAnimationType::Maximize ||
                    active_anim->type == WindowAnimationType::Unmaximize ||
                    active_anim->type == WindowAnimationType::Snap) {
                    apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
                } else {
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame,
                                                  active_anim->current_scale, active_anim->current_opacity);
                }
            } else if (wrapper->opacity < 1.0) {
                apply_window_tree_opacity(wrapper, wrapper->opacity);
            }
        }
    }

void WlrootsBackend::handle_toplevel_set_parent(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_parent);
        if (!wrapper || !wrapper->toplevel) return;
        struct wlr_xdg_toplevel* parent = wrapper->toplevel->parent;
        // Check for self-parenting or circular ancestry
        struct wlr_xdg_toplevel* cur = parent;
        while (cur) {
            if (cur == wrapper->toplevel) {
                log::warn("[XDGShell] Circular toplevel parentage detected! Breaking cycle.");
                wrapper->toplevel->parent = nullptr;
                break;
            }
            cur = cur->parent;
        }
        if (wrapper->backend && wrapper->toplevel && wrapper->toplevel->parent) {
            log::info("[XDGDialog] set_parent app_id='{}' -> parent_app_id='{}' modal={}",
                      wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                      wrapper->toplevel->parent->app_id ? wrapper->toplevel->parent->app_id : "unknown",
                      is_toplevel_modal(wrapper));
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, wrapper->toplevel->parent, nullptr);
            if (is_toplevel_mapped_live(wrapper)) {
                wrapper->backend->raise_family_above(wrapper);
            }
        }
    }

void WlrootsBackend::handle_toplevel_request_maximize(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_maximize);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[XDGShell] Request maximize state={}", toplevel->requested.maximized);
        if (!toplevel->base->initialized) {
            log::info("[XDGShell] Surface not initialized yet — deferring maximize to initial commit");
            wrapper->is_maximized = toplevel->requested.maximized;
            return;
        }
        const bool is_mapped = (toplevel->base->surface && toplevel->base->surface->mapped);
        wrapper->backend->toplevel_set_maximized(wrapper, toplevel->requested.maximized, is_mapped);
    }

void WlrootsBackend::handle_toplevel_request_fullscreen(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_fullscreen);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[FullscreenDebug] handle_toplevel_request_fullscreen: toplevel={}, app_id='{}', requested={}",
                  static_cast<void*>(toplevel),
                  (toplevel && toplevel->app_id) ? toplevel->app_id : "unknown",
                  toplevel ? toplevel->requested.fullscreen : false);
        if (!toplevel->base->initialized) {
            log::info("[XDGShell] Surface not initialized yet — deferring fullscreen to initial commit");
            wrapper->is_fullscreen = toplevel->requested.fullscreen;
            return;
        }
        wrapper->backend->toplevel_set_fullscreen(wrapper, toplevel->requested.fullscreen);
    }

void WlrootsBackend::handle_toplevel_request_minimize(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_minimize);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[XDGShell] Request minimize for toplevel");
        if (!toplevel->base->initialized) {
            return;
        }
        wrapper->backend->toplevel_set_minimized(wrapper, true);
        wlr_xdg_surface_schedule_configure(toplevel->base);
    }

void WlrootsBackend::handle_toplevel_destroy(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        WlrootsBackend* backend = wrapper->backend;
        struct wlr_surface* surface = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->surface : nullptr;

        log::info("[XDGShell] handle_toplevel_destroy for wrapper={}", static_cast<void*>(wrapper));

        // Bug 2: Remove surface record from SurfaceManager to prevent record accumulation
        if (wrapper->surface_id != 0) {
            SurfaceManager::instance().remove_surface(wrapper->surface_id);
            wrapper->surface_id = 0;
        }

        // 0. Cancel active animations immediately to prevent any callback or dereference
        const uint64_t destroy_anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (backend) {
            backend->try_start_close_diffusion_for_toplevel(wrapper);
            backend->discard_pending_close_snapshot(destroy_anim_id);
            backend->cleanup_diffusion_state(destroy_anim_id, false);
        }
        AnimationManager::instance().cancel_animation(destroy_anim_id);

        // Clean up SSD frame if present
        if (wrapper->frame && wrapper->toplevel) {
            backend->detach_ssd_frame(wrapper);
        }

        // Clean up foreign toplevel handle & SHM thumbnail slot
        if (backend) {
            backend->cleanup_foreign_toplevel_native(wrapper);
            backend->release_window_thumbnail(reinterpret_cast<uint64_t>(wrapper));
        }

        // 1. Cancel/disarm timers (F-03 safety)
        if (wrapper->fade_timer != nullptr) {
            wl_event_source_remove(wrapper->fade_timer);
            wrapper->fade_timer = nullptr;
            log::info("[XDGShell] Disarmed fade_timer during toplevel destruction");
        }

        // 2. Clear/release grabs (F-03 safety)
        if (backend->m_grabbed_toplevel == wrapper) {
            backend->m_grabbed_toplevel = nullptr;
            backend->m_cursor_mode = CursorMode::Passthrough;
            backend->m_pending_snap = SnapMode::None;
            backend->m_grab_edges = 0;
            log::info("[XDGShell] Released cursor grab during toplevel destruction");
        }

        // 3. Cancel/remove references to the real wrapper
        backend->remove_focus_mru(wrapper);
        if (backend->m_active_toplevel == wrapper) {
            backend->m_active_toplevel = nullptr;
        }
        wrapper->state_machine.mark_closing();

        const bool was_lock = (surface && surface == backend->m_lock_surface);
        if (was_lock) {
            if (backend->m_greeter_mode) {
                log::info("[XDGShell] Greeter lock screen destroyed — marking greeter UNLOCKED");
                backend->m_greeter_locked = false;
                backend->sync_locked_flag();
                backend->set_lock_surface(nullptr);
                backend->set_layer_surfaces_enabled(true);
            } else {
                log::warn("[XDGShell] Lock screen toplevel destroyed while locked — keeping session LOCKED");
                backend->set_lock_surface(nullptr);
                backend->m_lock_sm.surface_destroyed();
                backend->sync_locked_flag();
                backend->update_lock_cover_geometry();
            }
        }

        // 4. Remove compositor registries / focus references
        if (surface) {
            if (FocusManager::instance().keyboard_focus() == surface) {
                FocusManager::instance().set_keyboard_focus(nullptr);
            }
            if (FocusManager::instance().pointer_surface() == surface) {
                FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
            }
        }

        // Remove wl_listeners safely and idempotently
        if (wrapper->map.link.next != nullptr) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next != nullptr) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->commit.link.next != nullptr) { wl_list_remove(&wrapper->commit.link); wrapper->commit.link.next = nullptr; }
        if (wrapper->set_app_id.link.next != nullptr) { wl_list_remove(&wrapper->set_app_id.link); wrapper->set_app_id.link.next = nullptr; }
        if (wrapper->set_title.link.next != nullptr) { wl_list_remove(&wrapper->set_title.link); wrapper->set_title.link.next = nullptr; }
        if (wrapper->set_parent.link.next != nullptr) { wl_list_remove(&wrapper->set_parent.link); wrapper->set_parent.link.next = nullptr; }
        detach_xdg_dialog(wrapper);
        // Clear parent pointer on any surviving child so no dangling reference remains.
        if (wrapper->toplevel) {
            for (const auto& other : backend->m_toplevels) {
                if (other && other.get() != wrapper && other->toplevel &&
                    other->toplevel->parent == wrapper->toplevel) {
                    other->toplevel->parent = nullptr;
                }
            }
        }
        if (wrapper->destroy.link.next != nullptr) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_maximize.link.next != nullptr) { wl_list_remove(&wrapper->request_maximize.link); wrapper->request_maximize.link.next = nullptr; }
        if (wrapper->request_fullscreen.link.next != nullptr) { wl_list_remove(&wrapper->request_fullscreen.link); wrapper->request_fullscreen.link.next = nullptr; }
        if (wrapper->request_minimize.link.next != nullptr) { wl_list_remove(&wrapper->request_minimize.link); wrapper->request_minimize.link.next = nullptr; }
        if (wrapper->request_move.link.next != nullptr) { wl_list_remove(&wrapper->request_move.link); wrapper->request_move.link.next = nullptr; }
        if (wrapper->request_resize.link.next != nullptr) { wl_list_remove(&wrapper->request_resize.link); wrapper->request_resize.link.next = nullptr; }
        if (wrapper->assigned_output_destroy.link.next != nullptr) { wl_list_remove(&wrapper->assigned_output_destroy.link); wrapper->assigned_output_destroy.link.next = nullptr; }
        wrapper->tracked_assigned_output = nullptr;

        // 5. Demote any Dedicated Fullscreen Space and remove from list
        const uint64_t win_id = reinterpret_cast<uint64_t>(wrapper);
        if (WorkspaceManager::instance().find_fullscreen_space_for_window(win_id) != 0) {
            WorkspaceManager::instance().demote_fullscreen_space(win_id, false);
        }
        WorkspaceManager::instance().remove_window_from_workspace(win_id);
        std::string dead_app_id = (wrapper->toplevel && wrapper->toplevel->app_id) ?
                                  get_canonical_app_id(wrapper->toplevel->app_id) : "";
        for (auto it = backend->m_toplevels.begin(); it != backend->m_toplevels.end(); ++it) {
            if (it->get() == wrapper) {
                backend->m_toplevels.erase(it);
                break;
            }
        }

        if (!dead_app_id.empty()) {
            bool has_remaining = false;
            for (const auto& other : backend->m_toplevels) {
                if (other->toplevel && other->toplevel->app_id) {
                    if (get_canonical_app_id(other->toplevel->app_id) == dead_app_id) {
                        has_remaining = true;
                        break;
                    }
                }
            }
            if (!has_remaining && TinexusServer::instance()) {
                TinexusServer::instance()->notify_app_closed(dead_app_id);
            }
        }

        // 6. Restore focus immediately without focus gap across Wayland and XWayland clients
        backend->restore_top_window_focus();
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_state();
        }
    }

} // namespace tinexus::comp
