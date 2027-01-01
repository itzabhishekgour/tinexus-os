// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::toplevel_set_maximized(ToplevelWrapper* wrapper, bool maximize, bool animate) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->initialized || !wrapper->scene_tree) return;

        if (maximize) {
            if (wrapper->state_machine.state() == WindowState::Maximized) {
                wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
                return;
            }
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }

            struct wlr_output* out = get_output_for_toplevel(wrapper);
            if (!out) {
                log::warn("[Window] Cannot maximize window: no active output found");
                return;
            }

            WorkArea work_area = get_output_work_area(out);
            if (work_area.width <= 0 || work_area.height <= 0) {
                log::warn("[Window] Invalid output work area for maximize");
                return;
            }

            const int32_t frame_dw = wrapper->frame ? 2 : 0;
            const int32_t frame_dh = wrapper->frame ? 30 : 0;
            int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
            int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
            if (cur_w <= 0) cur_w = 800;
            if (cur_h <= 0) cur_h = 600;

            uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                cur_w + frame_dw, cur_h + frame_dh};
            bool has_geom_anim = false;
            if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                prev_anim && !prev_anim->finished &&
                prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                (prev_anim->type == WindowAnimationType::Maximize ||
                 prev_anim->type == WindowAnimationType::Unmaximize ||
                 prev_anim->type == WindowAnimationType::Snap)) {
                start_box = prev_anim->current_geom;
                has_geom_anim = true;
            }

            // Sync current scene position to floating geometry before maximize,
            // unless a geometry animation is still moving the window toward normal_geom.
            if (!has_geom_anim &&
                wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree->node.x,
                    wrapper->scene_tree->node.y,
                    cur_w,
                    cur_h
                );
            }

            set_wrapper_assigned_output(wrapper, out);
            wrapper->state_machine.request_maximize(work_area);
            wrapper->is_maximized = true;
            if (wrapper->frame && !animate) {
                wrapper->frame->set_tiled(false);
                wrapper->frame->set_maximized(true);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, true);
            }

            // Update legacy saved fields for backward compatibility
            wrapper->saved_x = wrapper->state_machine.geometry().normal_geom.x;
            wrapper->saved_y = wrapper->state_machine.geometry().normal_geom.y;
            wrapper->saved_width = wrapper->state_machine.geometry().normal_geom.width;
            wrapper->saved_height = wrapper->state_machine.geometry().normal_geom.height;

            const WorkArea client_wa = adjust_work_area_for_frame(work_area, wrapper->frame != nullptr);
            log::info("[Window] Maximize window to {}x{} (client={}x{}) at ({}, {}) on output '{}'",
                      work_area.width, work_area.height, client_wa.width, client_wa.height,
                      work_area.x, work_area.y, out->name ? out->name : "unknown");

            if (xdg_shell_version(wrapper->toplevel) >= 2) {
                wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
            }
            wlr_xdg_toplevel_set_maximized(wrapper->toplevel, true);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, client_wa.width), std::max(0, client_wa.height));

            WindowBox target_box{work_area.x, work_area.y, work_area.width, work_area.height};
            if (animate) {
                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Maximize,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.240,
                    .start_geom = start_box,
                    .target_geom = target_box,
                    .start_opacity = 1.0,
                    .target_opacity = 1.0,
                    .start_scale = 1.0,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [wrapper](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                        }
                    },
                    .on_complete = [wrapper, target_box](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            if (wrapper->frame) {
                                wrapper->frame->set_tiled(false);
                                wrapper->frame->set_maximized(true);
                            }
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                });
            } else {
                AnimationManager::instance().cancel_animation(anim_id);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
            }
        } else {
            if (wrapper->state_machine.state() != WindowState::Maximized) {
                wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
                return;
            }

            const int32_t frame_dw = wrapper->frame ? 2 : 0;
            const int32_t frame_dh = wrapper->frame ? 30 : 0;
            int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
            int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
            if (cur_w <= 0) cur_w = 800;
            uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                cur_w + frame_dw, cur_h + frame_dh};
            if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                prev_anim && !prev_anim->finished &&
                prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                (prev_anim->type == WindowAnimationType::Maximize ||
                 prev_anim->type == WindowAnimationType::Unmaximize ||
                 prev_anim->type == WindowAnimationType::Snap)) {
                start_box = prev_anim->current_geom;
            }

            wrapper->state_machine.request_restore();
            wrapper->is_maximized = false;
            if (wrapper->frame) {
                wrapper->frame->set_maximized(false);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
            }

            auto norm = wrapper->state_machine.geometry().normal_geom;
            if (norm.width <= 0 || norm.height <= 0) {
                norm.x = wrapper->saved_x;
                norm.y = wrapper->saved_y;
            }
            if (norm.width <= 0) norm.width = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
            if (norm.height <= 0) norm.height = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
            log::info("[Window] Restore maximized window to {}x{} at ({}, {})",
                      norm.width, norm.height, norm.x, norm.y);

            if (xdg_shell_version(wrapper->toplevel) >= 2) {
                wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
            }
            wlr_xdg_toplevel_set_maximized(wrapper->toplevel, false);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));

            WindowBox target_box{norm.x, norm.y, norm.width + frame_dw, norm.height + frame_dh};
            if (animate) {
                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Unmaximize,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.240,
                    .start_geom = start_box,
                    .target_geom = target_box,
                    .start_opacity = 1.0,
                    .target_opacity = 1.0,
                    .start_scale = 1.0,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [wrapper](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                        }
                    },
                    .on_complete = [wrapper, target_box](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                });
            } else {
                AnimationManager::instance().cancel_animation(anim_id);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
            }
        }
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
        schedule_workspace_windows_notify();
    }

