// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::mark_all_outputs_overlay_dirty(bool schedule_frame) {
        for (auto& out : m_outputs) {
            if (out) {
                out->mark_overlay_dirty(schedule_frame);
            }
        }
    }

void WlrootsBackend::mark_output_overlay_dirty(struct wlr_output* output, bool schedule_frame) {
        if (!output) {
            mark_all_outputs_overlay_dirty(schedule_frame);
            return;
        }
        for (auto& out : m_outputs) {
            if (out && out->get_wlr_output() == output) {
                out->mark_overlay_dirty(schedule_frame);
                return;
            }
        }
    }

void WlrootsBackend::mark_layer_namespace_outputs_dirty(const char* ns_a, const char* ns_b, bool schedule_frame) {
        bool found = false;
        for (const auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->output || !lw->layer_surface->wl_namespace) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if ((ns_a && std::strcmp(ns, ns_a) == 0) || (ns_b && std::strcmp(ns, ns_b) == 0)) {
                mark_output_overlay_dirty(lw->layer_surface->output, schedule_frame);
                found = true;
            }
        }
        if (!found) {
            mark_all_outputs_overlay_dirty(schedule_frame);
        }
    }

void WlrootsBackend::update_snap_preview(SnapMode new_snap, struct wlr_output* out) {
        struct wlr_output* prev_out = m_snap_preview_output;
        if (new_snap != SnapMode::None && out != nullptr) {
            const bool changed = (m_snap_preview_mode != new_snap) ||
                                 (m_snap_preview_output != out) ||
                                 !m_snap_preview_visible;
            if (changed) {
                if (!m_snap_preview_visible && m_snap_preview_spring.value <= 0.001) {
                    m_snap_preview_spring.reset(0.0, 1.0);
                } else {
                    m_snap_preview_spring.target = 1.0;
                }
                m_snap_preview_visible   = true;
                m_snap_preview_mode      = new_snap;
                set_snap_preview_output(out);
                m_snap_preview_animating = true;
                if (prev_out && prev_out != out) {
                    mark_output_overlay_dirty(prev_out, true);
                }
                mark_output_overlay_dirty(out, true);
            }
        } else {
            if (m_snap_preview_visible) {
                m_snap_preview_visible   = false;
                m_snap_preview_spring.target = 0.0;
                m_snap_preview_animating = true;
                mark_output_overlay_dirty(prev_out, true);
            }
        }
    }

