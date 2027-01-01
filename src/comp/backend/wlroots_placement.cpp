// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

std::pair<int32_t, int32_t> WlrootsBackend::compute_cascade_position(struct wlr_output* out,
                                                         int32_t win_w,
                                                         int32_t win_h,
                                                         uint32_t ws_id,
                                                         const void* self_ptr) {
        WorkArea wa = get_output_work_area(out);
        if (wa.width <= 0 || wa.height <= 0) {
            wa = WorkArea{0, 32, 1920, 1048};
        }
        const int32_t eff_w = std::max<int32_t>(120, win_w);
        const int32_t eff_h = std::max<int32_t>(100, win_h);
        const int32_t min_x = wa.x;
        const int32_t min_y = wa.y;
        const int32_t max_x = wa.x + std::max<int32_t>(0, wa.width - eff_w);
        const int32_t max_y = wa.y + std::max<int32_t>(0, wa.height - eff_h);

        auto collides_existing = [this, ws_id, self_ptr](int32_t px, int32_t py) -> bool {
            for (const auto& t : m_toplevels) {
                if (!t || t.get() == self_ptr || !t->scene_tree || !t->toplevel || !t->toplevel->base || !t->toplevel->base->surface) continue;
                if (!t->toplevel->base->surface->mapped || t->is_closing || t->is_maximized || t->is_fullscreen) continue;
                if (t->workspace_id != ws_id || t->state_machine.state() == WindowState::Minimized) continue;
                if (std::abs(t->scene_tree->node.x - px) < 28 && std::abs(t->scene_tree->node.y - py) < 28) {
                    return true;
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (!xw || xw.get() == self_ptr || !xw->scene_tree || !xw->xsurface || !xw->xsurface->surface) continue;
                if (!xw->xsurface->surface->mapped || xw->is_closing || xw->is_maximized || xw->is_fullscreen) continue;
                if (xw->workspace_id != ws_id || xw->state_machine.state() == WindowState::Minimized) continue;
                if (std::abs(xw->scene_tree->node.x - px) < 28 && std::abs(xw->scene_tree->node.y - py) < 28) {
                    return true;
                }
            }
            return false;
        };

        int visible_floating = 0;
        for (const auto& t : m_toplevels) {
            if (!t || t.get() == self_ptr || !t->toplevel || !t->toplevel->base || !t->toplevel->base->surface) continue;
            if (!t->toplevel->base->surface->mapped || t->is_closing || t->is_maximized || t->is_fullscreen) continue;
            if (t->workspace_id == ws_id && t->state_machine.state() != WindowState::Minimized) {
                ++visible_floating;
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || xw.get() == self_ptr || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped || xw->is_closing || xw->is_maximized || xw->is_fullscreen) continue;
            if (xw->workspace_id == ws_id && xw->state_machine.state() != WindowState::Minimized) {
                ++visible_floating;
            }
        }
        if (visible_floating == 0) {
            m_cascade_index = 0;
        }

        const int32_t mx = std::min<int32_t>(24, std::max<int32_t>(0, (max_x - min_x) / 8));
        const int32_t my = std::min<int32_t>(20, std::max<int32_t>(0, (max_y - min_y) / 8));
        const int32_t left_x   = std::clamp(wa.x + mx, min_x, max_x);
        const int32_t right_x  = std::clamp(max_x - mx, min_x, max_x);
        const int32_t top_y    = std::clamp(wa.y + my, min_y, max_y);
        const int32_t bottom_y = std::clamp(max_y - my, min_y, max_y);
        const int32_t center_x = std::clamp(wa.x + std::max<int32_t>(0, (wa.width - eff_w) / 2), min_x, max_x);
        const int32_t center_y = std::clamp(wa.y + std::max<int32_t>(0, (wa.height - eff_h) / 2), min_y, max_y);

        // 5-zone smart desktop placement: Top-Left -> Bottom-Left -> Top-Right -> Bottom-Right -> Center
        const std::array<std::pair<int32_t, int32_t>, 5> zones = {{
            {left_x,   top_y},
            {left_x,   bottom_y},
            {right_x,  top_y},
            {right_x,  bottom_y},
            {center_x, center_y}
        }};

        const uint32_t seq = m_cascade_index++;
        const uint32_t start_slot = seq % 5;
        for (uint32_t offset = 0; offset < 5; ++offset) {
            const auto [zx, zy] = zones[(start_slot + offset) % 5];
            if (!collides_existing(zx, zy)) {
                return {zx, zy};
            }
        }

        // All 5 primary zones are occupied: cascade cleanly from Center with bounded collision nudges
        constexpr int32_t kStepX = 36;
        constexpr int32_t kStepY = 32;
        const int32_t ring = static_cast<int32_t>((seq / 5) + 1);
        int32_t cand_x = std::clamp(center_x + ((ring % 3) - 1) * kStepX, min_x, max_x);
        int32_t cand_y = std::clamp(center_y + ((ring % 4) - 1) * kStepY, min_y, max_y);
        const int32_t span_x = std::max<int32_t>(1, right_x - left_x);
        const int32_t span_y = std::max<int32_t>(1, bottom_y - top_y);
        for (int nudge = 0; nudge < 8 && collides_existing(cand_x, cand_y); ++nudge) {
            cand_x = left_x + ((cand_x - left_x + kStepX) % span_x);
            cand_y = top_y + ((cand_y - top_y + kStepY) % span_y);
            cand_x = std::clamp(cand_x, min_x, max_x);
            cand_y = std::clamp(cand_y, min_y, max_y);
        }
        return {cand_x, cand_y};
    }

void WlrootsBackend::scale_client_tree_recursive(struct wlr_scene_tree* tree, double scale_x, double scale_y, double opacity) {
        if (!tree) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            if (node->type == WLR_SCENE_NODE_TREE) {
                struct wlr_scene_tree* sub_tree = wlr_scene_tree_from_node(node);
                scale_client_tree_recursive(sub_tree, scale_x, scale_y, opacity);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                struct wlr_scene_buffer* buf = wlr_scene_buffer_from_node(node);
                wlr_scene_buffer_set_opacity(buf, static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
                struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf);
                if (ssurf && ssurf->surface && ssurf->surface->mapped) {
                    int ow = ssurf->surface->current.width;
                    int oh = ssurf->surface->current.height;
                    if (ow <= 0 || oh <= 0) {
                        struct wlr_xdg_surface* xdg_surf = wlr_xdg_surface_try_from_wlr_surface(ssurf->surface);
                        if (xdg_surf && xdg_surf->current.geometry.width > 0 && xdg_surf->current.geometry.height > 0) {
                            ow = xdg_surf->current.geometry.width;
                            oh = xdg_surf->current.geometry.height;
                        }
                    }
                    struct wlr_subsurface* sub = wlr_subsurface_try_from_wlr_surface(ssurf->surface);
                    if (scale_x >= 0.9999 && scale_x <= 1.0001 &&
                        scale_y >= 0.9999 && scale_y <= 1.0001) {
                        wlr_scene_buffer_set_dest_size(buf, 0, 0);
                        if (sub) {
                            wlr_scene_node_set_position(node, sub->current.x, sub->current.y);
                        }
                    } else {
                        const double sx = std::clamp(scale_x, 0.05, 4.0);
                        const double sy = std::clamp(scale_y, 0.05, 4.0);
                        if (ow > 0 && oh > 0) {
                            wlr_scene_buffer_set_dest_size(
                                buf,
                                std::max(1, static_cast<int>(std::lround(ow * sx))),
                                std::max(1, static_cast<int>(std::lround(oh * sy))));
                        }
                        if (sub) {
                            wlr_scene_node_set_position(
                                node,
                                static_cast<int>(std::lround(sub->current.x * sx)),
                                static_cast<int>(std::lround(sub->current.y * sy)));
                        }
                    }
                }
            }
        }
    }