void WlrootsBackend::xwayland_set_maximized(XwaylandWrapper* wrapper, bool maximize, bool animate) {
        if (!wrapper || !wrapper->xsurface) return;
        if (maximize) {
            if (wrapper->is_maximized) return;
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            struct wlr_output* out = get_output_for_xwayland(wrapper);
            if (!out && !m_outputs.empty()) {
                out = m_outputs.front()->get_wlr_output();
            }
            if (out) {
                WorkArea wa = get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0) {
                    if (wrapper->scene_tree) {
                        wrapper->saved_x = wrapper->scene_tree->node.x;
                        wrapper->saved_y = wrapper->scene_tree->node.y;
                    }
                    wrapper->saved_width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                    wrapper->saved_height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                    wrapper->is_maximized = true;
                    if (wrapper->foreign_handle) {
                        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, true);
                    }

                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    wlr_xwayland_surface_set_maximized(wrapper->xsurface, true, true);
                    wlr_xwayland_surface_configure(wrapper->xsurface, wa.x, wa.y, client_wa.width, client_wa.height);
                    if (wrapper->frame && !animate) {
                        wrapper->frame->set_tiled(false);
                        wrapper->frame->set_maximized(true);
                        wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                    }
                    if (wrapper->scene_tree) {
                        const int32_t frame_dw = wrapper->frame ? 2 : 0;
                        const int32_t frame_dh = wrapper->frame ? 30 : 0;
                        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
                        WindowBox start_box{wrapper->saved_x, wrapper->saved_y,
                                            wrapper->saved_width + frame_dw, wrapper->saved_height + frame_dh};
                        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                            prev_anim && !prev_anim->finished &&
                            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                            (prev_anim->type == WindowAnimationType::Maximize ||
                             prev_anim->type == WindowAnimationType::Unmaximize ||
                             prev_anim->type == WindowAnimationType::Snap)) {
                            start_box = prev_anim->current_geom;
                        }
                        WindowBox target_box{wa.x, wa.y, wa.width, wa.height};
                        if (animate) {
                            AnimationManager::instance().start_animation({
                                .window_id = anim_id,
                                .target_handle = wrapper,
                                .type = WindowAnimationType::Maximize,
                                .start_geom = start_box,
                                .target_geom = target_box,
                                .use_spring = true,
                                .spring_stiffness = 420.0,
                                .spring_damping = 39.5,
                                .on_step = [wrapper](const WindowAnimation& a) {
                                    if (wrapper && wrapper->scene_tree) {
                                        apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                                    }
                                },
                                .on_complete = [wrapper, target_box, client_wa](const WindowAnimation&) {
                                    if (wrapper && wrapper->scene_tree) {
                                        if (wrapper->frame) {
                                            wrapper->frame->set_tiled(false);
                                            wrapper->frame->set_maximized(true);
                                            wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                                        }
                                        wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                                    }
                                }
                            });
                        } else {
                            AnimationManager::instance().cancel_animation(anim_id);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                    log::info("[XWayland] Maximized window to {}x{} at ({}, {})", wa.width, wa.height, wa.x, wa.y);
                }
            }
        } else {
            if (!wrapper->is_maximized) return;
            wrapper->is_maximized = false;
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
            }
            wlr_xwayland_surface_set_maximized(wrapper->xsurface, false, false);
            int32_t rx = wrapper->saved_x;
            int32_t ry = wrapper->saved_y;
            int32_t rw = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
            int32_t rh = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
            wlr_xwayland_surface_configure(wrapper->xsurface, rx, ry, rw, rh);
            if (wrapper->frame) {
                wrapper->frame->set_maximized(false);
                if (!animate) {
                    wrapper->frame->update_geometry(rw, rh);
                }
            }
            if (wrapper->scene_tree) {
                const int32_t frame_dw = wrapper->frame ? 2 : 0;
                const int32_t frame_dh = wrapper->frame ? 30 : 0;
                const int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                const int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
                WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                    cur_w + frame_dw, cur_h + frame_dh};
                if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                    prev_anim && !prev_anim->finished &&
                    prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                    (prev_anim->type == WindowAnimationType::Maximize ||
                     prev_anim->type == WindowAnimationType::Unmaximize ||
                     prev_anim->type == WindowAnimationType::Snap)) {
                    start_box = prev_anim->current_geom;
                }
                WindowBox target_box{rx, ry, rw + frame_dw, rh + frame_dh};
                if (animate) {
                    AnimationManager::instance().start_animation({
                        .window_id = anim_id,
                        .target_handle = wrapper,
                        .type = WindowAnimationType::Unmaximize,
                        .start_geom = start_box,
                        .target_geom = target_box,
                        .use_spring = true,
                        .spring_stiffness = 420.0,
                        .spring_damping = 39.5,
                        .on_step = [wrapper](const WindowAnimation& a) {
                            if (wrapper && wrapper->scene_tree) {
                                apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                            }
                        },
                        .on_complete = [wrapper, target_box, rw, rh](const WindowAnimation&) {
                            if (wrapper && wrapper->scene_tree) {
                                if (wrapper->frame) {
                                    wrapper->frame->update_geometry(rw, rh);
                                }
                                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                            }
                        }
                    });
                } else {
                    AnimationManager::instance().cancel_animation(anim_id);
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
            log::info("[XWayland] Restored window to {}x{} at ({}, {})", rw, rh, rx, ry);
        }
        schedule_workspace_windows_notify();
    }

