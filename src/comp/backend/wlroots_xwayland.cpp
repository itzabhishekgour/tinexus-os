// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::handle_xwayland_server_start(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_server_start);
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        log::info("[XWayland] Server starting; cleared readiness state.");
    }

void WlrootsBackend::handle_xwayland_server_destroy(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_server_destroy);
        if (self->m_xwayland_server_start.link.next) {
            wl_list_remove(&self->m_xwayland_server_start.link);
            self->m_xwayland_server_start.link.next = nullptr;
        }
        if (self->m_xwayland_server_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_server_destroy.link);
            self->m_xwayland_server_destroy.link.next = nullptr;
        }
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        log::info("[XWayland] Server destroyed; cleared readiness state.");
    }

void WlrootsBackend::handle_xwayland_destroy_event(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_destroy);
        if (self->m_xwayland_ready.link.next) {
            wl_list_remove(&self->m_xwayland_ready.link);
            self->m_xwayland_ready.link.next = nullptr;
        }
        if (self->m_xwayland_new_surface.link.next) {
            wl_list_remove(&self->m_xwayland_new_surface.link);
            self->m_xwayland_new_surface.link.next = nullptr;
        }
        if (self->m_xwayland_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_destroy.link);
            self->m_xwayland_destroy.link.next = nullptr;
        }
        if (self->m_xwayland_server_start.link.next) {
            wl_list_remove(&self->m_xwayland_server_start.link);
            self->m_xwayland_server_start.link.next = nullptr;
        }
        if (self->m_xwayland_server_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_server_destroy.link);
            self->m_xwayland_server_destroy.link.next = nullptr;
        }
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        self->m_xwayland = nullptr;
        log::info("[XWayland] XWayland destroyed.");
    }

void WlrootsBackend::handle_xwayland_ready(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_ready);
        const char* disp = self->m_xwayland ? self->m_xwayland->display_name : nullptr;
        log::info("[XWayland] Server is READY on DISPLAY='{}'", disp ? disp : "null");
        if (disp) {
            self->propagate_display_env(disp);
        }
        if (self->m_xwayland) {
            self->m_xwayland_is_ready = true;
            self->m_last_xwayland_workareas.clear();
            if (self->m_seat) {
                wlr_xwayland_set_seat(self->m_xwayland, self->m_seat);
                log::info("[XWayland] Bound seat0 to XWayland for clipboard & selection sync.");
            }
            self->update_xwayland_workareas();
        }
        if (self->m_cursor_mgr && self->m_xwayland) {
            struct wlr_xcursor* xc = wlr_xcursor_manager_get_xcursor(self->m_cursor_mgr, "default", 1.0f);
            if (xc && xc->image_count > 0) {
                struct wlr_xcursor_image* img = xc->images[0];
                wlr_xwayland_set_cursor(self->m_xwayland, img->buffer, img->width * 4,
                                        img->width, img->height, img->hotspot_x, img->hotspot_y);
            }
        }
    }

void WlrootsBackend::handle_xwayland_associate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, associate);
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        if (!xsurface || !xsurface->surface) return;

        log::info("[XWayland] Surface associate: class='{}' title='{}'",
                  xsurface->c_class ? xsurface->c_class : "",
                  xsurface->title ? xsurface->title : "");

        wrapper->map.notify = handle_xwayland_map;
        wl_signal_add(&xsurface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = handle_xwayland_unmap;
        wl_signal_add(&xsurface->surface->events.unmap, &wrapper->unmap);

        struct wlr_scene_tree* parent = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        if (!parent) parent = wrapper->backend->m_scene_tree_normal;
        if (!parent) parent = &wrapper->backend->m_scene->tree;

        wrapper->client_scene_tree = wlr_scene_subsurface_tree_create(parent, xsurface->surface);
        wrapper->scene_tree = wrapper->client_scene_tree;
        if (wrapper->client_scene_tree) {
            wrapper->client_scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
                XwaylandWrapper* wrap = wl_container_of(l, wrap, client_scene_tree_destroy);
                safe_remove_listener(wrap->client_scene_tree_destroy);
                if (wrap->xsurface && wrap->xsurface->data == wrap->client_scene_tree) {
                    wrap->xsurface->data = nullptr;
                }
                if (wrap->scene_tree == wrap->client_scene_tree) {
                    wrap->scene_tree = nullptr;
                }
                wrap->client_scene_tree = nullptr;
            };
            wl_signal_add(&wrapper->client_scene_tree->node.events.destroy, &wrapper->client_scene_tree_destroy);
            xsurface->data = wrapper->client_scene_tree;
            wlr_scene_node_set_position(&wrapper->client_scene_tree->node, xsurface->x, xsurface->y);
        }
    }