void WlrootsBackend::query_output_composite_info(struct wlr_output* output,
                                     OutputCompositeInfo& out_info) {
        out_info = OutputCompositeInfo{};
        out_info.overlay_scene  = m_overlay_scene;
        out_info.top_layer_tree = m_scene_tree_top;

        auto& ws_mgr = WorkspaceManager::instance();
        const bool in_space_transition = ws_mgr.has_active_animation() || ws_mgr.in_gesture();
        const uint32_t active_ws_id = ws_mgr.active_workspace_id();

        // Fullscreen scanout bypass & chrome hiding ONLY apply when settled on the active Space
        if (!in_space_transition) {
            for (const auto& top : m_toplevels) {
                if (top && top->is_fullscreen && top->workspace_id == active_ws_id) {
                    struct wlr_output* top_out = get_output_for_toplevel(top.get());
                    if (top_out == output) { out_info.fullscreen_active = true; break; }
                }
            }
            if (!out_info.fullscreen_active) {
                for (const auto& xw : m_xwayland_surfaces) {
                    if (xw && xw->is_fullscreen && xw->workspace_id == active_ws_id) {
                        struct wlr_output* xw_out = get_output_for_xwayland(xw.get());
                        if (xw_out == output) { out_info.fullscreen_active = true; break; }
                    }
                }
            }
        }

        // Modal / visible overlay check
        out_info.is_locked = m_is_locked;
        if (m_is_locked) {
            out_info.has_modal_overlay   = true;
            out_info.has_visible_overlay = true;
        }
        if (!m_alttab_snapshot.empty()) {
            out_info.has_modal_overlay   = true;
            out_info.has_visible_overlay = true;
        }
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            if (!lw->layer_surface->surface->mapped) continue;
            if (lw->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY) {
                out_info.has_modal_overlay   = true;
                out_info.has_visible_overlay = true;
            } else if (lw->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
                out_info.has_visible_overlay = true;
            }
        }
        if (m_snap_preview_mode != SnapMode::None &&
            (m_snap_preview_visible || m_snap_preview_spring.value > 0.001)) {
            out_info.has_snap_preview = true;
            out_info.has_visible_overlay = true;
        }

        // Build blur_targets from blur-registered layer surfaces & toplevels on this output
        const float scale = output->scale > 0.0f ? output->scale : 1.0f;
        struct wlr_box out_box{};
        wlr_output_layout_get_box(m_output_layout, output, &out_box);

        auto emit_blur_box = [&](int32_t sx, int32_t sy, int32_t rw, int32_t rh,
                                 float corner_r_logical, uint32_t tint_hex, int32_t radius) {
            if (rw <= 0 || rh <= 0) return;
            BlurTargetBox tb{};
            tb.x      = static_cast<int32_t>(std::lround((sx - out_box.x) * scale));
            tb.y      = static_cast<int32_t>(std::lround((sy - out_box.y) * scale));
            tb.width  = static_cast<int32_t>(std::lround(rw * scale));
            tb.height = static_cast<int32_t>(std::lround(rh * scale));
            tb.corner_radius = corner_r_logical * scale;
            const float a = static_cast<float>(tint_hex & 0xFF) / 255.0f;
            const float r = static_cast<float>((tint_hex >> 24) & 0xFF) / 255.0f;
            const float g = static_cast<float>((tint_hex >> 16) & 0xFF) / 255.0f;
            const float b = static_cast<float>((tint_hex >> 8) & 0xFF) / 255.0f;
            // kCompositeFragSrc performs mix(rgb, u_tint.rgb, u_tint.a) expecting straight RGB
            tb.tint_rgba[0] = r;
            tb.tint_rgba[1] = g;
            tb.tint_rgba[2] = b;
            tb.tint_rgba[3] = a;
            tb.vibrancy = BlurManager::instance().config().vibrancy;
            tb.opacity  = 1.0f;
            tb.radius   = radius > 0 ? radius : 24;
            tb.is_snap_preview = false;
            out_info.blur_targets.push_back(tb);
        };

        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            struct wlr_surface* surf = lw->layer_surface->surface;
            if (!surf->mapped) continue;
            if (lw->layer_surface->output != output) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            const std::string ns_str = ns ? ns : "";
            const bool is_blurred = BlurManager::instance().is_surface_blurred(surf) ||
                                    (!BlurManager::instance().is_surface_explicitly_unset(surf) &&
                                     BlurManager::instance().is_namespace_blurred(ns_str));
            if (!is_blurred) continue;

            struct wlr_scene_layer_surface_v1* sl = lw->scene_layer;
            if (!sl || !sl->tree) continue;
            int sx = 0, sy = 0;
            wlr_scene_node_coords(&sl->tree->node, &sx, &sy);
            const int sw = static_cast<int>(surf->current.width);
            const int sh = static_cast<int>(surf->current.height);
            if (sw <= 0 || sh <= 0) continue;

            float cr = 0.0f;
            if (ns && (strcmp(ns, "tinexus-dock") == 0 || strcmp(ns, "dock") == 0)) cr = 22.0f;
            else if (ns && (strcmp(ns, "dock-menu") == 0 || strcmp(ns, "dock-stacks") == 0)) cr = 14.0f;
            else if (ns && (strcmp(ns, "tinexus-launcher") == 0 || strcmp(ns, "launcher") == 0)) cr = 18.0f;
            else if (ns && (strcmp(ns, "tinexus-notifications") == 0 || strcmp(ns, "notifications") == 0)) cr = 16.0f;
            else if (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0 || strcmp(ns, "tinexus-panel") == 0)) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-tray-popup") == 0) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-alttab") == 0) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-desktop-menu") == 0) cr = 12.0f;

            const BlurSurfaceState* st = BlurManager::instance().get_surface_state(surf);
            const bool is_tray_popup_ns = (ns && strcmp(ns, "tinexus-tray-popup") == 0);
            const bool is_desktop_menu_ns = (ns && strcmp(ns, "tinexus-desktop-menu") == 0);
            if (is_desktop_menu_ns && lw->layer_surface->current.layer < ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
                // Backdrop-scene layers (BACKGROUND/BOTTOM) would have their own pixels blurred by Pass 2b.
                continue;
            }
            const bool is_dock_ns_tint = (ns && (strcmp(ns, "dock") == 0 || strcmp(ns, "tinexus-dock") == 0));
            const bool is_launcher_ns_tint = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            const bool is_notif_ns_tint = (ns && (strcmp(ns, "notifications") == 0 || strcmp(ns, "tinexus-notifications") == 0));
            const auto ns_blur_it = m_surface_blur_regions.find(ns_str);
            const bool has_ipc_blur_regions = (ns_blur_it != m_surface_blur_regions.end());
            if ((is_tray_popup_ns || is_desktop_menu_ns) && !has_ipc_blur_regions && !(st && st->has_custom_region)) {
                // Full-screen overlay: never blur unless client sent a tight custom region
                continue;
            }
            const bool has_tight_region = has_ipc_blur_regions ||
                                          (st && st->has_custom_region) ||
                                          (is_dock_ns_tint && m_has_dock_blur_rect) ||
                                          (is_launcher_ns_tint && m_has_launcher_blur_rect);
            if (is_notif_ns_tint && !has_tight_region) {
                // Avoid accidental full-screen blur for notifications without a tight region
                continue;
            }
            const bool is_alttab_ns_tint = (ns && strcmp(ns, "tinexus-alttab") == 0);
            const bool clear_qml_owned_tint =
                is_tray_popup_ns || is_desktop_menu_ns || is_alttab_ns_tint ||
                (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0)) ||
                ((is_dock_ns_tint || is_launcher_ns_tint || is_notif_ns_tint) && has_tight_region);

            const uint32_t tint_hex = clear_qml_owned_tint
                ? 0x00000000u
                : (st ? st->tint : BlurManager::instance().config().tint);
            const int32_t radius = st ? st->radius : BlurManager::instance().config().radius;
            if (st && st->corner_radius > 0.0f) {
                cr = st->corner_radius;
            }

            const bool is_launcher_ns = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            const bool launcher_blur_allowed = is_launcher_ns && (
                (m_has_launcher_blur_rect && m_launcher_blur_visible && m_launcher_blur_w > 0 && m_launcher_blur_h > 0) ||
                (!m_has_launcher_blur_rect && st && st->has_custom_region));
            if (is_launcher_ns && m_has_launcher_blur_rect && !launcher_blur_allowed) {
                continue;
            }
            if (launcher_blur_allowed && sw >= out_box.width - 4 && sh >= out_box.height - 4) {
                BlurTargetBox backdrop_tb{};
                backdrop_tb.x = static_cast<int32_t>(std::lround((sx - out_box.x) * scale));
                backdrop_tb.y = static_cast<int32_t>(std::lround((sy - out_box.y) * scale));
                backdrop_tb.width = static_cast<int32_t>(std::lround(sw * scale));
                backdrop_tb.height = static_cast<int32_t>(std::lround(sh * scale));
                backdrop_tb.corner_radius = 0.0f;
                if (m_dark_mode) {
                    backdrop_tb.tint_rgba[0] = 26.0f / 255.0f;
                    backdrop_tb.tint_rgba[1] = 25.0f / 255.0f;
                    backdrop_tb.tint_rgba[2] = 23.0f / 255.0f;
                    backdrop_tb.tint_rgba[3] = 0.24f;
                } else {
                    backdrop_tb.tint_rgba[0] = 248.0f / 255.0f;
                    backdrop_tb.tint_rgba[1] = 247.0f / 255.0f;
                    backdrop_tb.tint_rgba[2] = 243.0f / 255.0f;
                    backdrop_tb.tint_rgba[3] = 0.22f;
                }
                backdrop_tb.vibrancy = 1.08f;
                backdrop_tb.opacity = 1.0f;
                backdrop_tb.radius = 7;
                backdrop_tb.is_snap_preview = false;
                out_info.blur_targets.push_back(backdrop_tb);
            }

            if (has_ipc_blur_regions) {
                const auto& entry = ns_blur_it->second;
                if (!entry.has_active || !entry.active.visible || entry.active.rects.empty()) {
                    continue;
                }
                for (const auto& br : entry.active.rects) {
                    const int rx0 = std::max(0, br.x);
                    const int ry0 = std::max(0, br.y);
                    const int rx1 = std::min(sw, br.x + br.w);
                    const int ry1 = std::min(sh, br.y + br.h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    const float eff_op = std::clamp(br.opacity, 0.0f, 1.0f);
                    if (eff_op <= 0.005f) continue;
                    const float rect_cr = (br.corner_radius >= 0.0f) ? br.corner_radius : cr;
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    if (!out_info.blur_targets.empty()) {
                        out_info.blur_targets.back().opacity = eff_op;
                    }
                }
                continue;
            }

            if (st && st->has_custom_region) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(
                    const_cast<pixman_region32_t*>(&st->region), &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    float rect_cr = cr;
                    if (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0) &&
                        ry0 == 0 && rw >= (sw - 4) && (rh <= 36 || rh >= (sh - 4))) {
                        rect_cr = 0.0f;
                    } else if (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0)) {
                        rect_cr = (rh <= 64) ? std::min(28.0f, static_cast<float>(rh) * 0.5f) : 18.0f;
                    }
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                }
                continue;
            }

            const bool is_dock_ns = (ns && (strcmp(ns, "dock") == 0 || strcmp(ns, "tinexus-dock") == 0));
            if (is_dock_ns && m_shell_appgrid_blur_active) {
                continue;
            }
            if (is_dock_ns && m_has_dock_blur_rect) {
                if (m_dock_blur_visible && m_dock_blur_w > 0 && m_dock_blur_h > 0) {
                    const int rx0 = std::max(0, m_dock_blur_x);
                    const int ry0 = std::max(0, m_dock_blur_y);
                    const int rx1 = std::min(sw, m_dock_blur_x + m_dock_blur_w);
                    const int ry1 = std::min(sh, m_dock_blur_y + m_dock_blur_h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw > 0 && rh > 0) {
                        const float rect_cr = (m_dock_blur_radius > 0.0f) ? m_dock_blur_radius : cr;
                        emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    }
                }
                continue;
            }

            const bool uses_input_mask = (ns && (strcmp(ns, "dock") == 0 ||
                                                 strcmp(ns, "tinexus-dock") == 0 ||
                                                 strcmp(ns, "tinexus-shell") == 0 ||
                                                 strcmp(ns, "topbar") == 0));
            if (uses_input_mask) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(&surf->input_region, &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    // Top bar strip uses crisp square corners while notch/flyouts stay rounded
                    float rect_cr = cr;
                    const bool is_shell_ns_blur = (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0);
                    const bool is_full_appgrid_blur = is_shell_ns_blur && (rh >= sh - 4);
                    if (is_shell_ns_blur &&
                        ry0 == 0 && rw >= (sw - 4) && (rh <= 36 || rh >= (sh - 4))) {
                        rect_cr = 0.0f;
                    }
                    if (is_full_appgrid_blur &&
                        (!m_shell_appgrid_blur_active || m_shell_appgrid_blur_opacity <= 0.001f)) {
                        continue;
                    }
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    if (is_full_appgrid_blur && !out_info.blur_targets.empty()) {
                        out_info.blur_targets.back().opacity = m_shell_appgrid_blur_opacity;
                    }
                }
                continue;
            }

            if (is_launcher_ns) {
                if (m_has_launcher_blur_rect && m_launcher_blur_visible && m_launcher_blur_w > 0 && m_launcher_blur_h > 0) {
                    const int rx0 = std::max(0, m_launcher_blur_x);
                    const int ry0 = std::max(0, m_launcher_blur_y);
                    const int rx1 = std::min(sw, m_launcher_blur_x + m_launcher_blur_w);
                    const int ry1 = std::min(sh, m_launcher_blur_y + m_launcher_blur_h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw > 0 && rh > 0) {
                        const float rect_cr = (m_launcher_blur_radius > 0.0f) ? m_launcher_blur_radius : cr;
                        emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    }
                }
                continue;
            }

            if (ns && strcmp(ns, "tinexus-alttab") == 0) {
                continue;
            }

            emit_blur_box(sx, sy, sw, sh, cr, tint_hex, radius);
        }

        // Also support org_kde_kwin_blur on mapped non-layer-shell toplevel windows
        for (const auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->toplevel->base->surface) continue;
            struct wlr_surface* surf = top->toplevel->base->surface;
            if (!surf->mapped || !top->scene_tree) continue;
            if (!BlurManager::instance().is_surface_blurred(surf)) continue;
            if (get_output_for_toplevel(top.get()) != output) continue;

            const BlurSurfaceState* st = BlurManager::instance().get_surface_state(surf);
            const uint32_t tint_hex = st ? st->tint : BlurManager::instance().config().tint;
            const int32_t radius = st ? st->radius : BlurManager::instance().config().radius;
            const float cr = (st && st->corner_radius > 0.0f) ? st->corner_radius : 12.0f;
            const int sw = static_cast<int>(surf->current.width);
            const int sh = static_cast<int>(surf->current.height);
            const bool has_decor_offset = (top->frame && !top->is_fullscreen);
            int sx = top->scene_tree->node.x + (has_decor_offset ? 1 : 0);
            int sy = top->scene_tree->node.y + (has_decor_offset ? 29 : 0);

            if (st && st->has_custom_region) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(
                    const_cast<pixman_region32_t*>(&st->region), &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    emit_blur_box(sx + rx0, sy + ry0, rx1 - rx0, ry1 - ry0, cr, tint_hex, radius);
                }
            } else {
                emit_blur_box(sx, sy, sw, sh, cr, tint_hex, radius);
            }
        }

        // Snap preview composite box (sprung frosted-glass preview on dragged output)
        if (m_snap_preview_mode != SnapMode::None &&
            (m_snap_preview_visible || m_snap_preview_spring.value > 0.001) &&
            m_snap_preview_output == output) {
            OutputGeometry og = get_output_geometry(output);
            WorkArea wa = og.work_area();
            WindowBox sb = WindowStateMachine::compute_snap_box(m_snap_preview_mode, wa);
            const double spring_v = std::clamp(m_snap_preview_spring.value, 0.0, 1.0);
            const int32_t inset = static_cast<int32_t>(std::lround(16.0 - 12.0 * spring_v));
            const int32_t px = sb.x + inset;
            const int32_t py = sb.y + inset;
            const int32_t pw = std::max(1, sb.width - 2 * inset);
            const int32_t ph = std::max(1, sb.height - 2 * inset);
            float sp_opacity = static_cast<float>(spring_v);
            BlurTargetBox prev_box{};
            prev_box.x      = static_cast<int32_t>(std::lround((px - out_box.x) * scale));
            prev_box.y      = static_cast<int32_t>(std::lround((py - out_box.y) * scale));
            prev_box.width  = static_cast<int32_t>(std::lround(pw * scale));
            prev_box.height = static_cast<int32_t>(std::lround(ph * scale));
            prev_box.corner_radius = 12.0f * scale;
            prev_box.tint_rgba[0] = 0.32f * 0.26f * sp_opacity;
            prev_box.tint_rgba[1] = 0.56f * 0.26f * sp_opacity;
            prev_box.tint_rgba[2] = 0.88f * 0.26f * sp_opacity;
            prev_box.tint_rgba[3] = 0.26f * sp_opacity;
            prev_box.vibrancy      = 1.15f;
            prev_box.opacity       = sp_opacity;
            prev_box.radius        = 24;
            prev_box.is_snap_preview = true;
            out_info.snap_preview_box = prev_box;
            out_info.blur_targets.push_back(prev_box);
        }
    }