void WlrootsBackend::xwayland_set_fullscreen(XwaylandWrapper* wrapper, bool fullscreen) {
        log::info("[FullscreenDebug] xwayland_set_fullscreen() called: wrapper={}, class='{}', requested_fullscreen={}, is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->xsurface && wrapper->xsurface->c_class) ? wrapper->xsurface->c_class : "unknown",
                  fullscreen,
                  wrapper ? wrapper->is_fullscreen : false);
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        const bool proto_stuck = !fullscreen && wrapper->xsurface->fullscreen;
        if (wrapper->is_fullscreen == fullscreen && !proto_stuck) {
            if (fullscreen) {
                uint32_t fs_id = WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper));
                if (fs_id != 0) WorkspaceManager::instance().switch_workspace(fs_id);
            }
            return;
        }
        wrapper->is_fullscreen = fullscreen;

        if (fullscreen) {
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            if (!wrapper->is_maximized) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                wrapper->saved_height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                wrapper->state_machine.update_floating_geometry(wrapper->saved_x, wrapper->saved_y,
                                                               wrapper->saved_width, wrapper->saved_height);
            }
            wrapper->was_maximized_before_fullscreen = wrapper->is_maximized;
            const auto* cur_ws = WorkspaceManager::instance().get_workspace(wrapper->workspace_id);
            if (!cur_ws || cur_ws->kind != WorkspaceKind::Fullscreen) {
                wrapper->restore_workspace_id = wrapper->workspace_id;
            }
            struct wlr_output* out = get_output_for_xwayland(wrapper);
            if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
            if (!out) return;
            OutputGeometry out_geom = get_output_geometry(out);
            WindowBox output_box = out_geom.full_box();
            wrapper->state_machine.request_fullscreen(output_box);

            struct wlr_scene_tree* fs_tree = m_scene_tree_normal ? wlr_scene_tree_create(m_scene_tree_normal) : nullptr;
            std::string label = (wrapper->xsurface->c_class && wrapper->xsurface->c_class[0])
                ? get_canonical_app_id(wrapper->xsurface->c_class)
                : ((wrapper->xsurface->title && wrapper->xsurface->title[0]) ? wrapper->xsurface->title : "Fullscreen");
            m_suppress_workspace_focus_sync = true;
            uint32_t fs_ws_id = WorkspaceManager::instance().promote_to_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->restore_workspace_id,
                wrapper->was_maximized_before_fullscreen,
                label,
                fs_tree);
            wrapper->workspace_id = fs_ws_id;
            m_suppress_workspace_focus_sync = false;
            if (fs_tree) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, fs_tree);
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
            } else {
                elevate_window_node(wrapper->scene_tree);
            }

            wlr_scene_node_set_position(&wrapper->scene_tree->node, output_box.x, output_box.y);
            wlr_xwayland_surface_configure(wrapper->xsurface, output_box.x, output_box.y, output_box.width, output_box.height);
            wlr_xwayland_surface_set_fullscreen(wrapper->xsurface, true);
            if (wrapper->frame) {
                wrapper->frame->set_fullscreen(true);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, true);
            }
            focus_xwayland(wrapper);
            mark_output_overlay_dirty(get_output_for_xwayland(wrapper), true);
            log::info("[XWayland] Fullscreen window to {}x{} at ({}, {})", output_box.width, output_box.height, output_box.x, output_box.y);
        } else {
            m_suppress_workspace_focus_sync = true;
            const uint32_t restore_ws = WorkspaceManager::instance().exit_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->scene_tree,
                wrapper->restore_workspace_id,
                m_scene_tree_normal);
            wrapper->workspace_id = restore_ws;
            m_suppress_workspace_focus_sync = false;

            wlr_xwayland_surface_set_fullscreen(wrapper->xsurface, false);
            if (wrapper->frame) {
                wrapper->frame->set_fullscreen(false);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, false);
            }
            // KI-062: do not steal focus when a background fullscreen Space exits fullscreen.
            if (restore_ws == WorkspaceManager::instance().active_workspace_id()) {
                focus_xwayland(wrapper);
            }

            const bool restore_max = wrapper->is_maximized || wrapper->was_maximized_before_fullscreen;
            wrapper->was_maximized_before_fullscreen = false;
            if (restore_max) {
                wrapper->is_maximized = false;
                xwayland_set_maximized(wrapper, true, false);
            } else {
                wrapper->state_machine.request_restore();
                int32_t rx = wrapper->saved_x;
                int32_t ry = wrapper->saved_y;
                int32_t rw = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
                int32_t rh = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
                wlr_scene_node_set_position(&wrapper->scene_tree->node, rx, ry);
                wlr_xwayland_surface_configure(wrapper->xsurface, rx, ry, rw, rh);
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(rw, rh);
                }
                log::info("[XWayland] Restored fullscreen window to {}x{} at ({}, {})", rw, rh, rx, ry);
            }
            mark_output_overlay_dirty(get_output_for_xwayland(wrapper), true);
        }
    }