void WlrootsBackend::apply_window_visual_transform_xy(struct wlr_scene_tree* scene_tree,
                                               TinexusWindowFrame* frame,
                                               double scale_x,
                                               double scale_y,
                                               double opacity) {
        if (!scene_tree) return;
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (frame) {
            frame->set_visual_transform_xy(scale_x, scale_y, op);
        }
        struct wlr_scene_tree* client_root = (frame && frame->client_tree) ? frame->client_tree : scene_tree;
        scale_client_tree_recursive(client_root, scale_x, scale_y, op);
    }

void WlrootsBackend::apply_window_visual_transform(struct wlr_scene_tree* scene_tree,
                                            TinexusWindowFrame* frame,
                                            double scale,
                                            double opacity) {
        apply_window_visual_transform_xy(scene_tree, frame, scale, scale, opacity);
    }

void WlrootsBackend::apply_geom_morph_visual(ToplevelWrapper* wrapper, const WindowBox& box, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        int32_t comm_w = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.width : 0;
        int32_t comm_h = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.height : 0;
        if (comm_w <= 0) comm_w = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
        if (comm_h <= 0) comm_h = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
        const int32_t frame_dw = (wrapper->frame && !wrapper->is_fullscreen) ? 2 : 0;
        const int32_t frame_dh = (wrapper->frame && !wrapper->is_fullscreen) ? 30 : 0;
        const int32_t target_cw = std::max(1, box.width - frame_dw);
        const int32_t target_ch = std::max(1, box.height - frame_dh);
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (wrapper->frame) {
            wrapper->frame->set_morph_size(target_cw, target_ch, op);
        }
        const double sx = static_cast<double>(target_cw) / static_cast<double>(std::max(1, comm_w));
        const double sy = static_cast<double>(target_ch) / static_cast<double>(std::max(1, comm_h));
        struct wlr_scene_tree* client_root = (wrapper->frame && wrapper->frame->client_tree)
            ? wrapper->frame->client_tree : wrapper->scene_tree;
        scale_client_tree_recursive(client_root, sx, sy, opacity);
    }