struct wlr_scene* WlrootsBackend::get_overlay_scene() const noexcept {
        return m_overlay_scene;
    }

bool WlrootsBackend::has_active_overlay_animations() const {
        return m_snap_preview_animating;
    }

bool WlrootsBackend::can_use_gpu_previews() const noexcept {
        return m_wlr_renderer &&
               wlr_renderer_is_gles2(m_wlr_renderer) &&
               BlurManager::instance().is_gles2_ready() &&
               !BlurManager::instance().is_software_gl() &&
               !m_live_preview_sw_fallback &&
               m_preview_shm_reader.is_open();
    }

bool WlrootsBackend::is_live_preview_gpu_active() const noexcept {
        return can_use_gpu_previews() && m_preview_shell_acked_gpu;
    }

void WlrootsBackend::log_preview_mode_status(const char* reason) const noexcept {
        const bool gpu_active = is_live_preview_gpu_active();
        const bool shm_open = m_preview_shm_reader.is_open();
        const bool sw_gl = BlurManager::instance().is_software_gl();
        const std::string ren = BlurManager::instance().gl_renderer_string();
        log::info("[PreviewMode] reason='{}' active_path={} shm_open={} shell_ack={} sw_gl={} sw_fallback={} hq_filter={} renderer='{}'",
                  reason ? reason : "state",
                  gpu_active ? "gpu" : "shm",
                  shm_open,
                  m_preview_shell_acked_gpu,
                  sw_gl,
                  m_live_preview_sw_fallback,
                  m_preview_hq_filter,
                  ren.empty() ? "pixman/none" : ren);
    }

void WlrootsBackend::set_preview_slots_shm_name(const std::string& shm_name) noexcept {
        if (shm_name.empty()) return;
        // Defense in depth: refuse takeover while a different live owner PID still holds the slot table.
        if (m_preview_shm_reader.is_open() && m_preview_shm_reader.shm_name() != shm_name) {
            const uint64_t existing_pid = m_preview_shm_reader.surface_pid();
            if (existing_pid > 0 && ::kill(static_cast<pid_t>(existing_pid), 0) == 0) {
                log::warn("[LivePreview] Refusing preview SHM takeover '{}' while owner pid={} is alive ('{}')",
                          shm_name, existing_pid, m_preview_shm_reader.shm_name());
                return;
            }
        }
        m_preview_shell_acked_gpu = false;
        if (m_preview_shm_reader.open(shm_name)) {
            log::info("[LivePreview] Opened preview slot SHM '{}' (can_use_gpu={})",
                      shm_name, can_use_gpu_previews());
            log_preview_mode_status("shm-opened");
            mark_all_outputs_overlay_dirty(true);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_preview_mode_state(can_use_gpu_previews());
            }
        } else {
            log::warn("[LivePreview] Failed to open preview slot SHM '{}'", shm_name);
            log_preview_mode_status("shm-open-failed");
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_preview_mode_state(false);
            }
        }
        update_thumb_timer_state();
    }

void WlrootsBackend::on_shell_client_disconnected(uint32_t owner_pid) noexcept {
        m_preview_shm_reader.close();
        m_preview_shell_acked_gpu = false;
        m_shell_appgrid_blur_active = false;
        m_shell_appgrid_blur_opacity = 0.0f;
        m_surface_blur_regions.erase("tinexus-shell");
        m_surface_blur_regions.erase("tinexus-alttab");

        if (m_swipe_ws_engaged) {
            WorkspaceManager::instance().end_gesture_swipe(true);
            m_swipe_ws_engaged = false;
        }
        m_active_swipe_gesture = false;
        m_swipe_axis = SwipeAxis::Undecided;
        m_swipe_started_in_appgrid = false;
        m_swipe_vertical_triggered = false;
        m_swipe_accum_dx = 0.0;
        m_swipe_accum_dy = 0.0;

        if (m_seat && m_seat->keyboard_state.focused_surface) {
            struct wl_resource* res = m_seat->keyboard_state.focused_surface->resource;
            if (res && owner_pid != 0) {
                pid_t focused_pid = 0;
                wl_client_get_credentials(wl_resource_get_client(res), &focused_pid, nullptr, nullptr);
                if (focused_pid == static_cast<pid_t>(owner_pid)) {
                    wlr_seat_keyboard_clear_focus(m_seat);
                }
            }
        }

        sync_dock_layer_visibility();
        update_thumb_timer_state();
        mark_all_outputs_overlay_dirty(true);
        log::info("[LivePreview] Shell client disconnected (pid={}) — reset preview SHM, overview/blur state, and gesture/focus grabs",
                  owner_pid);
        log_preview_mode_status("shell-disconnected");
    }