void WlrootsBackend::xwayland_set_snap(XwaylandWrapper* wrapper, SnapMode mode) {
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        if (mode == SnapMode::None) {
            return;
        }
        if (mode == SnapMode::Top) {
            xwayland_set_maximized(wrapper, true);
            return;
        }

        struct wlr_output* out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) {
            out = m_outputs.front()->get_wlr_output();
        }
        if (!out) return;
        WorkArea work_area = get_output_work_area(out);
        if (work_area.width <= 0 || work_area.height <= 0) return;

        if (wrapper->state_machine.state() == WindowState::Normal &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
            int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
            wrapper->saved_x = wrapper->scene_tree->node.x;
            wrapper->saved_y = wrapper->scene_tree->node.y;
            wrapper->saved_width = cur_w;
            wrapper->saved_height = cur_h;
            wrapper->state_machine.update_floating_geometry(
                wrapper->saved_x,
                wrapper->saved_y,
                cur_w,
                cur_h
            );
        }

        set_wrapper_assigned_output(wrapper, out);
        wrapper->state_machine.request_snap(mode, work_area);

        WindowBox snap_box = wrapper->state_machine.geometry().snap_geom;
        log::info("[XWayland] Snap window (mode={}) to {}x{} at ({}, {}) on output '{}'",
                  static_cast<int>(mode), snap_box.width, snap_box.height, snap_box.x, snap_box.y,
                  out->name ? out->name : "unknown");

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        const int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        const int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        wrapper->is_maximized = false;
        wlr_xwayland_surface_set_maximized(wrapper->xsurface, false, false);
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
        }
        const WorkArea client_snap = adjust_work_area_for_frame(
            WorkArea{snap_box.x, snap_box.y, snap_box.width, snap_box.height},
            wrapper->frame != nullptr);
        wlr_xwayland_surface_configure(wrapper->xsurface, snap_box.x, snap_box.y, client_snap.width, client_snap.height);
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
        }
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Snap,
            .start_geom = start_box,
            .target_geom = snap_box,
            .use_spring = true,
            .spring_stiffness = 420.0,
            .spring_damping = 39.5,
            .on_step = [wrapper](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                }
            },
            .on_complete = [wrapper, snap_box, client_snap](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    if (wrapper->frame) {
                        wrapper->frame->set_tiled(true);
                        wrapper->frame->update_geometry(client_snap.width, client_snap.height);
                    }
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, snap_box.x, snap_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::toplevel_set_snap(ToplevelWrapper* wrapper, SnapMode mode) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        if (mode == SnapMode::None) {
            toplevel_restore_snap(wrapper);
            return;
        }
        if (mode == SnapMode::Top) {
            toplevel_set_maximized(wrapper, true);
            return;
        }

        struct wlr_output* out = get_output_for_toplevel(wrapper);
        if (!out) return;
        WorkArea work_area = get_output_work_area(out);
        if (work_area.width <= 0 || work_area.height <= 0) return;

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
        int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
        if (cur_w <= 0) cur_w = 800;
        if (cur_h <= 0) cur_h = 600;

        if (wrapper->state_machine.state() == WindowState::Normal &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            wrapper->state_machine.update_floating_geometry(
                wrapper->scene_tree->node.x,
                wrapper->scene_tree->node.y,
                cur_w,
                cur_h
            );
        }

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        set_wrapper_assigned_output(wrapper, out);
        wrapper->state_machine.request_snap(mode, work_area);

        WindowBox snap_box = wrapper->state_machine.geometry().snap_geom;
        log::info("[Window] Snap window (mode={}) to {}x{} at ({}, {}) on output '{}'",
                  static_cast<int>(mode), snap_box.width, snap_box.height, snap_box.x, snap_box.y,
                  out->name ? out->name : "unknown");

        uint32_t tiled_edges = WLR_EDGE_NONE;
        switch (mode) {
            case SnapMode::Left:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::Right:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::TopLeft:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_TOP;
                break;
            case SnapMode::TopRight:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_TOP;
                break;
            case SnapMode::BottomLeft:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::BottomRight:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_BOTTOM;
                break;
            default:
                break;
        }

        wrapper->is_maximized = false;
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
        }
        wlr_xdg_toplevel_set_maximized(wrapper->toplevel, false);
        if (xdg_shell_version(wrapper->toplevel) >= 2) {
            wlr_xdg_toplevel_set_tiled(wrapper->toplevel, tiled_edges);
        }
        const WorkArea client_snap = adjust_work_area_for_frame(
            WorkArea{snap_box.x, snap_box.y, snap_box.width, snap_box.height},
            wrapper->frame != nullptr);
        wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, client_snap.width), std::max(0, client_snap.height));
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
        }

        WindowBox target_box = snap_box;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Snap,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.240,
            .start_geom = start_box,
            .target_geom = target_box,
            .start_opacity = 1.0,
            .target_opacity = 1.0,
            .start_scale = 1.0,
            .target_scale = 1.0,
            .use_spring = true,
            .spring_stiffness = 420.0,
            .spring_damping = 39.5,
            .on_step = [wrapper](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                }
            },
            .on_complete = [wrapper, target_box](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    if (wrapper->frame) {
                        wrapper->frame->set_tiled(true);
                    }
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
        });

        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::toplevel_restore_snap(ToplevelWrapper* wrapper, bool animate) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        if (wrapper->state_machine.snap_mode() == SnapMode::None) return;

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
        int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
        if (cur_w <= 0) cur_w = 800;
        if (cur_h <= 0) cur_h = 600;
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        wrapper->state_machine.request_restore();
        wrapper->is_maximized = false;
        const auto& norm = wrapper->state_machine.geometry().normal_geom;
        log::info("[Window] Restore snapped window to {}x{} at ({}, {})",
                  norm.width, norm.height, norm.x, norm.y);

        if (xdg_shell_version(wrapper->toplevel) >= 2) {
            wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
        }
        wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
            wrapper->frame->set_tiled(false);
        }

        WindowBox target_box{norm.x, norm.y, norm.width + frame_dw, norm.height + frame_dh};
        if (animate) {
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Snap,
                .curve = AnimationCurve::EaseDecelerate,
                .duration_sec = 0.240,
                .start_geom = start_box,
                .target_geom = target_box,
                .start_opacity = 1.0,
                .target_opacity = 1.0,
                .start_scale = 1.0,
                .target_scale = 1.0,
                .use_spring = true,
                .spring_stiffness = 420.0,
                .spring_damping = 39.5,
                .on_step = [wrapper](const WindowAnimation& a) {
                    if (wrapper && wrapper->scene_tree) {
                        apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                    }
                },
                .on_complete = [wrapper, target_box](const WindowAnimation&) {
                    if (wrapper && wrapper->scene_tree) {
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                    }
                }
            });
        } else {
            AnimationManager::instance().cancel_animation(anim_id);
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
        }

        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::toplevel_set_minimized(ToplevelWrapper* wrapper, bool minimize,
                                bool sync_family,
                                bool focus_on_restore,
                                bool from_show_desktop,
                                bool suppress_fallback_focus) {
        if (!wrapper || !wrapper->scene_tree) return;
        if (sync_family) {
            auto children = collect_descendants(wrapper, false, true);
            for (ToplevelWrapper* child : children) {
                toplevel_set_minimized(child, minimize, false, focus_on_restore, from_show_desktop, suppress_fallback_focus);
            }
            if (!minimize && wrapper->toplevel && wrapper->toplevel->parent) {
                if (ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(wrapper->toplevel->parent)) {
                    if (p->state_machine.state() == WindowState::Minimized) {
                        toplevel_set_minimized(p, false, false, focus_on_restore, from_show_desktop, suppress_fallback_focus);
                    }
                }
            }
        }
        std::string app_id_str = (wrapper->toplevel && wrapper->toplevel->app_id) ?
                                 get_canonical_app_id(wrapper->toplevel->app_id) : "";
        int32_t cur_w = (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.width > 0)
                            ? wrapper->toplevel->base->current.geometry.width
                            : (wrapper->saved_width > 0 ? wrapper->saved_width : 800);
        int32_t cur_h = (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.height > 0)
                            ? wrapper->toplevel->base->current.geometry.height
                            : (wrapper->saved_height > 0 ? wrapper->saved_height : 600);
        const int32_t total_w = cur_w + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = cur_h + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (minimize) {
            if (wrapper->state_machine.state() == WindowState::Minimized) return;

            capture_window_thumbnail(wrapper, true);

            if (wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree->node.x,
                    wrapper->scene_tree->node.y,
                    cur_w,
                    cur_h
                );
            }

            const int32_t start_x = wrapper->scene_tree->node.x;
            const int32_t start_y = wrapper->scene_tree->node.y;
            const bool started_diffusion = try_start_tray_diffusion_for_toplevel(
                wrapper, app_id_str, true, start_x, start_y);
            if (!started_diffusion) {
                AnimationManager::instance().cancel_animation(anim_id);
                cleanup_diffusion_state(anim_id, false);
            }

            wrapper->state_machine.request_minimize();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, false);
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, true);
            }
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_minimized(app_id_str);

            if (!started_diffusion) {
                constexpr double kEndScale = 0.88;
                const int32_t end_x = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kEndScale) * 0.5));
                const int32_t end_y = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kEndScale) * 0.5));
                log::info("[Window] Minimizing '{}' via uniform ScaleFade (1.0x -> 0.88x, 160ms)", app_id_str);

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Minimize,
                    .curve = AnimationCurve::EaseInCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {end_x, end_y, total_w, total_h},
                    .start_opacity = 1.0,
                    .target_opacity = 0.0,
                    .start_scale = 1.0,
                    .target_scale = kEndScale,
                    .use_spring = false,
                    .on_step = [wrapper, start_x, start_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, start_x, start_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (m_active_toplevel == wrapper) {
                m_active_toplevel = nullptr;
                if (!suppress_fallback_focus) {
                    ToplevelWrapper* next_focus = nullptr;
                    const uint32_t cur_ws = WorkspaceManager::instance().active_workspace_id();
                    for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                        if (it->get() != wrapper &&
                            it->get()->workspace_id == cur_ws &&
                            !it->get()->is_closing &&
                            it->get()->state_machine.state() != WindowState::Minimized) {
                            next_focus = it->get();
                            break;
                        }
                    }
                    focus_toplevel(next_focus);
                }
            }
        } else {
            if (wrapper->state_machine.state() != WindowState::Minimized) return;
            if (!from_show_desktop) {
                m_show_desktop.remove_window(wrapper->stable_id);
            }

            const auto& cg = wrapper->state_machine.geometry().current_geom;
            const int32_t rest_x = (cg.width > 0 && cg.height > 0) ? cg.x : wrapper->scene_tree->node.x;
            const int32_t rest_y = (cg.width > 0 && cg.height > 0) ? cg.y : wrapper->scene_tree->node.y;

            // Resolve RestInTray icon anchor & start diffusion BEFORE notifying dock so m_dock_icons is still populated.
            const bool started_diffusion = try_start_tray_diffusion_for_toplevel(
                wrapper, app_id_str, false, rest_x, rest_y);

            wrapper->state_machine.request_restore();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, false);
            }
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);

            if (!started_diffusion) {
                constexpr double kStartScale = 0.88;
                const int32_t start_x = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t start_y = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));
                log::info("[Window] Restoring '{}' via uniform ScaleFade (0.88x -> 1.0x, 160ms)", app_id_str);

                wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;
                wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Restore,
                    .curve = AnimationCurve::EaseOutCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {rest_x, rest_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = false,
                    .on_step = [wrapper, rest_x, rest_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, rest_x, rest_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, rest_x, rest_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (focus_on_restore) {
                focus_toplevel(wrapper);
            } else if (wrapper->scene_tree) {
                raise_family_above(wrapper);
            }
        }
    }