void WlrootsBackend::handle_xwayland_dissociate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, dissociate);
        log::info("[XWayland] Surface dissociate");
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->frame) {
            wrapper->backend->detach_xwayland_ssd_frame(wrapper);
        }
        safe_remove_listener(wrapper->client_scene_tree_destroy);
        if (wrapper->scene_tree) {
            wlr_scene_node_destroy(&wrapper->scene_tree->node);
            wrapper->scene_tree = nullptr;
        }
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->client_scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        wrapper->client_scene_tree = nullptr;
    }

void WlrootsBackend::handle_xwayland_map(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, map);
        wrapper->close_diffusion_triggered = false;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        const char* app_class = xsurface->c_class ? xsurface->c_class : "x11-app";
        log::info("[XWayland] Toplevel mapped — class='{}' title='{}' ({}, {}) {}x{}",
                  app_class, xsurface->title ? xsurface->title : "",
                  xsurface->x, xsurface->y, xsurface->width, xsurface->height);

        int32_t init_w = xsurface->width > 0 ? xsurface->width : 800;
        int32_t init_h = xsurface->height > 0 ? xsurface->height : 600;

        struct wlr_output* out = wrapper->backend->get_output_for_xwayland(wrapper);
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            WorkArea wa = wrapper->backend->get_output_work_area(out);
            if (wa.width > 0 && wa.height > 0) {
                int32_t cur_x = xsurface->x;
                int32_t cur_y = xsurface->y;
                if (cur_x == 0 && cur_y == 0) {
                    const auto [cx, cy] = wrapper->backend->compute_cascade_position(
                        out, init_w, init_h, wrapper->workspace_id, wrapper);
                    cur_x = cx;
                    cur_y = cy;
                } else {
                    int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                    int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                    cur_x = std::clamp(cur_x, wa.x, std::max(wa.x, max_x));
                    cur_y = std::clamp(cur_y, wa.y, std::max(wa.y, max_y));
                }
                if (wrapper->scene_tree) {
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, cur_x, cur_y);
                }
                wlr_xwayland_surface_configure(xsurface, cur_x, cur_y, init_w, init_h);
            }
        }

        // Attach SSD frame (Decoration-2: VLC/XWayland support)
        if (!wrapper->frame) {
            wrapper->backend->attach_xwayland_ssd_frame(wrapper);
        }

        if (wrapper->scene_tree &&
            !wrapper->is_maximized && !wrapper->is_fullscreen &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            wrapper->state_machine.update_floating_geometry(
                wrapper->scene_tree->node.x,
                wrapper->scene_tree->node.y,
                init_w,
                init_h
            );
        }

        std::string app_id_str = get_canonical_app_id(app_class);
        const bool is_transient = (xsurface->parent != nullptr) || xsurface->override_redirect;
        const bool diffusion_eligible = !is_transient && !wrapper->is_fullscreen &&
                                    !wrapper->backend->m_is_locked &&
                                    wrapper->backend->matches_pending_launch(app_id_str);
        const uint32_t launch_target_ws = (!is_transient && !wrapper->is_fullscreen && wrapper->backend)
            ? wrapper->backend->take_pending_launch_workspace(app_id_str)
            : 0;
        if (wrapper->backend) {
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
                    log::info("[Workspace] Routed newly mapped XWayland window '{}' directly to workspace {}",
                              app_id_str, launch_target_ws);
                }
                launched_in_bg_ws = (launch_target_ws != ws_mgr.active_workspace_id());
            }
        }
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_started(app_id_str);
        }

        if (wrapper->scene_tree && !wrapper->backend->m_is_locked && !wrapper->is_fullscreen) {
            const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            const int32_t total_w = init_w + (wrapper->frame ? 2 : 0);
            const int32_t total_h = init_h + (wrapper->frame ? 30 : 0);
            if (launched_in_bg_ws || launched_from_overview) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(init_w, init_h);
                }
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                wrapper->opacity = 1.0;
            } else {
            bool started_diffusion = false;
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
                            anim_id, wrapper->scene_tree, out, max_rect, DiffusionPadding{}, 0, 0, true);
                    } else if (wa.width > 0 && wa.height > 0) {
                        wrapper->backend->defer_maximized_diffusion(
                            anim_id, wrapper->scene_tree, out, wa, client_wa, true);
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
                        static_cast<double>(wrapper->scene_tree->node.x),
                        static_cast<double>(wrapper->scene_tree->node.y),
                        static_cast<double>(total_w),
                        static_cast<double>(total_h)
                    };
                    started_diffusion = wrapper->backend->start_diffusion_open_animation(
                        anim_id, wrapper->scene_tree, out, win_rect, pad, 0, 0, true);
                }
            }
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
                    .on_step = [wrapper, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, a.current_geom.x + ox, a.current_geom.y + oy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, target_x, target_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }
            }
        }

        if (wrapper->backend && wrapper->backend->m_foreign_toplevel_mgr && !wrapper->foreign_handle) {
            wrapper->backend->setup_foreign_toplevel_for_xwayland(wrapper);
        }

        if (wrapper->backend && wrapper->xsurface && wrapper->xsurface->parent) {
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, nullptr, wrapper->xsurface->parent);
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
            wrapper->backend->focus_xwayland(wrapper);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_xwayland_unmap(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        log::info("[XWayland] Toplevel unmapped");
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (wrapper->backend) {
            wrapper->backend->try_start_close_diffusion_for_xwayland(wrapper);
            wrapper->backend->discard_pending_close_snapshot(anim_id);
            wrapper->backend->cleanup_diffusion_state(anim_id, false);
        }
        AnimationManager::instance().cancel_animation(anim_id);
        if (wrapper->frame) {
            wrapper->backend->detach_xwayland_ssd_frame(wrapper);
        }
        if (wrapper->scene_tree) {
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
        }
    }