void WlrootsBackend::on_preview_client_ack(bool live_gpu_active, uint32_t session_id) noexcept {
        (void)session_id;
        m_preview_shell_acked_gpu = (live_gpu_active && can_use_gpu_previews());
        log_preview_mode_status(live_gpu_active ? "shell-ack-gpu" : "shell-ack-shm");
        update_thumb_timer_state();
        mark_all_outputs_overlay_dirty(true);
    }

void WlrootsBackend::maybe_retry_gpu_preview_after_backoff(int64_t now_ms) noexcept {
        if (!m_live_preview_sw_fallback || !m_preview_shm_reader.is_open()) return;
        if (!m_wlr_renderer || !wlr_renderer_is_gles2(m_wlr_renderer) ||
            !BlurManager::instance().is_gles2_ready() ||
            BlurManager::instance().is_software_gl()) {
            return;
        }
        if (now_ms < m_preview_retry_after_ms) return;
        m_live_preview_sw_fallback = false;
        m_preview_slow_frames = 0;
        m_preview_fast_frames = 0;
        m_preview_hq_filter = !BlurManager::instance().is_virtual_gl();
        m_preview_shell_acked_gpu = false;
        log::info("[PreviewMode] Backoff elapsed — retrying live GPU preview path (hq_filter={})",
                  m_preview_hq_filter);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_preview_mode_state(can_use_gpu_previews());
        }
        update_thumb_timer_state();
    }

void WlrootsBackend::send_surface_tree_frame_done(struct wlr_surface* root, const struct timespec* now) noexcept {
        if (!root || !now) return;
        wlr_surface_for_each_surface(root,
            [](struct wlr_surface* s, int /*sx*/, int /*sy*/, void* data) {
                if (!s || !s->mapped) return;
                wlr_surface_send_frame_done(s, static_cast<const struct timespec*>(data));
            }, const_cast<struct timespec*>(now));
    }

void WlrootsBackend::render_output_lock_surfaces(struct wlr_output* output,
                                     struct wlr_render_pass* pass,
                                     int32_t fb_w,
                                     int32_t fb_h) {
        if (!output || !pass) return;
        for (const auto& ls : m_lock_surfaces) {
            if (!ls || !ls->lock_surface || !ls->lock_surface->surface) continue;
            if (ls->lock_surface->output != output) continue;
            struct wlr_surface* surf = ls->lock_surface->surface;
            struct wlr_texture* tex = wlr_surface_get_texture(surf);
            if (!tex) continue;
            struct wlr_render_texture_options opts{};
            opts.texture = tex;
            opts.dst_box = {0, 0, fb_w, fb_h};
            opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
            opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
            wlr_render_pass_add_texture(pass, &opts);
        }
    }