void WlrootsBackend::set_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy, void *user_data) {
        double opacity = *static_cast<double*>(user_data);
        wlr_scene_buffer_set_opacity(buffer, static_cast<float>(opacity));
    }

void WlrootsBackend::apply_window_tree_opacity(ToplevelWrapper* wrapper, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wrapper->opacity = opacity;
        wlr_scene_node_for_each_buffer(&wrapper->scene_tree->node, set_buffer_opacity, &wrapper->opacity);
        if (wrapper->backend) {
            for (auto* p : wrapper->backend->m_popups) {
                if (p && p->popup && p->scene_tree && wrapper->toplevel && wrapper->toplevel->base) {
                    struct wlr_xdg_surface* root = wlr_xdg_surface_try_from_wlr_surface(p->popup->parent);
                    if (root && root->surface == wrapper->toplevel->base->surface) {
                        wlr_scene_node_for_each_buffer(&p->scene_tree->node, set_buffer_opacity, &wrapper->opacity);
                    }
                }
            }
        }
    }

void WlrootsBackend::close_toplevel_with_fade(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->is_closing || !wrapper->toplevel) return;
        if (ToplevelWrapper* modal = find_blocking_modal_descendant(wrapper)) {
            log::info("[XDGDialog] Blocked close on parent while modal dialog is active");
            focus_toplevel(modal);
            return;
        }
        wrapper->is_closing = true;
        wrapper->state_machine.mark_closing();
        wrapper->opacity = 1.0;

        const bool diffusion_close = is_toplevel_eligible_for_close_diffusion(wrapper);
        if (diffusion_close) {
            cache_pending_close_snapshot_for_toplevel(wrapper);
        }

        // Notify the client immediately so apps receive close without waiting
        wlr_xdg_toplevel_send_close(wrapper->toplevel);

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (diffusion_close) {
            // Keep the window crisp while waiting for unmap; if the client declines close
            // (e.g. unsaved prompt), reset is_closing after 180 ms and discard the cached
            // snapshot so the eventual close captures a fresh image.
            const std::weak_ptr<bool> alive = m_alive_token;
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Close,
                .curve = AnimationCurve::Linear,
                .duration_sec = 0.180,
                .use_spring = false,
                .use_monotonic_clock = true,
                .on_complete = [this, alive, wrapper, anim_id](const WindowAnimation&) {
                    if (auto tok = alive.lock(); tok && *tok) {
                        discard_pending_close_snapshot(anim_id);
                    }
                    if (wrapper && wrapper->scene_tree) {
                        wrapper->is_closing = false;
                        wrapper->opacity = 1.0;
                    }
                }
            });
            return;
        }

        const int32_t base_x = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
        const int32_t base_y = wrapper->scene_tree ? wrapper->scene_tree->node.y : 0;
        const int32_t cw = (wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.width > 0)
                               ? wrapper->toplevel->base->current.geometry.width : 800;
        const int32_t ch = (wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.height > 0)
                               ? wrapper->toplevel->base->current.geometry.height : 600;
        const int32_t total_w = cw + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = ch + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);

        log::info("[Window] Initiating spring close transition");
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Close,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.180,
            .start_opacity = 1.0,
            .target_opacity = 0.0,
            .start_scale = 1.0,
            .target_scale = 0.94,
            .use_spring = true,
            .spring_stiffness = 440.0,
            .spring_damping = 40.5,
            .on_step = [wrapper, base_x, base_y, total_w, total_h](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                    const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x + ox, base_y + oy);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                    wrapper->opacity = a.current_opacity;
                }
            },
            .on_complete = [wrapper, base_x, base_y](const WindowAnimation&) {
                // If the client declined close (e.g., confirmation prompt), restore visibility & allow re-closing
                if (wrapper && wrapper->scene_tree) {
                    wrapper->is_closing = false;
                    wrapper->opacity = 1.0;
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x, base_y);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::close_xwayland_with_fade(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->is_closing || !wrapper->xsurface) return;
        wrapper->is_closing = true;
        wrapper->state_machine.mark_closing();
        wrapper->opacity = 1.0;

        const bool diffusion_close = is_xwayland_eligible_for_close_diffusion(wrapper);
        if (diffusion_close) {
            cache_pending_close_snapshot_for_xwayland(wrapper);
        }

        // Send X11 close / WM_DELETE_WINDOW immediately
        wlr_xwayland_surface_close(wrapper->xsurface);

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (diffusion_close) {
            const std::weak_ptr<bool> alive = m_alive_token;
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Close,
                .curve = AnimationCurve::Linear,
                .duration_sec = 0.180,
                .use_spring = false,
                .use_monotonic_clock = true,
                .on_complete = [this, alive, wrapper, anim_id](const WindowAnimation&) {
                    if (auto tok = alive.lock(); tok && *tok) {
                        discard_pending_close_snapshot(anim_id);
                    }
                    if (wrapper && wrapper->scene_tree) {
                        wrapper->is_closing = false;
                        wrapper->opacity = 1.0;
                    }
                }
            });
            return;
        }
        const int32_t base_x = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
        const int32_t base_y = wrapper->scene_tree ? wrapper->scene_tree->node.y : 0;
        const int32_t cw = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        const int32_t ch = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        const int32_t total_w = cw + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = ch + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);

        log::info("[Window] Initiating spring close transition for X11 window");
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Close,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.180,
            .start_opacity = 1.0,
            .target_opacity = 0.0,
            .start_scale = 1.0,
            .target_scale = 0.94,
            .use_spring = true,
            .spring_stiffness = 440.0,
            .spring_damping = 40.5,
            .on_step = [wrapper, base_x, base_y, total_w, total_h](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                    const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x + ox, base_y + oy);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                    wrapper->opacity = a.current_opacity;
                }
            },
            .on_complete = [wrapper, base_x, base_y](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    wrapper->is_closing = false;
                    wrapper->opacity = 1.0;
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x, base_y);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::close_active_window() noexcept {
        (void)try_close_active_window();
    }