void WlrootsBackend::handle_xwayland_request_configure(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_configure);
        auto* ev = static_cast<struct wlr_xwayland_surface_configure_event*>(data);
        const WindowAnimation* active_anim =
            AnimationManager::instance().get_animation(reinterpret_cast<uint64_t>(wrapper));
        const bool morph_anim_active = active_anim && !active_anim->finished &&
            (active_anim->type == WindowAnimationType::Maximize ||
             active_anim->type == WindowAnimationType::Unmaximize ||
             active_anim->type == WindowAnimationType::Snap);
        if (wrapper && wrapper->backend && wrapper->is_maximized && !wrapper->is_fullscreen) {
            struct wlr_output* out = wrapper->backend->get_output_for_xwayland(wrapper);
            if (!out && !wrapper->backend->m_outputs.empty()) {
                out = wrapper->backend->m_outputs.front()->get_wlr_output();
            }
            if (out) {
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0) {
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    wlr_xwayland_surface_configure(ev->surface, wa.x, wa.y, client_wa.width, client_wa.height);
                    if (morph_anim_active) {
                        apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
                    } else {
                        if (wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, wa.x, wa.y);
                        }
                        if (wrapper->frame) {
                            wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                        }
                    }
                    return;
                }
            }
        }
        wlr_xwayland_surface_configure(ev->surface, ev->x, ev->y, ev->width, ev->height);
        if (morph_anim_active) {
            apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
        } else {
            if (wrapper->scene_tree) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, ev->x, ev->y);
            }
            if (wrapper->frame && ev->width > 0 && ev->height > 0) {
                wrapper->frame->update_geometry(ev->width, ev->height);
            }
        }
    }