void WlrootsBackend::apply_geom_morph_visual(XwaylandWrapper* wrapper, const WindowBox& box, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        int32_t comm_w = (wrapper->xsurface && wrapper->xsurface->width > 0) ? wrapper->xsurface->width : 0;
        int32_t comm_h = (wrapper->xsurface && wrapper->xsurface->height > 0) ? wrapper->xsurface->height : 0;
        if (comm_w <= 0) comm_w = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
        if (comm_h <= 0) comm_h = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
        const int32_t frame_dw = (wrapper->frame && !wrapper->is_fullscreen) ? 2 : 0;
        const int32_t frame_dh = (wrapper->frame && !wrapper->is_fullscreen) ? 30 : 0;
        const int32_t target_cw = std::max(1, box.width - frame_dw);
        const int32_t target_ch = std::max(1, box.height - frame_dh);
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (wrapper->frame) {
            wrapper->frame->set_morph_size(target_cw, target_ch, op);
        }
        const double sx = static_cast<double>(target_cw) / static_cast<double>(std::max(1, comm_w));
        const double sy = static_cast<double>(target_ch) / static_cast<double>(std::max(1, comm_h));
        struct wlr_scene_tree* client_root = (wrapper->frame && wrapper->frame->client_tree)
            ? wrapper->frame->client_tree : wrapper->scene_tree;
        scale_client_tree_recursive(client_root, sx, sy, opacity);
    }

void WlrootsBackend::position_launcher_toplevel(ToplevelWrapper* wrapper, int32_t width_hint) {
        if (!wrapper || !wrapper->scene_tree) return;
        struct wlr_output* out = get_preferred_spawn_output();
        OutputGeometry out_geom = get_output_geometry(out);
        int32_t lw = width_hint > 0 ? width_hint : 640;
        int32_t logical_w = out_geom.logical_width > 0 ? out_geom.logical_width : 1920;
        int32_t cx = out_geom.global_x + std::max(0, (logical_w - lw) / 2);
        int32_t cy = out_geom.work_y + 32;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
        wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            if (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->surface) {
                wlr_fractional_scale_v1_notify_scale(wrapper->toplevel->base->surface, out->scale);
            }
        }
    }