bool WlrootsBackend::try_close_active_window() noexcept {
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        auto matches_active_ws = [active_ws](const auto* w) {
            if (!w) return false;
            return w->workspace_id == active_ws ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == active_ws;
        };

        if (m_active_xwayland && matches_active_ws(m_active_xwayland)) {
            if (!m_active_xwayland->is_closing) {
                close_xwayland_with_fade(m_active_xwayland);
            }
            return true;
        }
        if (m_active_toplevel &&
            m_active_toplevel->state_machine.state() != WindowState::Minimized &&
            matches_active_ws(m_active_toplevel)) {
            if (!m_active_toplevel->is_closing) {
                close_toplevel_with_fade(m_active_toplevel);
            }
            return true;
        }

        // Dedicated Fullscreen Space (workspace_id >= 100) or focus-less workspace fallback:
        // Resolve the Space owner window directly so Alt+F4 closes it without opening the Power Dialog.
        if (const Workspace* ws = WorkspaceManager::instance().active_workspace()) {
            if (ws->kind == WorkspaceKind::Fullscreen && ws->owner_window_id != 0) {
                for (const auto& w : m_toplevels) {
                    if (w && reinterpret_cast<uint64_t>(w.get()) == ws->owner_window_id) {
                        if (!w->is_closing) {
                            close_toplevel_with_fade(w.get());
                        }
                        return true;
                    }
                }
                for (const auto& xw : m_xwayland_surfaces) {
                    if (xw && reinterpret_cast<uint64_t>(xw.get()) == ws->owner_window_id) {
                        if (!xw->is_closing) {
                            close_xwayland_with_fade(xw.get());
                        }
                        return true;
                    }
                }
            }
        }

        if (active_ws >= 100) {
            for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                const auto& w = *it;
                if (w && w->state_machine.state() != WindowState::Minimized && matches_active_ws(w.get())) {
                    if (!w->is_closing) {
                        close_toplevel_with_fade(w.get());
                    }
                    return true;
                }
            }
            for (auto it = m_xwayland_surfaces.rbegin(); it != m_xwayland_surfaces.rend(); ++it) {
                const auto& xw = *it;
                if (xw && xw->state_machine.state() != WindowState::Minimized && matches_active_ws(xw.get())) {
                    if (!xw->is_closing) {
                        close_xwayland_with_fade(xw.get());
                    }
                    return true;
                }
            }
        }
        return false;
    }