void WlrootsBackend::handle_xwayland_request_move(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_move);
        wrapper->backend->begin_xwayland_interactive_move(wrapper);
    }

void WlrootsBackend::handle_xwayland_request_resize(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_resize);
        auto* ev = static_cast<struct wlr_xwayland_resize_event*>(data);
        wrapper->backend->begin_xwayland_interactive_resize(wrapper, ev ? ev->edges : 0);
    }

void WlrootsBackend::handle_xwayland_request_maximize(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_maximize);
        bool should_max = !wrapper->is_maximized;
        const bool is_mapped = (wrapper->xsurface && wrapper->xsurface->surface && wrapper->xsurface->surface->mapped);
        wrapper->backend->xwayland_set_maximized(wrapper, should_max, is_mapped);
    }

void WlrootsBackend::handle_xwayland_request_fullscreen(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_fullscreen);
        const bool requested = (wrapper && wrapper->xsurface) ? wrapper->xsurface->fullscreen : false;
        log::info("[FullscreenDebug] handle_xwayland_request_fullscreen: wrapper={}, class='{}', requested={}, current_is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->xsurface && wrapper->xsurface->c_class) ? wrapper->xsurface->c_class : "unknown",
                  requested,
                  wrapper ? wrapper->is_fullscreen : false);
        if (wrapper && wrapper->backend) {
            wrapper->backend->xwayland_set_fullscreen(wrapper, requested);
        }
    }

void WlrootsBackend::handle_xwayland_request_minimize(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_minimize);
        auto* ev = static_cast<struct wlr_xwayland_minimize_event*>(data);
        wrapper->backend->xwayland_set_minimized(wrapper, ev ? ev->minimize : true);
    }

void WlrootsBackend::handle_xwayland_request_activate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_activate);
        if (wrapper->backend && wrapper->xsurface && wrapper->xsurface->parent) {
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, nullptr, wrapper->xsurface->parent);
        }
        wrapper->backend->focus_xwayland(wrapper);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
    }

void WlrootsBackend::handle_xwayland_set_title(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, set_title);
        if (wrapper->xsurface && wrapper->xsurface->title) {
            log::debug("[XWayland] Title set to '{}'", wrapper->xsurface->title);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->xsurface->title);
            }
            if (wrapper->ext_foreign_handle) {
                struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
                ext_st.title = wrapper->xsurface->title;
                ext_st.app_id = wrapper->xsurface->c_class;
                wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
            }
            std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
            std::string title_str = wrapper->xsurface->title[0] ? std::string(wrapper->xsurface->title) : app_id_str;
            WorkspaceManager::instance().update_fullscreen_space_label(
                reinterpret_cast<uint64_t>(wrapper), title_str);
            if (wrapper->backend && wrapper->backend->m_active_xwayland == wrapper && TinexusServer::instance()) {
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            }
        }
    }

void WlrootsBackend::handle_xwayland_set_class(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, set_class);
        if (wrapper->xsurface && wrapper->xsurface->c_class) {
            log::debug("[XWayland] Class set to '{}'", wrapper->xsurface->c_class);
        }
    }