bool WlrootsBackend::render_output_live_previews(struct wlr_output* output,
                                     struct wlr_renderer* renderer,
                                     struct wlr_buffer* dst_buffer,
                                     const struct timespec& now) {
        if (!output || !renderer || !dst_buffer) return false;
        if (!is_live_preview_gpu_active() || !m_preview_shm_reader.is_open()) return false;
        if (m_is_locked || m_shutting_down) return false;

        std::vector<tinexus::common::shm::PreviewSlotEntry> slots;
        bool active = false;
        float scene_w = 0.0f;
        float scene_h = 0.0f;
        if (!m_preview_shm_reader.read_snapshot(slots, active, &scene_w, &scene_h) || !active || slots.empty()) {
            return false;
        }

        const int64_t start_us = monotonic_us_now();
        const int64_t now_ms = monotonic_ms_now();
        const float out_scale = (output->scale > 0.0f) ? output->scale : 1.0f;
        // Use the shell's published logical scene dimensions whenever available so scale
        // transitions (100% -> 125% -> 200%) have zero-frame drift before the shell commits.
        const float scale_x = (scene_w > 1.0f && dst_buffer->width > 0)
            ? (static_cast<float>(dst_buffer->width) / scene_w) : out_scale;
        const float scale_y = (scene_h > 1.0f && dst_buffer->height > 0)
            ? (static_cast<float>(dst_buffer->height) / scene_h) : out_scale;
        const float scale_r = 0.5f * (scale_x + scale_y);

        // Multi-output guard: draw Overview/Alt+Tab preview slots strictly on the output
        // that currently hosts the matching mapped layer surface so secondary monitors
        // never display stray floating preview quads without chrome.
        bool output_has_shell = false;
        bool output_has_alttab = false;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface || !lw->layer_surface->surface->mapped) {
                continue;
            }
            if (lw->layer_surface->output != output) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if (!ns) continue;
            if (strcmp(ns, "tinexus-shell") == 0) output_has_shell = true;
            else if (strcmp(ns, "tinexus-alttab") == 0) output_has_alttab = true;
        }
        if (!output_has_shell && !output_has_alttab) {
            return false;
        }

        // Sort strictly ascending by z_order so front cards always draw over back cards.
        std::stable_sort(slots.begin(), slots.end(),
            [](const auto& a, const auto& b) { return a.z_order < b.z_order; });

        struct LiveBufItem {
            struct wlr_texture* borrowed_tex{nullptr};
            struct wlr_buffer* buf{nullptr};
            int32_t lx{0};
            int32_t ly{0};
            int32_t dw{0};
            int32_t dh{0};
            struct wlr_fbox src_box{};
            float opacity{1.0f};
            bool force_opaque{false};
        };
        struct LiveCollectCtx {
            std::vector<LiveBufItem> items;
            int32_t origin_x{0};
            int32_t origin_y{0};
        };

        auto find_window_by_id = [&](uint64_t wid,
                                     struct wlr_surface*& out_root,
                                     struct wlr_scene_tree*& out_tree,
                                     TinexusWindowFrame*& out_ssd_frame,
                                     int32_t& out_w,
                                     int32_t& out_h,
                                     int32_t& out_gx,
                                     int32_t& out_gy,
                                     bool& out_has_explicit_geom) -> bool {
            out_has_explicit_geom = false;
            out_ssd_frame = nullptr;
            for (const auto& w : m_toplevels) {
                if (reinterpret_cast<uint64_t>(w.get()) != wid) continue;
                if (!w || w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) return false;
                if (!w->toplevel->base->surface->mapped) return false;
                if (w->state_machine.state() == WindowState::Minimized) return false;
                out_root = w->toplevel->base->surface;
                out_tree = w->scene_tree;
                const int32_t surf_w = w->toplevel->base->surface->current.width;
                const int32_t surf_h = w->toplevel->base->surface->current.height;
                const int32_t gw = w->toplevel->base->current.geometry.width > 0
                    ? w->toplevel->base->current.geometry.width
                    : (surf_w > 0 ? surf_w : w->saved_width);
                const int32_t gh = w->toplevel->base->current.geometry.height > 0
                    ? w->toplevel->base->current.geometry.height
                    : (surf_h > 0 ? surf_h : w->saved_height);
                const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
                out_w = gw + (has_ssd ? 2 : 0);
                out_h = gh + (has_ssd ? 30 : 0);
                if (has_ssd) {
                    out_ssd_frame = w->frame;
                    out_gx = 0;
                    out_gy = 0;
                    out_has_explicit_geom = (gw > 0 && gh > 0);
                } else if (w->toplevel->base->current.geometry.width > 0 &&
                           w->toplevel->base->current.geometry.height > 0) {
                    out_gx = w->toplevel->base->current.geometry.x;
                    out_gy = w->toplevel->base->current.geometry.y;
                    out_has_explicit_geom = true;
                }
                return out_w > 0 && out_h > 0;
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (reinterpret_cast<uint64_t>(xw.get()) != wid) continue;
                if (!xw || xw->is_closing || !xw->xsurface || !xw->xsurface->surface) return false;
                if (!xw->xsurface->surface->mapped) return false;
                if (xw->state_machine.state() == WindowState::Minimized) return false;
                out_root = xw->xsurface->surface;
                out_tree = xw->scene_tree;
                const bool has_explicit = (xw->xsurface->width > 0 && xw->xsurface->height > 0);
                const int32_t gw = has_explicit ? xw->xsurface->width : xw->saved_width;
                const int32_t gh = has_explicit ? xw->xsurface->height : xw->saved_height;
                const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
                out_w = gw + (has_ssd ? 2 : 0);
                out_h = gh + (has_ssd ? 30 : 0);
                out_ssd_frame = has_ssd ? xw->frame : nullptr;
                out_gx = 0;
                out_gy = 0;
                out_has_explicit_geom = has_explicit;
                return out_w > 0 && out_h > 0;
            }
            return false;
        };

        std::vector<BlurManager::PreviewQuadItem> quads;
        std::vector<struct wlr_texture*> drawn_tex;
        quads.reserve(slots.size() * 4);
        drawn_tex.reserve(slots.size() * 4);
        bool any_drawn = false;

        for (const auto& slot : slots) {
            if (slot.window_id == 0 || slot.w <= 1.0f || slot.h <= 1.0f || slot.opacity <= 0.005f) continue;
            const bool is_alttab_slot = (slot.flags & tinexus::common::shm::kPreviewSlotAltTab) != 0;
            if (is_alttab_slot ? !output_has_alttab : !output_has_shell) continue;

            struct wlr_surface* root_surface = nullptr;
            struct wlr_scene_tree* scene_tree = nullptr;
            TinexusWindowFrame* ssd_frame = nullptr;
            int32_t win_w = 0, win_h = 0, gx = 0, gy = 0;
            bool has_explicit_geom = false;
            if (!find_window_by_id(slot.window_id, root_surface, scene_tree, ssd_frame, win_w, win_h, gx, gy, has_explicit_geom)) {
                continue;
            }

            LiveCollectCtx ctx{};
            auto push_scene_buffer_local = [&](struct wlr_scene_buffer* sb, int32_t lx, int32_t ly) {
                if (!sb || !sb->node.enabled || !sb->buffer) return;
                const int32_t dw = sb->dst_width > 0 ? sb->dst_width : sb->buffer->width;
                const int32_t dh = sb->dst_height > 0 ? sb->dst_height : sb->buffer->height;
                if (dw <= 0 || dh <= 0) return;
                LiveBufItem it{};
                if (struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                    ss && ss->surface) {
                    it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                }
                it.buf = sb->buffer;
                it.lx = lx;
                it.ly = ly;
                it.dw = dw;
                it.dh = dh;
                it.src_box = sb->src_box;
                it.opacity = sb->opacity;
                ctx.items.push_back(it);
            };

            if (ssd_frame) {
                // Collect SSD chrome + client buffers explicitly, skipping shadow_tree so
                // drop-shadow slices never bleed behind rounded corners or expand bounds.
                push_scene_buffer_local(ssd_frame->corner_tl,
                                        ssd_frame->corner_tl ? ssd_frame->corner_tl->node.x : 0,
                                        ssd_frame->corner_tl ? ssd_frame->corner_tl->node.y : 0);
                push_scene_buffer_local(ssd_frame->corner_tr,
                                        ssd_frame->corner_tr ? ssd_frame->corner_tr->node.x : 0,
                                        ssd_frame->corner_tr ? ssd_frame->corner_tr->node.y : 0);
                if (ssd_frame->controls_tree && ssd_frame->controls_tree->node.enabled) {
                    const int32_t cx = ssd_frame->controls_tree->node.x;
                    const int32_t cy = ssd_frame->controls_tree->node.y;
                    push_scene_buffer_local(ssd_frame->btn_max, cx + (ssd_frame->btn_max ? ssd_frame->btn_max->node.x : 0),
                                            cy + (ssd_frame->btn_max ? ssd_frame->btn_max->node.y : 0));
                    push_scene_buffer_local(ssd_frame->btn_min, cx + (ssd_frame->btn_min ? ssd_frame->btn_min->node.x : 0),
                                            cy + (ssd_frame->btn_min ? ssd_frame->btn_min->node.y : 0));
                    push_scene_buffer_local(ssd_frame->btn_close, cx + (ssd_frame->btn_close ? ssd_frame->btn_close->node.x : 0),
                                            cy + (ssd_frame->btn_close ? ssd_frame->btn_close->node.y : 0));
                }
                const size_t client_start = ctx.items.size();
                if (ssd_frame->frame_tree && ssd_frame->client_tree && ssd_frame->client_tree->node.enabled) {
                    // wlr_scene_node_for_each_buffer reports coordinates relative to the given
                    // node's parent (frame_tree), so client_tree buffers already start at (1, 29).
                    ctx.origin_x = 0;
                    ctx.origin_y = 0;
                    wlr_scene_node_for_each_buffer(&ssd_frame->client_tree->node,
                        [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                            if (!sb || !sb->buffer) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                            const int32_t dw = sb->dst_width > 0
                                ? sb->dst_width
                                : ((ss && ss->surface && ss->surface->current.width > 0)
                                    ? ss->surface->current.width
                                    : sb->buffer->width);
                            const int32_t dh = sb->dst_height > 0
                                ? sb->dst_height
                                : ((ss && ss->surface && ss->surface->current.height > 0)
                                    ? ss->surface->current.height
                                    : sb->buffer->height);
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            if (ss && ss->surface) {
                                it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                            }
                            it.buf = sb->buffer;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.src_box = sb->src_box;
                            it.opacity = sb->opacity;
                            c->items.push_back(it);
                        }, &ctx);
                }
                if (ctx.items.size() == client_start) {
                    // Inactive workspace SSD window: offset wl_surface tree by client_tree position.
                    const int32_t off_x = ssd_frame->client_tree ? ssd_frame->client_tree->node.x : 1;
                    const int32_t off_y = ssd_frame->client_tree ? ssd_frame->client_tree->node.y : 29;
                    ctx.origin_x = -off_x;
                    ctx.origin_y = -off_y;
                    wlr_surface_for_each_surface(root_surface,
                        [](struct wlr_surface* s, int sx, int sy, void* data) {
                            if (!s || !s->buffer || !s->mapped) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                            const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            it.borrowed_tex = wlr_surface_get_texture(s);
                            it.buf = s->buffer->source ? s->buffer->source : &s->buffer->base;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.opacity = 1.0f;
                            c->items.push_back(it);
                        }, &ctx);
                }
                push_scene_buffer_local(ssd_frame->corner_bl,
                                        ssd_frame->corner_bl ? ssd_frame->corner_bl->node.x : 0,
                                        ssd_frame->corner_bl ? ssd_frame->corner_bl->node.y : 0);
                push_scene_buffer_local(ssd_frame->corner_br,
                                        ssd_frame->corner_br ? ssd_frame->corner_br->node.x : 0,
                                        ssd_frame->corner_br ? ssd_frame->corner_br->node.y : 0);
            } else if (scene_tree && scene_tree->node.enabled) {
                int tree_lx = 0, tree_ly = 0;
                // Only use wlr_scene_node_for_each_buffer coordinates when the node AND all
                // ancestor workspace trees are enabled; otherwise fall back to wl_surface tree.
                if (wlr_scene_node_coords(&scene_tree->node, &tree_lx, &tree_ly)) {
                    ctx.origin_x = tree_lx + gx;
                    ctx.origin_y = tree_ly + gy;
                    wlr_scene_node_for_each_buffer(&scene_tree->node,
                        [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                            if (!sb || !sb->buffer) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                            const int32_t dw = sb->dst_width > 0
                                ? sb->dst_width
                                : ((ss && ss->surface && ss->surface->current.width > 0)
                                    ? ss->surface->current.width
                                    : sb->buffer->width);
                            const int32_t dh = sb->dst_height > 0
                                ? sb->dst_height
                                : ((ss && ss->surface && ss->surface->current.height > 0)
                                    ? ss->surface->current.height
                                    : sb->buffer->height);
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            if (ss && ss->surface) {
                                it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                            }
                            it.buf = sb->buffer;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.src_box = sb->src_box;
                            it.opacity = sb->opacity;
                            c->items.push_back(it);
                        }, &ctx);
                }
            }
            if (ctx.items.empty()) {
                // Works even for windows living on disabled inactive workspace trees (video keeps playing!)
                ctx.origin_x = gx;
                ctx.origin_y = gy;
                wlr_surface_for_each_surface(root_surface,
                    [](struct wlr_surface* s, int sx, int sy, void* data) {
                        if (!s || !s->buffer || !s->mapped) return;
                        auto* c = static_cast<LiveCollectCtx*>(data);
                        const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                        const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                        if (dw <= 0 || dh <= 0) return;
                        LiveBufItem it{};
                        // Zero-copy: wlr_surface_get_texture() returns the uploaded GPU texture for
                        // both wl_shm and DMA-BUF surfaces (including subsurfaces on inactive Spaces).
                        it.borrowed_tex = wlr_surface_get_texture(s);
                        it.buf = s->buffer->source ? s->buffer->source : &s->buffer->base;
                        it.lx = sx - c->origin_x;
                        it.ly = sy - c->origin_y;
                        it.dw = dw;
                        it.dh = dh;
                        it.opacity = 1.0f;
                        c->items.push_back(it);
                    }, &ctx);
            }
            if (ctx.items.empty()) {
                continue;
            }

            // For CSD windows with explicit xdg_surface.set_window_geometry, use that exact
            // logical content geometry (excluding CSD drop shadows outside [0,0,win_w,win_h]) so
            // frame, titlebar, cutout hole, and live preview share the exact same aspect ratio.
            // Fall back to the buffer bounding box only when no explicit geometry is provided.
            if (!has_explicit_geom) {
                int32_t bbox_x0 = ctx.items[0].lx;
                int32_t bbox_y0 = ctx.items[0].ly;
                int32_t bbox_x1 = ctx.items[0].lx + ctx.items[0].dw;
                int32_t bbox_y1 = ctx.items[0].ly + ctx.items[0].dh;
                for (size_t bi = 1; bi < ctx.items.size(); ++bi) {
                    bbox_x0 = std::min(bbox_x0, ctx.items[bi].lx);
                    bbox_y0 = std::min(bbox_y0, ctx.items[bi].ly);
                    bbox_x1 = std::max(bbox_x1, ctx.items[bi].lx + ctx.items[bi].dw);
                    bbox_y1 = std::max(bbox_y1, ctx.items[bi].ly + ctx.items[bi].dh);
                }
                if (bbox_x1 > bbox_x0 && bbox_y1 > bbox_y0) {
                    win_w = bbox_x1 - bbox_x0;
                    win_h = bbox_y1 - bbox_y0;
                    for (auto& it : ctx.items) {
                        it.lx -= bbox_x0;
                        it.ly -= bbox_y0;
                    }
                }
            }

            // Compute exact aspect-preserving mapping inside slot rect (logical -> framebuffer px)
            const float slot_x = slot.x * scale_x;
            const float slot_y = slot.y * scale_y;
            const float slot_w = slot.w * scale_x;
            const float slot_h = slot.h * scale_y;
            const float clip_x = (slot.clip_w > 0.5f) ? (slot.clip_x * scale_x) : slot_x;
            const float clip_y = (slot.clip_h > 0.5f) ? (slot.clip_y * scale_y) : slot_y;
            const float clip_w = (slot.clip_w > 0.5f) ? (slot.clip_w * scale_x) : slot_w;
            const float clip_h = (slot.clip_h > 0.5f) ? (slot.clip_h * scale_y) : slot_h;

            const float src_aspect = static_cast<float>(win_w) / std::max(1.0f, static_cast<float>(win_h));
            const float dst_aspect = slot_w / std::max(1.0f, slot_h);
            const float aspect_diff = (src_aspect > 0.01f && dst_aspect > 0.01f)
                ? std::max(src_aspect / dst_aspect, dst_aspect / src_aspect) : 99.0f;
            // For Alt+Tab tiles, fill-crop standard landscape windows so cards have zero
            // empty strips up to the inner border, while keeping aspectFit for narrow/portrait
            // windows (e.g. Calculator) so their layout stays intact.
            const bool is_crop = (slot.flags & tinexus::common::shm::kPreviewSlotAspectCrop) != 0 ||
                                 (is_alttab_slot && aspect_diff <= 1.35f);
            const float sx_scale = slot_w / static_cast<float>(win_w);
            const float sy_scale = slot_h / static_cast<float>(win_h);
            const float fit_scale = is_crop ? std::max(sx_scale, sy_scale) : std::min(sx_scale, sy_scale);
            const float mapped_w = static_cast<float>(win_w) * fit_scale;
            const float mapped_h = static_cast<float>(win_h) * fit_scale;
            const float mapped_x = slot_x + (slot_w - mapped_w) * 0.5f;
            const float mapped_y = slot_y + (slot_h - mapped_h) * 0.5f;

            // Clip SDF rounded rect to intersection of slot box and optional occluder clip box
            const float rx0 = std::max(slot_x, clip_x);
            const float ry0 = std::max(slot_y, clip_y);
            const float rx1 = std::min(slot_x + slot_w, clip_x + clip_w);
            const float ry1 = std::min(slot_y + slot_h, clip_y + clip_h);
            if (rx1 <= rx0 || ry1 <= ry0) continue;

            // Draw SSD frame solid rects (titlebar band, divider, 1px borders) underneath the
            // corner sprites, window control buttons, and client surface so the blurred backdrop
            // never shows through the server-side titlebar band in live previews.
            if (ssd_frame) {
                auto push_ssd_rect = [&](struct wlr_scene_rect* r) {
                    if (!r || !r->node.enabled || r->width <= 0 || r->height <= 0 || r->color[3] <= 0.001f) {
                        return;
                    }
                    BlurManager::PreviewQuadItem q{};
                    q.is_solid_color = true;
                    q.solid_color[0] = r->color[0];
                    q.solid_color[1] = r->color[1];
                    q.solid_color[2] = r->color[2];
                    q.solid_color[3] = r->color[3];
                    q.dst_x = std::round(mapped_x + static_cast<float>(r->node.x) * fit_scale);
                    q.dst_y = std::round(mapped_y + static_cast<float>(r->node.y) * fit_scale);
                    q.dst_w = std::max(1.0f, std::round(static_cast<float>(r->width) * fit_scale));
                    q.dst_h = std::max(1.0f, std::round(static_cast<float>(r->height) * fit_scale));
                    q.clip_x = static_cast<int32_t>(std::floor(rx0));
                    q.clip_y = static_cast<int32_t>(std::floor(ry0));
                    q.clip_w = static_cast<int32_t>(std::ceil(rx1 - rx0));
                    q.clip_h = static_cast<int32_t>(std::ceil(ry1 - ry0));
                    q.sdf_rect_x = std::round(slot_x);
                    q.sdf_rect_y = std::round(slot_y);
                    q.sdf_rect_w = std::max(1.0f, std::round(slot_w));
                    q.sdf_rect_h = std::max(1.0f, std::round(slot_h));
                    q.corner_radius = slot.corner_radius * scale_r;
                    q.top_corner_radius = (slot.flags & tinexus::common::shm::kPreviewSlotSquareTop)
                        ? 0.0f : q.corner_radius;
                    q.opacity = std::clamp(slot.opacity, 0.0f, 1.0f);
                    quads.push_back(q);
                    any_drawn = true;
                };
                push_ssd_rect(ssd_frame->titlebar_top_bg);
                push_ssd_rect(ssd_frame->titlebar_bg);
                push_ssd_rect(ssd_frame->titlebar_divider);
                push_ssd_rect(ssd_frame->border_top);
                push_ssd_rect(ssd_frame->border_bottom);
                push_ssd_rect(ssd_frame->border_left);
                push_ssd_rect(ssd_frame->border_right);
            }

            for (const auto& it : ctx.items) {
                struct wlr_texture* tex = it.borrowed_tex;
                bool owns_tex = false;
                if (!tex && it.buf) {
                    tex = wlr_texture_from_buffer(renderer, it.buf);
                    owns_tex = (tex != nullptr);
                }
                if (!tex) {
                    continue;
                }
                if (!wlr_texture_is_gles2(tex)) {
                    if (owns_tex) wlr_texture_destroy(tex);
                    continue;
                }
                struct wlr_gles2_texture_attribs attribs{};
                wlr_gles2_texture_get_attribs(tex, &attribs);
                if (attribs.tex == 0) {
                    if (owns_tex) wlr_texture_destroy(tex);
                    continue;
                }
                if (owns_tex) {
                    drawn_tex.push_back(tex);
                }

                BlurManager::PreviewQuadItem q{};
                q.tex_id = attribs.tex;
                q.tex_target = attribs.target;
                q.dst_x = std::round(mapped_x + static_cast<float>(it.lx) * fit_scale);
                q.dst_y = std::round(mapped_y + static_cast<float>(it.ly) * fit_scale);
                q.dst_w = std::max(1.0f, std::round(static_cast<float>(it.dw) * fit_scale));
                q.dst_h = std::max(1.0f, std::round(static_cast<float>(it.dh) * fit_scale));
                q.uv_u0 = 0.0f;
                q.uv_v0 = 0.0f;
                q.uv_u1 = 1.0f;
                q.uv_v1 = 1.0f;
                const int32_t tex_w = static_cast<int32_t>(tex->width);
                const int32_t tex_h = static_cast<int32_t>(tex->height);
                q.src_w = static_cast<float>(tex_w > 0 ? tex_w : it.dw);
                q.src_h = static_cast<float>(tex_h > 0 ? tex_h : it.dh);
                if (it.src_box.width > 0.0 && it.src_box.height > 0.0 && tex_w > 0 && tex_h > 0) {
                    const float inv_w = 1.0f / static_cast<float>(tex_w);
                    const float inv_h = 1.0f / static_cast<float>(tex_h);
                    q.uv_u0 = static_cast<float>(it.src_box.x) * inv_w;
                    q.uv_v0 = static_cast<float>(it.src_box.y) * inv_h;
                    q.uv_u1 = static_cast<float>(it.src_box.x + it.src_box.width) * inv_w;
                    q.uv_v1 = static_cast<float>(it.src_box.y + it.src_box.height) * inv_h;
                    q.src_w = static_cast<float>(it.src_box.width);
                    q.src_h = static_cast<float>(it.src_box.height);
                }
                q.high_quality_filter = m_preview_hq_filter;
                q.clip_x = static_cast<int32_t>(std::floor(rx0));
                q.clip_y = static_cast<int32_t>(std::floor(ry0));
                q.clip_w = static_cast<int32_t>(std::ceil(rx1 - rx0));
                q.clip_h = static_cast<int32_t>(std::ceil(ry1 - ry0));
                q.sdf_rect_x = std::round(slot_x);
                q.sdf_rect_y = std::round(slot_y);
                q.sdf_rect_w = std::max(1.0f, std::round(slot_w));
                q.sdf_rect_h = std::max(1.0f, std::round(slot_h));
                q.corner_radius = slot.corner_radius * scale_r;
                q.top_corner_radius = (slot.flags & tinexus::common::shm::kPreviewSlotSquareTop)
                    ? 0.0f : q.corner_radius;
                q.opacity = std::clamp(slot.opacity * it.opacity, 0.0f, 1.0f);
                // Preserve buffer alpha so rounded/transparent corners and SSD control icons
                // composite cleanly instead of turning into solid black notches.
                q.force_opaque = !attribs.has_alpha;
                q.invert_y = false;
                quads.push_back(q);
                any_drawn = true;
            }

            // Send throttled frame_done scaled to actual output refresh rate so browser video
            // keeps playing even while covered or on an inactive workspace.
            const int64_t frame_ms = (output->refresh > 0)
                ? std::clamp<int64_t>(1000000 / output->refresh, 8, 33) : 16;
            const bool high_rate = (slot.flags & tinexus::common::shm::kPreviewSlotHighRate) != 0;
            const int64_t min_fd_ms = high_rate
                ? std::clamp<int64_t>(frame_ms, 15, 33)
                : std::clamp<int64_t>(frame_ms * 4, 66, 133);
            auto fd_it = m_preview_last_frame_done_ms.find(slot.window_id);
            if (fd_it == m_preview_last_frame_done_ms.end() || (now_ms - fd_it->second) >= min_fd_ms) {
                send_surface_tree_frame_done(root_surface, &now);
                m_preview_last_frame_done_ms[slot.window_id] = now_ms;
            }
        }

        const bool ok = any_drawn && BlurManager::instance().composite_preview_quads(renderer, dst_buffer, quads);
        for (auto* t : drawn_tex) {
            if (t) wlr_texture_destroy(t);
        }

        // Adaptive budget relative to the active output's actual refresh interval (no laptop tuning).
        const int64_t interval_us = (output->refresh > 0)
            ? std::clamp<int64_t>(1000000000LL / output->refresh, 4000, 33333) : 16666;
        const int64_t filter_stepdown_us = (interval_us * 35) / 100;
        const int64_t fallback_budget_us = (interval_us * 50) / 100;
        const int64_t elapsed_us = monotonic_us_now() - start_us;
        if (ok && elapsed_us > fallback_budget_us) {
            m_preview_fast_frames = 0;
            if (m_preview_hq_filter) {
                m_preview_hq_filter = false;
                log::info("[PreviewMode] Stepping down preview filter to fast 4-tap ({} us > {} us budget)",
                          elapsed_us, filter_stepdown_us);
            } else if (++m_preview_slow_frames >= 6 && !m_live_preview_sw_fallback) {
                m_live_preview_sw_fallback = true;
                m_preview_shell_acked_gpu = false;
                const int64_t backoff_ms = std::min<int64_t>(
                    120000, 10000LL << std::min<uint32_t>(m_preview_backoff_exp, 4));
                m_preview_backoff_exp = std::min<uint32_t>(m_preview_backoff_exp + 1, 4);
                m_preview_retry_after_ms = now_ms + backoff_ms;
                log::warn("[PreviewMode] Sustained slow GPU preview pass ({} us > {} us) — SHM fallback with {} ms retry backoff",
                          elapsed_us, fallback_budget_us, backoff_ms);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_preview_mode_state(false);
                }
                update_thumb_timer_state();
            }
        } else if (ok) {
            m_preview_slow_frames = 0;
            if (++m_preview_fast_frames >= 120) {
                m_preview_fast_frames = 0;
                m_preview_backoff_exp = 0;
                if (!m_preview_hq_filter && !BlurManager::instance().is_virtual_gl() &&
                    elapsed_us < filter_stepdown_us / 2) {
                    m_preview_hq_filter = true;
                }
            }
        }
        return ok;
    }