void WlrootsBackend::sync_focus_for_workspace(uint32_t ws_id) noexcept {
        sync_dock_layer_visibility();
        if (m_suppress_workspace_focus_sync) {
            return;
        }
        auto on_ws_top = [ws_id](const ToplevelWrapper* w) {
            if (!w) return false;
            return w->workspace_id == ws_id ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == ws_id;
        };
        auto on_ws_xw = [ws_id](const XwaylandWrapper* w) {
            if (!w) return false;
            return w->workspace_id == ws_id ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == ws_id;
        };

        if (m_is_locked) {
            return;
        }
        if (m_active_toplevel && !on_ws_top(m_active_toplevel)) {
            m_active_toplevel = nullptr;
        }
        if (m_active_xwayland && !on_ws_xw(m_active_xwayland)) {
            m_active_xwayland = nullptr;
        }
        if (!m_active_toplevel && !m_active_xwayland) {
            ToplevelWrapper* top_ws = nullptr;
            for (const auto& w : m_toplevels) {
                if (w && on_ws_top(w.get()) &&
                    w->state_machine.state() != WindowState::Minimized &&
                    !w->is_closing) {
                    top_ws = w.get();
                }
            }
            if (top_ws && top_ws->toplevel && top_ws->toplevel->base && top_ws->toplevel->base->surface) {
                m_active_toplevel = top_ws;
                FocusManager::instance().set_keyboard_focus(top_ws->toplevel->base->surface);
                if (TinexusServer::instance()) {
                    std::string app_id_str = top_ws->toplevel->app_id ? get_canonical_app_id(top_ws->toplevel->app_id) : "";
                    std::string title_str = top_ws->toplevel->title ? top_ws->toplevel->title : app_id_str;
                    TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, top_ws->is_fullscreen);
                }
                return;
            }
            XwaylandWrapper* xw_ws = nullptr;
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && on_ws_xw(xw.get()) &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    !xw->is_closing) {
                    xw_ws = xw.get();
                }
            }
            if (xw_ws && xw_ws->xsurface && xw_ws->xsurface->surface) {
                m_active_xwayland = xw_ws;
                FocusManager::instance().set_keyboard_focus(xw_ws->xsurface->surface);
                if (TinexusServer::instance()) {
                    std::string app_id_str = xw_ws->xsurface->c_class ? get_canonical_app_id(xw_ws->xsurface->c_class) : "";
                    std::string title_str = xw_ws->xsurface->title ? xw_ws->xsurface->title : app_id_str;
                    TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, xw_ws->is_fullscreen);
                }
            } else {
                FocusManager::instance().set_keyboard_focus(nullptr);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_focused_window("", "", false, false);
                }
            }
        }
    }

SnapMode WlrootsBackend::detect_snap_zone(double cx, double cy, struct wlr_output* out) const {
        if (!out) return SnapMode::None;
        OutputGeometry out_geom = get_output_geometry(out);
        if (out_geom.logical_width <= 0 || out_geom.logical_height <= 0) return SnapMode::None;

        const int edge_thresh = 16;
        const int corner_thresh = 64;

        // Top edge trigger: activate snap when cursor reaches the usable work area boundary (below TopBar) + threshold tolerance
        const int32_t top_trigger_boundary = out_geom.work_y + edge_thresh;
        if (cy <= top_trigger_boundary) {
            if (cx <= out_geom.global_x + corner_thresh) return SnapMode::TopLeft;
            if (cx >= out_geom.global_x + out_geom.logical_width - corner_thresh) return SnapMode::TopRight;
            return SnapMode::Top;
        }
        if (cy >= out_geom.global_y + out_geom.logical_height - edge_thresh) {
            if (cx <= out_geom.global_x + corner_thresh) return SnapMode::BottomLeft;
            if (cx >= out_geom.global_x + out_geom.logical_width - corner_thresh) return SnapMode::BottomRight;
            return SnapMode::None;
        }
        if (cx <= out_geom.global_x + edge_thresh) {
            if (cy <= out_geom.global_y + corner_thresh) return SnapMode::TopLeft;
            if (cy >= out_geom.global_y + out_geom.logical_height - corner_thresh) return SnapMode::BottomLeft;
            return SnapMode::Left;
        }
        if (cx >= out_geom.global_x + out_geom.logical_width - edge_thresh) {
            if (cy <= out_geom.global_y + corner_thresh) return SnapMode::TopRight;
            if (cy >= out_geom.global_y + out_geom.logical_height - corner_thresh) return SnapMode::BottomRight;
            return SnapMode::Right;
        }

        return SnapMode::None;
    }