void WlrootsBackend::handle_xwayland_destroy(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        WlrootsBackend* backend = wrapper->backend;
        log::info("[XWayland] Toplevel destroyed: wrapper={}", static_cast<void*>(wrapper));

        // Cancel any active open/close fade animation first to prevent UAF callbacks
        const uint64_t xw_anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (backend) {
            backend->try_start_close_diffusion_for_xwayland(wrapper);
            backend->discard_pending_close_snapshot(xw_anim_id);
            backend->cleanup_diffusion_state(xw_anim_id, false);
        }
        AnimationManager::instance().cancel_animation(xw_anim_id);

        if (wrapper->frame && backend) {
            backend->detach_xwayland_ssd_frame(wrapper);
        }
        safe_remove_listener(wrapper->client_scene_tree_destroy);
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->client_scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        wrapper->client_scene_tree = nullptr;

        if (backend) {
            backend->cleanup_foreign_toplevel_xwayland(wrapper);
            backend->release_window_thumbnail(reinterpret_cast<uint64_t>(wrapper));
        }

        std::string app_id_str = (wrapper->xsurface && wrapper->xsurface->c_class)
            ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_closed(app_id_str);
        }

        const uint64_t win_id = reinterpret_cast<uint64_t>(wrapper);
        if (WorkspaceManager::instance().find_fullscreen_space_for_window(win_id) != 0) {
            WorkspaceManager::instance().demote_fullscreen_space(win_id, false);
        }
        WorkspaceManager::instance().remove_window_from_workspace(win_id);
        if (wrapper->surface_id != 0) {
            SurfaceManager::instance().remove_surface(wrapper->surface_id);
            wrapper->surface_id = 0;
        }

        if (backend) {
            backend->remove_focus_mru(wrapper);
        }
        if (backend && backend->m_active_xwayland == wrapper) {
            backend->m_active_xwayland = nullptr;
        }
        if (backend && backend->m_grab_xwayland == wrapper) {
            backend->m_grab_xwayland = nullptr;
            backend->m_cursor_mode = CursorMode::Passthrough;
        }

        if (wrapper->associate.link.next) { wl_list_remove(&wrapper->associate.link); wrapper->associate.link.next = nullptr; }
        if (wrapper->dissociate.link.next) { wl_list_remove(&wrapper->dissociate.link); wrapper->dissociate.link.next = nullptr; }
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->destroy.link.next) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_configure.link.next) { wl_list_remove(&wrapper->request_configure.link); wrapper->request_configure.link.next = nullptr; }
        if (wrapper->request_move.link.next) { wl_list_remove(&wrapper->request_move.link); wrapper->request_move.link.next = nullptr; }
        if (wrapper->request_resize.link.next) { wl_list_remove(&wrapper->request_resize.link); wrapper->request_resize.link.next = nullptr; }
        if (wrapper->request_maximize.link.next) { wl_list_remove(&wrapper->request_maximize.link); wrapper->request_maximize.link.next = nullptr; }
        if (wrapper->request_minimize.link.next) { wl_list_remove(&wrapper->request_minimize.link); wrapper->request_minimize.link.next = nullptr; }
        if (wrapper->request_fullscreen.link.next) { wl_list_remove(&wrapper->request_fullscreen.link); wrapper->request_fullscreen.link.next = nullptr; }
        if (wrapper->request_activate.link.next) { wl_list_remove(&wrapper->request_activate.link); wrapper->request_activate.link.next = nullptr; }
        if (wrapper->set_title.link.next) { wl_list_remove(&wrapper->set_title.link); wrapper->set_title.link.next = nullptr; }
        if (wrapper->set_class.link.next) { wl_list_remove(&wrapper->set_class.link); wrapper->set_class.link.next = nullptr; }
        if (wrapper->assigned_output_destroy.link.next) { wl_list_remove(&wrapper->assigned_output_destroy.link); wrapper->assigned_output_destroy.link.next = nullptr; }
        wrapper->tracked_assigned_output = nullptr;

        if (backend) {
            auto& list = backend->m_xwayland_surfaces;
            for (auto it = list.begin(); it != list.end(); ++it) {
                if (it->get() == wrapper) {
                    list.erase(it);
                    break;
                }
            }
            backend->restore_top_window_focus();
        }
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_state();
        }
    }