bool WlrootsBackend::is_session_active() const noexcept {
        return !m_wlr_session || m_wlr_session->active;
    }

bool WlrootsBackend::is_session_locked() const noexcept {
        return m_is_locked;
    }

void WlrootsBackend::on_mirror_source_committed(struct wlr_output* source) {
        if (!source || m_shutting_down) return;
        for (const auto& op : m_outputs) {
            if (op && op->mirror_source() && op->mirror_source()->get_wlr_output() == source) {
                op->mark_overlay_dirty(true);
            }
        }
    }

void WlrootsBackend::invalidate_unlocked_composed_buffers() noexcept {
        for (const auto& op : m_outputs) {
            if (op) {
                op->invalidate_unlocked_composed_buffer();
            }
        }
    }

void WlrootsBackend::on_output_config_applied(struct wlr_output* output, uint8_t flags) {
        if (m_shutting_down) return;
        if (output && output->enabled) {
            rearrange_layers(output);
            if ((flags & (1u << 1)) != 0) {
                for (const auto& w : m_toplevels) {
                    if (w && w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                        get_output_for_toplevel(w.get()) == output) {
                        wlr_fractional_scale_v1_notify_scale(w->toplevel->base->surface, output->scale);
                    }
                }
            }
        }
        if (m_projection_mode == 0) {
            enforce_non_overlapping_extend_outputs(true);
        }
        update_background_fill();
        ensure_splash_curtains();
        update_lock_cover_geometry();
        update_workspace_viewport();
        publish_display_telemetry();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
    }