void WlrootsBackend::unconstrain_popup(struct wlr_xdg_popup* popup) const {
        if (!popup || !is_xdg_surface_initialized(popup->base)) return;
        struct wlr_surface* cur_parent = popup->parent;
        struct wlr_xdg_surface* root_xdg = nullptr;
        while (cur_parent) {
            if (struct wlr_xdg_surface* xdg = wlr_xdg_surface_try_from_wlr_surface(cur_parent)) {
                root_xdg = xdg;
                if (xdg->role == WLR_XDG_SURFACE_ROLE_POPUP && xdg->popup) {
                    cur_parent = xdg->popup->parent;
                    continue;
                }
                break;
            }
            break;
        }

        struct wlr_scene_node* root_node = (root_xdg && root_xdg->data)
            ? &static_cast<struct wlr_scene_tree*>(root_xdg->data)->node : nullptr;
        int root_x = 0, root_y = 0;
        if (!root_node || !wlr_scene_node_coords(root_node, &root_x, &root_y)) {
            if (struct wlr_layer_surface_v1* ls = popup->parent ? wlr_layer_surface_v1_try_from_wlr_surface(popup->parent) : nullptr) {
                if (ls->data) {
                    wlr_scene_node_coords(&static_cast<struct wlr_scene_tree*>(ls->data)->node, &root_x, &root_y);
                }
            }
        }

        struct wlr_output* out = m_output_layout
            ? wlr_output_layout_output_at(m_output_layout, root_x + 1, root_y + 1) : nullptr;
        if (!out) out = get_preferred_spawn_output();
        WorkArea wa = get_output_work_area(out);
        if (wa.width > 0 && wa.height > 0) {
            struct wlr_box constraint_box{
                wa.x - root_x,
                wa.y - root_y,
                wa.width,
                wa.height
            };
            wlr_xdg_popup_unconstrain_from_box(popup, &constraint_box);
        }
    }

void WlrootsBackend::restore_top_window_focus() {
        if (m_is_locked) {
            FocusManager::instance().set_keyboard_focus(m_lock_surface);
            return;
        }
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        if (m_active_toplevel != nullptr && !m_active_toplevel->is_closing &&
            m_active_toplevel->workspace_id == active_ws &&
            m_active_toplevel->state_machine.state() != WindowState::Minimized) {
            if (m_active_toplevel->toplevel && m_active_toplevel->toplevel->base &&
                m_active_toplevel->toplevel->base->surface) {
                FocusManager::instance().set_keyboard_focus(m_active_toplevel->toplevel->base->surface);
                return;
            }
        }
        if (m_active_xwayland != nullptr && !m_active_xwayland->is_closing &&
            m_active_xwayland->workspace_id == active_ws &&
            m_active_xwayland->state_machine.state() != WindowState::Minimized) {
            if (m_active_xwayland->xsurface && m_active_xwayland->xsurface->surface) {
                FocusManager::instance().set_keyboard_focus(m_active_xwayland->xsurface->surface);
                return;
            }
        }
        for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
            if ((*it) && !(*it)->is_closing &&
                (*it)->workspace_id == active_ws &&
                (*it)->state_machine.state() != WindowState::Minimized &&
                (*it)->state_machine.state() != WindowState::Closing) {
                focus_toplevel(it->get());
                return;
            }
        }
        for (auto it = m_xwayland_surfaces.rbegin(); it != m_xwayland_surfaces.rend(); ++it) {
            if ((*it) && !(*it)->is_closing &&
                (*it)->workspace_id == active_ws &&
                (*it)->state_machine.state() != WindowState::Minimized &&
                (*it)->state_machine.state() != WindowState::Closing) {
                focus_xwayland(it->get());
                return;
            }
        }
        FocusManager::instance().set_keyboard_focus(nullptr);
    }

} // namespace tinexus::comp