void WlrootsBackend::handle_unmanaged_associate(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, associate);
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        if (!xsurface || !xsurface->surface) return;
        log::info("[XWayland] Unmanaged associate: ({}, {}) {}x{}",
                  xsurface->x, xsurface->y, xsurface->width, xsurface->height);

        wrapper->map.notify = handle_unmanaged_map;
        wl_signal_add(&xsurface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = handle_unmanaged_unmap;
        wl_signal_add(&xsurface->surface->events.unmap, &wrapper->unmap);

        struct wlr_scene_tree* parent = wrapper->backend->m_scene_tree_top;
        if (!parent) parent = &wrapper->backend->m_scene->tree;

        wrapper->scene_tree = wlr_scene_subsurface_tree_create(parent, xsurface->surface);
        if (wrapper->scene_tree) {
            wrapper->scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
                XwaylandUnmanagedWrapper* wrap = wl_container_of(l, wrap, scene_tree_destroy);
                safe_remove_listener(wrap->scene_tree_destroy);
                if (wrap->xsurface && wrap->xsurface->data == wrap->scene_tree) {
                    wrap->xsurface->data = nullptr;
                }
                wrap->scene_tree = nullptr;
            };
            wl_signal_add(&wrapper->scene_tree->node.events.destroy, &wrapper->scene_tree_destroy);
            xsurface->data = wrapper->scene_tree;
            wlr_scene_node_set_position(&wrapper->scene_tree->node, xsurface->x, xsurface->y);
        }
    }

void WlrootsBackend::handle_unmanaged_dissociate(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, dissociate);
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        safe_remove_listener(wrapper->scene_tree_destroy);
        if (wrapper->scene_tree) {
            wlr_scene_node_destroy(&wrapper->scene_tree->node);
            if (wrapper->xsurface && wrapper->xsurface->data == wrapper->scene_tree) {
                wrapper->xsurface->data = nullptr;
            }
            wrapper->scene_tree = nullptr;
        }
    }

void WlrootsBackend::handle_unmanaged_map(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, map);
        if (wrapper->scene_tree && wrapper->xsurface) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, wrapper->xsurface->x, wrapper->xsurface->y);
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
        }
    }

void WlrootsBackend::handle_unmanaged_unmap(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        if (wrapper->scene_tree) {
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
        }
    }

void WlrootsBackend::handle_unmanaged_request_configure(struct wl_listener* listener, void* data) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, request_configure);
        auto* ev = static_cast<struct wlr_xwayland_surface_configure_event*>(data);
        wlr_xwayland_surface_configure(ev->surface, ev->x, ev->y, ev->width, ev->height);
        if (wrapper->scene_tree) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, ev->x, ev->y);
        }
    }

void WlrootsBackend::handle_unmanaged_set_geometry(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, set_geometry);
        if (wrapper->scene_tree && wrapper->xsurface) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, wrapper->xsurface->x, wrapper->xsurface->y);
        }
    }

void WlrootsBackend::handle_unmanaged_destroy(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        safe_remove_listener(wrapper->scene_tree_destroy);
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        if (wrapper->associate.link.next) { wl_list_remove(&wrapper->associate.link); wrapper->associate.link.next = nullptr; }
        if (wrapper->dissociate.link.next) { wl_list_remove(&wrapper->dissociate.link); wrapper->dissociate.link.next = nullptr; }
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->destroy.link.next) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_configure.link.next) { wl_list_remove(&wrapper->request_configure.link); wrapper->request_configure.link.next = nullptr; }
        if (wrapper->set_geometry.link.next) { wl_list_remove(&wrapper->set_geometry.link); wrapper->set_geometry.link.next = nullptr; }

        auto& list = wrapper->backend->m_xwayland_unmanaged;
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->get() == wrapper) {
                list.erase(it);
                break;
            }
        }
    }