void WlrootsBackend::reset_global_anim_clock() noexcept {
        m_last_global_anim_time = {0, 0};
    }

bool WlrootsBackend::step_global_animations(const struct timespec& now, double first_frame_dt) {
        double dt = first_frame_dt;
        if (m_last_global_anim_time.tv_sec != 0 || m_last_global_anim_time.tv_nsec != 0) {
            dt = static_cast<double>(now.tv_sec - m_last_global_anim_time.tv_sec) +
                 static_cast<double>(now.tv_nsec - m_last_global_anim_time.tv_nsec) / 1e9;
            dt = std::clamp(dt, 0.0, 0.05);
        }
        if (dt <= 0.0) {
            return false;
        }
        m_last_global_anim_time = now;

        if (AnimationManager::instance().has_active_animations()) {
            AnimationManager::instance().tick(dt);
        }
        if (WorkspaceManager::instance().has_active_animation()) {
            WorkspaceManager::instance().tick_animation(dt);
        }
        if (has_active_overlay_animations()) {
            step_overlay_animations(dt);
        }
        return true;
    }

void WlrootsBackend::step_overlay_animations(double dt) {
        const bool was_snap_animating = m_snap_preview_animating || m_snap_preview_visible || m_snap_preview_spring.value > 0.001;
        if (was_snap_animating) {
            bool settled = m_snap_preview_spring.step(dt, 420.0, 39.5);
            m_snap_preview_animating = !settled;
            if (!m_snap_preview_visible && settled) {
                m_snap_preview_spring.value = 0.0;
                m_snap_preview_mode = SnapMode::None;
                set_snap_preview_output(nullptr);
            }
            mark_all_outputs_overlay_dirty(settled);
        }
    }