void WlrootsBackend::toplevel_set_fullscreen(ToplevelWrapper* wrapper, bool fullscreen) {
        log::info("[FullscreenDebug] toplevel_set_fullscreen() called: wrapper={}, app_id='{}', requested_fullscreen={}, is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->toplevel && wrapper->toplevel->app_id) ? wrapper->toplevel->app_id : "unknown",
                  fullscreen,
                  wrapper ? wrapper->is_fullscreen : false);
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->initialized || !wrapper->scene_tree) return;
        const bool protocol_stuck_fs = !fullscreen &&
            (wrapper->toplevel->current.fullscreen || wrapper->toplevel->requested.fullscreen);
        if (wrapper->is_fullscreen == fullscreen && !protocol_stuck_fs) {
            if (fullscreen) {
                uint32_t fs_id = WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper));
                if (fs_id != 0) WorkspaceManager::instance().switch_workspace(fs_id);
                struct wlr_output* out = get_output_for_toplevel(wrapper);
                OutputGeometry out_geom = get_output_geometry(out);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, out_geom.global_x, out_geom.global_y);
            }
            wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
            return;
        }
        wrapper->is_fullscreen = fullscreen;
        if (fullscreen) {
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            if (!wrapper->is_maximized) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = wrapper->toplevel->base->current.geometry.width;
                wrapper->saved_height = wrapper->toplevel->base->current.geometry.height;
                if (wrapper->saved_width <= 0 && wrapper->toplevel->base->surface) {
                    wrapper->saved_width = wrapper->toplevel->base->surface->current.width;
                }
                if (wrapper->saved_height <= 0 && wrapper->toplevel->base->surface) {
                    wrapper->saved_height = wrapper->toplevel->base->surface->current.height;
                }
                if (wrapper->saved_width <= 0) wrapper->saved_width = 800;
                if (wrapper->saved_height <= 0) wrapper->saved_height = 600;
                wrapper->state_machine.update_floating_geometry(wrapper->saved_x, wrapper->saved_y, wrapper->saved_width, wrapper->saved_height);
            }
            wrapper->was_maximized_before_fullscreen = wrapper->is_maximized;
            const auto* cur_ws = WorkspaceManager::instance().get_workspace(wrapper->workspace_id);
            if (!cur_ws || cur_ws->kind != WorkspaceKind::Fullscreen) {
                wrapper->restore_workspace_id = wrapper->workspace_id;
            }
            struct wlr_output* out = get_output_for_toplevel(wrapper);
            OutputGeometry out_geom = get_output_geometry(out);
            WindowBox output_box = out_geom.full_box();
            wrapper->state_machine.request_fullscreen(output_box);

            struct wlr_scene_tree* fs_tree = m_scene_tree_normal ? wlr_scene_tree_create(m_scene_tree_normal) : nullptr;
            std::string label = (wrapper->toplevel->app_id && wrapper->toplevel->app_id[0])
                ? get_canonical_app_id(wrapper->toplevel->app_id)
                : ((wrapper->toplevel->title && wrapper->toplevel->title[0]) ? wrapper->toplevel->title : "Fullscreen");
            m_suppress_workspace_focus_sync = true;
            uint32_t fs_ws_id = WorkspaceManager::instance().promote_to_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->restore_workspace_id,
                wrapper->was_maximized_before_fullscreen,
                label,
                fs_tree);
            wrapper->workspace_id = fs_ws_id;
            m_suppress_workspace_focus_sync = false;
            if (fs_tree) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, fs_tree);
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
            } else {
                elevate_window_node(wrapper->scene_tree);
            }

            log::info("[Window] Fullscreen window to {}x{} at ({}, {})", output_box.width, output_box.height, output_box.x, output_box.y);
            wlr_scene_node_set_position(&wrapper->scene_tree->node, output_box.x, output_box.y);
            wlr_xdg_toplevel_set_fullscreen(wrapper->toplevel, true);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, output_box.width), std::max(0, output_box.height));
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, true);
            }
            focus_toplevel(wrapper);
            mark_output_overlay_dirty(get_output_for_toplevel(wrapper), true);
        } else {
            m_suppress_workspace_focus_sync = true;
            const uint32_t restore_ws = WorkspaceManager::instance().exit_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->scene_tree,
                wrapper->restore_workspace_id,
                m_scene_tree_normal);
            wrapper->workspace_id = restore_ws;
            m_suppress_workspace_focus_sync = false;

            // Always clear XDG FULLSCREEN bit first even when restoring to Maximized
            wlr_xdg_toplevel_set_fullscreen(wrapper->toplevel, false);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, false);
            }
            if (wrapper->frame && wrapper->toplevel) {
                TinexusDecorationManager::instance().set_toplevel_fullscreen(wrapper->toplevel, false);
            }

            const bool restore_max = wrapper->is_maximized || wrapper->was_maximized_before_fullscreen;
            wrapper->was_maximized_before_fullscreen = false;
            if (restore_max) {
                wrapper->is_maximized = false;
                toplevel_set_maximized(wrapper, true, false);
            } else {
                wrapper->state_machine.request_restore();
                auto norm = wrapper->state_machine.geometry().normal_geom;
                if (norm.width <= 0) norm.width = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
                if (norm.height <= 0) norm.height = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
                log::info("[Window] Restore fullscreen window to {}x{} at ({}, {})", norm.width, norm.height, norm.x, norm.y);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, norm.x, norm.y);
                wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));
            }
            // KI-062: do not steal focus when a background fullscreen Space exits fullscreen.
            if (restore_ws == WorkspaceManager::instance().active_workspace_id()) {
                focus_toplevel(wrapper);
            }
            mark_output_overlay_dirty(get_output_for_toplevel(wrapper), true);
        }
        if (fullscreen && wrapper->frame && wrapper->toplevel) {
            TinexusDecorationManager::instance().set_toplevel_fullscreen(wrapper->toplevel, true);
        }
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::begin_interactive_move(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Move;
        m_grabbed_toplevel = wrapper;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        elevate_window_node(wrapper->scene_tree);
        log::info("[Window] Started interactive move grab");
    }

void WlrootsBackend::begin_interactive_resize(ToplevelWrapper* wrapper, uint32_t edges) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Resize;
        m_grabbed_toplevel = wrapper;
        m_grab_edges = edges;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_geobox = wrapper->toplevel->base->current.geometry;
        if (m_grab_geobox.width <= 0) {
            m_grab_geobox.width = 800;
        }
        if (m_grab_geobox.height <= 0) {
            m_grab_geobox.height = 600;
        }

        wlr_xdg_toplevel_set_resizing(wrapper->toplevel, true);
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
        set_cursor_for_resize_edges(edges);
        log::info("[Window] Started interactive resize grab (edges={})", edges);
    }

void WlrootsBackend::handle_toplevel_request_move(struct wl_listener* listener, void* data) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_move);
        wrapper->backend->begin_interactive_move(wrapper);
    }

void WlrootsBackend::handle_toplevel_request_resize(struct wl_listener* listener, void* data) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_resize);
        auto* event = static_cast<struct wlr_xdg_toplevel_resize_event*>(data);
        wrapper->backend->begin_interactive_resize(wrapper, event->edges);
    }

void WlrootsBackend::begin_xwayland_interactive_move(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Move;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_xwayland = wrapper;
        m_grabbed_toplevel = nullptr;
        elevate_window_node(wrapper->scene_tree);
        log::info("[XWayland] Started interactive move grab for wrapper {}", static_cast<void*>(wrapper));
    }

void WlrootsBackend::begin_xwayland_interactive_resize(XwaylandWrapper* wrapper, uint32_t edges) {
        if (!wrapper || !wrapper->scene_tree || !wrapper->xsurface) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Resize;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_geobox.width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        m_grab_geobox.height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        m_grab_edges = edges;
        m_grab_xwayland = wrapper;
        m_grabbed_toplevel = nullptr;

        set_cursor_for_resize_edges(edges);
        log::info("[XWayland] Started interactive resize grab (edges={})", edges);
    }

} // namespace tinexus::comp