void WlrootsBackend::handle_xwayland_new_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_new_surface);
        auto* xsurface = static_cast<struct wlr_xwayland_surface*>(data);
        if (!xsurface) return;

        if (xsurface->override_redirect) {
            log::info("[XWayland] New unmanaged surface (override_redirect=true)");
            auto unmanaged = std::make_unique<XwaylandUnmanagedWrapper>();
            unmanaged->xsurface = xsurface;
            unmanaged->backend = self;

            unmanaged->associate.notify = handle_unmanaged_associate;
            wl_signal_add(&xsurface->events.associate, &unmanaged->associate);

            unmanaged->dissociate.notify = handle_unmanaged_dissociate;
            wl_signal_add(&xsurface->events.dissociate, &unmanaged->dissociate);

            unmanaged->destroy.notify = handle_unmanaged_destroy;
            wl_signal_add(&xsurface->events.destroy, &unmanaged->destroy);

            unmanaged->request_configure.notify = handle_unmanaged_request_configure;
            wl_signal_add(&xsurface->events.request_configure, &unmanaged->request_configure);

            unmanaged->set_geometry.notify = handle_unmanaged_set_geometry;
            wl_signal_add(&xsurface->events.set_geometry, &unmanaged->set_geometry);

            if (xsurface->surface != nullptr) {
                handle_unmanaged_associate(&unmanaged->associate, nullptr);
            }

            self->m_xwayland_unmanaged.push_back(std::move(unmanaged));
            return;
        }

        const char* app_class = xsurface->c_class ? xsurface->c_class : "x11-window";
        log::info("[XWayland] New managed X11 toplevel (class='{}')", app_class);

        auto wrapper = std::make_unique<XwaylandWrapper>();
        wrapper->xsurface = xsurface;
        wrapper->backend = self;

        wrapper->surface_id = SurfaceManager::instance().create_surface(
            xsurface->pid,
            app_class
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::XwaylandSurface);

        auto& ws_mgr = WorkspaceManager::instance();
        wrapper->workspace_id = ws_mgr.active_workspace_id();
        ws_mgr.add_window_to_workspace(wrapper->workspace_id, reinterpret_cast<uint64_t>(wrapper.get()));

        wrapper->associate.notify = handle_xwayland_associate;
        wl_signal_add(&xsurface->events.associate, &wrapper->associate);

        wrapper->dissociate.notify = handle_xwayland_dissociate;
        wl_signal_add(&xsurface->events.dissociate, &wrapper->dissociate);

        wrapper->destroy.notify = handle_xwayland_destroy;
        wl_signal_add(&xsurface->events.destroy, &wrapper->destroy);

        wrapper->request_configure.notify = handle_xwayland_request_configure;
        wl_signal_add(&xsurface->events.request_configure, &wrapper->request_configure);

        wrapper->request_move.notify = handle_xwayland_request_move;
        wl_signal_add(&xsurface->events.request_move, &wrapper->request_move);

        wrapper->request_resize.notify = handle_xwayland_request_resize;
        wl_signal_add(&xsurface->events.request_resize, &wrapper->request_resize);

        wrapper->request_maximize.notify = handle_xwayland_request_maximize;
        wl_signal_add(&xsurface->events.request_maximize, &wrapper->request_maximize);

        wrapper->request_minimize.notify = handle_xwayland_request_minimize;
        wl_signal_add(&xsurface->events.request_minimize, &wrapper->request_minimize);

        wrapper->request_fullscreen.notify = handle_xwayland_request_fullscreen;
        wl_signal_add(&xsurface->events.request_fullscreen, &wrapper->request_fullscreen);

        wrapper->request_activate.notify = handle_xwayland_request_activate;
        wl_signal_add(&xsurface->events.request_activate, &wrapper->request_activate);

        wrapper->set_title.notify = handle_xwayland_set_title;
        wl_signal_add(&xsurface->events.set_title, &wrapper->set_title);

        wrapper->set_class.notify = handle_xwayland_set_class;
        wl_signal_add(&xsurface->events.set_class, &wrapper->set_class);

        if (xsurface->surface != nullptr) {
            handle_xwayland_associate(&wrapper->associate, nullptr);
        }

        self->m_xwayland_surfaces.push_back(std::move(wrapper));
    }

} // namespace tinexus::comp