void WlrootsBackend::update_dock_icon_position(const std::string& app_id,
                                   int32_t x, int32_t y, int32_t w, int32_t h) noexcept {
        const std::string canon = get_canonical_app_id(app_id);
        if (w <= 0 || h <= 0) {
            m_dock_icons.erase(app_id);
            if (!canon.empty()) m_dock_icons.erase(canon);
            return;
        }
        DockIconTarget t{x, y, w, h};
        m_dock_icons[app_id] = t;
        if (!canon.empty()) m_dock_icons[canon] = t;
    }

void WlrootsBackend::update_dock_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                 float corner_radius, bool visible) noexcept {
        m_has_dock_blur_rect = true;
        m_dock_blur_x = x;
        m_dock_blur_y = y;
        m_dock_blur_w = w;
        m_dock_blur_h = h;
        m_dock_blur_radius = corner_radius;
        m_dock_blur_visible = visible;
        mark_layer_namespace_outputs_dirty("dock", "tinexus-dock", true);
    }

void WlrootsBackend::update_launcher_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                     float corner_radius, bool visible) noexcept {
        m_has_launcher_blur_rect = true;
        m_launcher_blur_visible = visible && w > 0 && h > 0;
        m_launcher_blur_x = x;
        m_launcher_blur_y = y;
        m_launcher_blur_w = m_launcher_blur_visible ? w : 0;
        m_launcher_blur_h = m_launcher_blur_visible ? h : 0;
        m_launcher_blur_radius = corner_radius;
        mark_layer_namespace_outputs_dirty("launcher", "tinexus-launcher", true);
    }

void WlrootsBackend::update_surface_blur_regions(
        const tinexus::ipcd::protocol::SurfaceBlurRegionPayload& payload) noexcept {
        char safe_ns[33]{};
        std::memcpy(safe_ns, payload.wl_namespace, sizeof(payload.wl_namespace));
        if (safe_ns[0] == '\0') return;
        const std::string ns(safe_ns);

        SurfaceBlurState next;
        next.visible = (payload.visible != 0);
        const uint32_t cnt = std::min<uint32_t>(
            payload.count, tinexus::ipcd::protocol::kMaxBlurRegionRects);
        next.rects.reserve(cnt);
        for (uint32_t i = 0; i < cnt; ++i) {
            const auto& r = payload.rects[i];
            if (r.w <= 0 || r.h <= 0) continue;
            next.rects.push_back(SurfaceBlurRect{
                r.x, r.y, r.w, r.h, r.corner_radius, std::clamp(r.opacity, 0.0f, 1.0f)
            });
        }

        bool has_mapped_surface = false;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            if (!lw->layer_surface->surface->mapped) continue;
            const char* lns = lw->layer_surface->wl_namespace;
            if (lns && ns == lns) {
                has_mapped_surface = true;
                break;
            }
        }

        auto& slot = m_surface_blur_regions[ns];
        if (!slot.has_active || !has_mapped_surface) {
            slot.active = std::move(next);
            slot.has_active = true;
            slot.has_pending = false;
            mark_layer_namespace_outputs_dirty(ns.c_str(), ns.c_str(), true);
        } else {
            // Double-buffer until the client's matching WLR_SURFACE_STATE_BUFFER commit arrives
            // so moving blur rects never lead the rendered pixels by a frame.
            slot.pending = std::move(next);
            slot.has_pending = true;
        }
    }

void WlrootsBackend::update_shell_blur_opacity(float opacity, bool app_grid_active) noexcept {
        const float clamped = std::clamp(opacity, 0.0f, 1.0f);
        const bool active_changed = (m_shell_appgrid_blur_active != app_grid_active);
        if (!active_changed &&
            std::fabs(m_shell_appgrid_blur_opacity - clamped) < 0.002f) {
            return;
        }
        m_shell_appgrid_blur_active = app_grid_active;
        m_shell_appgrid_blur_opacity = clamped;
        if (active_changed) {
            sync_dock_layer_visibility();
            update_thumb_timer_state();
            if (m_shell_appgrid_blur_active) {
                if (capture_all_eligible_thumbnails(false) && TinexusServer::instance()) {
                    TinexusServer::instance()->notify_workspace_windows_state();
                }
            }
        }
        mark_all_outputs_overlay_dirty(true);
    }

std::string WlrootsBackend::get_thumb_shm_name() const noexcept {
        return m_thumb_shm.shm_name();
    }

void WlrootsBackend::set_snap_preview_output(struct wlr_output* out) noexcept {
        if (m_snap_preview_output == out) return;
        if (m_snap_preview_output_destroy_listener.link.next) {
            wl_list_remove(&m_snap_preview_output_destroy_listener.link);
            m_snap_preview_output_destroy_listener.link.next = nullptr;
        }
        m_snap_preview_output = out;
        if (m_snap_preview_output) {
            m_snap_preview_output_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_snap_preview_output_destroy_listener);
                if (b->m_snap_preview_output_destroy_listener.link.next) {
                    wl_list_remove(&b->m_snap_preview_output_destroy_listener.link);
                    b->m_snap_preview_output_destroy_listener.link.next = nullptr;
                }
                b->m_snap_preview_output = nullptr;
                b->m_snap_preview_visible = false;
                b->m_snap_preview_mode = SnapMode::None;
                b->m_snap_preview_animating = false;
                b->m_snap_preview_spring.reset(0.0, 0.0);
            };
            wl_signal_add(&m_snap_preview_output->events.destroy, &m_snap_preview_output_destroy_listener);
        }
    }

} // namespace tinexus::comp
