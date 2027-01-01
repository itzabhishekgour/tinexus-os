// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::touch_focus_mru(WindowWrapperBase* w) noexcept {
        if (!w) return;
        std::erase(m_focus_mru, w);
        m_focus_mru.insert(m_focus_mru.begin(), w);
    }

void WlrootsBackend::remove_focus_mru(WindowWrapperBase* w) noexcept {
        if (!w) return;
        std::erase(m_focus_mru, w);
        m_show_desktop.remove_window(w->stable_id);
        const uint64_t wid = reinterpret_cast<uint64_t>(w);
        if (m_pending_close_window_id == wid) {
            cancel_pending_close();
        }
        if (tinexus::comp::remove_from_alttab_snapshot(m_alttab_snapshot, m_alttab_index, w) &&
            !m_shutting_down) {
            if (m_alttab_total_eligible > 0) --m_alttab_total_eligible;
            if (m_alttab_snapshot.empty()) {
                m_alttab_total_eligible = 0;
                m_thumb_slow_mode = false;
                cancel_pending_close();
            }
            broadcast_alttab_state(!m_alttab_snapshot.empty());
        }
    }

bool WlrootsBackend::is_window_eligible_for_alttab(WindowWrapperBase* base) const noexcept {
        if (!base) return false;
        auto& ws_mgr = WorkspaceManager::instance();
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) return false;
            if (!w->toplevel->base->surface->mapped || w->is_closing) return false;
            if (w->toplevel->base->surface == m_lock_surface) return false;
            if (has_mapped_live_parent(w)) return false;
            const char* aid = w->toplevel->app_id;
            if (aid && (std::string_view(aid) == "tinexus-launcher" ||
                        std::string_view(aid) == "launcher" ||
                        std::string_view(aid) == tinexus::common::dbus::service::Launcher)) {
                return false;
            }
            const Workspace* ws = ws_mgr.get_workspace(w->workspace_id);
            return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
        }
        if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (!xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped || xw->is_closing) return false;
            const Workspace* ws = ws_mgr.get_workspace(xw->workspace_id);
            return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
        }
        return false;
    }

uint32_t WlrootsBackend::resolve_wrapper_workspace_id(WindowWrapperBase* base) const noexcept {
        if (!base) return 0;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<ToplevelWrapper*>(base)->workspace_id;
        }
        if (base->wrapper_type == WrapperType::Xwayland) {
            return static_cast<XwaylandWrapper*>(base)->workspace_id;
        }
        return 0;
    }

void WlrootsBackend::focus_wrapper_any(WindowWrapperBase* base) noexcept {
        if (!base) return;
        m_in_alttab = true;
        activate_wrapper_common(base);
        m_in_alttab = false;
    }

void WlrootsBackend::activate_wrapper_common(WindowWrapperBase* base) noexcept {
        if (!base) return;
        const uint32_t target_ws = resolve_wrapper_workspace_id(base);
        auto& ws_mgr = WorkspaceManager::instance();
        if (target_ws != 0 && target_ws != ws_mgr.active_workspace_id() && ws_mgr.get_workspace(target_ws)) {
            const bool prev_suppress = m_suppress_workspace_focus_sync;
            m_suppress_workspace_focus_sync = true;
            ws_mgr.switch_workspace(target_ws);
            m_suppress_workspace_focus_sync = prev_suppress;
        }
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (w->state_machine.state() == WindowState::Minimized) {
                toplevel_set_minimized(w, false);
            }
            focus_toplevel(w);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (xw->state_machine.state() == WindowState::Minimized) {
                xwayland_set_minimized(xw, false);
            }
            focus_xwayland(xw);
        }
    }

void WlrootsBackend::broadcast_alttab_state(bool visible) noexcept {
        update_thumb_timer_state();
        if (!TinexusServer::instance()) return;
        tinexus::ipcd::protocol::AltTabStatePayload pld{};
        pld.visible = (visible && !m_alttab_snapshot.empty() && !m_is_locked) ? 1 : 0;
        const size_t cnt = pld.visible
            ? std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries)
            : 0;
        pld.count = static_cast<uint8_t>(cnt);
        pld.total_count = static_cast<uint8_t>(std::min<uint32_t>(
            std::max<uint32_t>(m_alttab_total_eligible, static_cast<uint32_t>(cnt)), 255u));
        pld.active_index = (cnt > 0) ? static_cast<uint8_t>(std::min(m_alttab_index, cnt - 1)) : 0;

        for (size_t i = 0; i < cnt; ++i) {
            WindowWrapperBase* base = m_alttab_snapshot[i];
            std::string app_id;
            std::string title;
            const uint64_t win_id = reinterpret_cast<uint64_t>(base);
            if (base && base->wrapper_type == WrapperType::NativeToplevel) {
                auto* w = static_cast<ToplevelWrapper*>(base);
                if (w->toplevel) {
                    app_id = w->toplevel->app_id ? get_canonical_app_id(w->toplevel->app_id) : "application-x-executable";
                    title = w->toplevel->title ? w->toplevel->title : app_id;
                }
            } else if (base && base->wrapper_type == WrapperType::Xwayland) {
                auto* xw = static_cast<XwaylandWrapper*>(base);
                if (xw->xsurface) {
                    const char* cls = xw->xsurface->c_class ? xw->xsurface->c_class : "";
                    app_id = *cls ? get_canonical_app_id(cls) : "xwayland";
                    title = xw->xsurface->title ? xw->xsurface->title : app_id;
                }
            }
            if (app_id.empty()) app_id = "application-x-executable";
            if (title.empty()) title = app_id;
            pld.entries[i].window_id = win_id;
            pld.entries[i].thumb_rev = get_thumb_rev(win_id);
            std::strncpy(pld.entries[i].app_id, app_id.c_str(), sizeof(pld.entries[i].app_id) - 1);
            std::strncpy(pld.entries[i].title, title.c_str(), sizeof(pld.entries[i].title) - 1);
        }
        log::info("[AltTab-Comp] broadcast visible={} count={} active_index={} locked={} snapshot_size={}",
                  static_cast<int>(pld.visible), static_cast<int>(pld.count),
                  static_cast<int>(pld.active_index), m_is_locked, m_alttab_snapshot.size());
        TinexusServer::instance()->notify_alttab_state(pld);
    }

void WlrootsBackend::cycle_focus(bool reverse) noexcept {
        if (m_is_locked) {
            cancel_pending_close();
            m_thumb_slow_mode = false;
            m_alttab_snapshot.clear();
            m_alttab_index = 0;
            m_alttab_total_eligible = 0;
            broadcast_alttab_state(false);
            return;
        }

        if (m_alttab_snapshot.empty()) {
            m_thumb_slow_mode = false;
            uint32_t total_eligible = 0;
            for (WindowWrapperBase* w : m_focus_mru) {
                if (is_window_eligible_for_alttab(w)) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(w);
                    }
                }
            }
            for (const auto& w : m_toplevels) {
                if (w && is_window_eligible_for_alttab(w.get()) &&
                    std::find(m_alttab_snapshot.begin(), m_alttab_snapshot.end(), w.get()) == m_alttab_snapshot.end()) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(w.get());
                    }
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && is_window_eligible_for_alttab(xw.get()) &&
                    std::find(m_alttab_snapshot.begin(), m_alttab_snapshot.end(), xw.get()) == m_alttab_snapshot.end()) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(xw.get());
                    }
                }
            }
            m_alttab_total_eligible = total_eligible;
            m_alttab_index = 0;
        }

        if (m_alttab_snapshot.empty()) {
            m_alttab_total_eligible = 0;
            broadcast_alttab_state(false);
            return;
        }

        {
            tinexus::ipcd::protocol::AltTabThumbRevsPayload init_revs{};
            capture_alttab_thumbnails_budgeted(init_revs);
        }

        if (m_alttab_snapshot.size() == 1) {
            m_alttab_index = 0;
            broadcast_alttab_state(true);
            update_thumb_timer_state();
            return;
        }

        const size_t cnt = m_alttab_snapshot.size();
        if (reverse) {
            m_alttab_index = (m_alttab_index == 0) ? (cnt - 1) : (m_alttab_index - 1);
        } else {
            m_alttab_index = (m_alttab_index + 1) % cnt;
        }
        // Keep focus & MRU untouched until Alt is released or HUD tile clicked so
        // mid-hold focus/restacking/workspace events cannot corrupt m_alttab_snapshot.
        broadcast_alttab_state(true);
        update_thumb_timer_state();
    }

void WlrootsBackend::select_alttab_index(uint8_t index, bool commit) noexcept {
        if (m_is_locked || m_alttab_snapshot.empty()) {
            if (commit) {
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                broadcast_alttab_state(false);
            }
            return;
        }
        const size_t cnt = std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries);
        const size_t idx = std::min<size_t>(index, cnt - 1);
        m_alttab_index = idx;
        if (!commit) {
            broadcast_alttab_state(true);
            return;
        }
        WindowWrapperBase* chosen = m_alttab_snapshot[idx];
        cancel_pending_close();
        m_thumb_slow_mode = false;
        m_alttab_snapshot.clear();
        m_alttab_index = 0;
        m_alttab_total_eligible = 0;
        broadcast_alttab_state(false);
        focus_wrapper_any(chosen);
        touch_focus_mru(chosen);
    }

void WlrootsBackend::focus_xwayland(XwaylandWrapper* wrapper) {
        if (m_is_locked) {
            return;
        }
        if (m_active_toplevel != nullptr) {
            if (m_active_toplevel->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_toplevel->foreign_handle, false);
            }
            if (m_active_toplevel->toplevel && is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
            }
            if (m_active_toplevel->frame && m_active_toplevel->toplevel) {
                TinexusDecorationManager::instance().set_toplevel_active(m_active_toplevel->toplevel, false);
            }
            m_active_toplevel = nullptr;
        }
        for (auto& xw : m_xwayland_surfaces) {
            if (xw.get() != wrapper && xw->xsurface) {
                if (xw->foreign_handle) {
                    wlr_foreign_toplevel_handle_v1_set_activated(xw->foreign_handle, false);
                }
                wlr_xwayland_surface_activate(xw->xsurface, false);
                if (xw->frame) {
                    xw->frame->set_active(false);
                }
            }
        }
        m_active_xwayland = wrapper;
        if (wrapper) {
            if (!m_in_alttab) {
                const bool had_alttab = !m_alttab_snapshot.empty();
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                if (had_alttab) broadcast_alttab_state(false);
                touch_focus_mru(wrapper);
            }
        }
        if (wrapper && wrapper->xsurface) {
            log::info("[XWayland] Focus X11 window class='{}' title='{}'",
                      wrapper->xsurface->c_class ? wrapper->xsurface->c_class : "unknown",
                      wrapper->xsurface->title ? wrapper->xsurface->title : "untitled");
            if (wrapper->scene_tree) {
                const uint64_t xw_id = reinterpret_cast<uint64_t>(wrapper);
                auto git = m_active_diffusions.find(xw_id);
                if (git != m_active_diffusions.end() && git->second && git->second->diffusion_tree) {
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                    wlr_scene_node_raise_to_top(&git->second->diffusion_tree->node);
                } else if (has_pending_max_diffusion(xw_id)) {
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                } else {
                    wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                }
                raise_active_detached_diffusions();
            }
            if (wrapper->frame) {
                wrapper->frame->set_active(true);
            }
            wlr_xwayland_surface_activate(wrapper->xsurface, true);
            wlr_xwayland_surface_restack(wrapper->xsurface, nullptr, XCB_STACK_MODE_ABOVE);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, true);
            }
            if (wrapper->xsurface->surface) {
                FocusManager::instance().set_keyboard_focus(wrapper->xsurface->surface);
            }
            std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
            std::string title_str = wrapper->xsurface->title ? wrapper->xsurface->title : app_id_str;
            if (TinexusServer::instance()) {
                if (!app_id_str.empty()) {
                    TinexusServer::instance()->notify_app_focus_changed(app_id_str, 1);
                }
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            }
        } else {
            FocusManager::instance().set_keyboard_focus(nullptr);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_focused_window("", "", false, false);
            }
        }
    }

void WlrootsBackend::xwayland_set_minimized(XwaylandWrapper* wrapper, bool minimized,
                                bool focus_on_restore,
                                bool from_show_desktop,
                                bool suppress_fallback_focus) {
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
        int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        const int32_t total_w = cur_w + (wrapper->frame ? 2 : 0);
        const int32_t total_h = cur_h + (wrapper->frame ? 30 : 0);
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (minimized) {
            if (wrapper->state_machine.state() == WindowState::Minimized) return;
            capture_window_thumbnail(wrapper, true);
            if (wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = cur_w;
                wrapper->saved_height = cur_h;
                wrapper->state_machine.update_floating_geometry(
                    wrapper->saved_x, wrapper->saved_y, cur_w, cur_h);
            }
            const int32_t start_x = wrapper->scene_tree->node.x;
            const int32_t start_y = wrapper->scene_tree->node.y;
            const bool started_diffusion = try_start_tray_diffusion_for_xwayland(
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
            wlr_xwayland_surface_set_minimized(wrapper->xsurface, true);
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_minimized(app_id_str);

            if (!started_diffusion) {
                constexpr double kEndScale = 0.88;
                const int32_t end_x = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kEndScale) * 0.5));
                const int32_t end_y = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kEndScale) * 0.5));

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

            if (m_active_xwayland == wrapper) {
                m_active_xwayland = nullptr;
                if (!suppress_fallback_focus) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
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

            const bool started_diffusion = try_start_tray_diffusion_for_xwayland(
                wrapper, app_id_str, false, rest_x, rest_y);

            wrapper->state_machine.request_restore();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, false);
            }
            wlr_xwayland_surface_set_minimized(wrapper->xsurface, false);
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);

            if (!started_diffusion) {
                constexpr double kStartScale = 0.88;
                const int32_t start_x = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t start_y = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));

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
                focus_xwayland(wrapper);
            } else if (wrapper->scene_tree) {
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                wlr_xwayland_surface_restack(wrapper->xsurface, nullptr, XCB_STACK_MODE_ABOVE);
            }
        }
    }

void WlrootsBackend::set_layer_surfaces_enabled(bool enabled) {
        int count = 0;
        for (auto* wrapper : m_layer_surfaces) {
            if (wrapper && wrapper->layer_surface && wrapper->scene_layer && wrapper->scene_layer->tree) {
                if (!enabled && wrapper->layer_surface->surface == m_lock_surface) {
                    continue; // Never disable the lock surface itself!
                }
                if (enabled && (!wrapper->layer_surface->surface || !wrapper->layer_surface->surface->mapped)) {
                    continue; // Do not re-enable unmapped overlays (e.g. hidden RestInTray or closed popups)
                }
                if (enabled && is_output_mirrored(wrapper->layer_surface->output)) {
                    const char* ns = wrapper->layer_surface->wl_namespace;
                    const bool is_lock_ns = (ns && (std::strcmp(ns, "tinexus-lock") == 0 ||
                                                    std::strcmp(ns, "lock") == 0 ||
                                                    std::strcmp(ns, "lockscreen") == 0));
                    if (!is_lock_ns) {
                        continue; // Keep duplicate layer surfaces suppressed on mirrored outputs.
                    }
                }
                wlr_scene_node_set_enabled(&wrapper->scene_layer->tree->node, enabled);
                count++;
            }
        }
        log::info("[LockState] {} {} layer-shell surfaces", 
            enabled ? "Restoring" : "Hiding", count);
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_wrapper_for_xdg_toplevel(const struct wlr_xdg_toplevel* t) const noexcept {
        if (!t) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel == t) return w.get();
        }
        return nullptr;
    }

bool WlrootsBackend::is_toplevel_mapped_live(const ToplevelWrapper* w) noexcept {
        return w && !w->is_closing &&
               w->state_machine.state() != WindowState::Closing &&
               w->toplevel && w->toplevel->base &&
               w->toplevel->base->surface &&
               w->toplevel->base->surface->mapped &&
               w->scene_tree != nullptr;
    }

bool WlrootsBackend::is_toplevel_modal(const ToplevelWrapper* w) noexcept {
        if (!w || !w->toplevel) return false;
        if (w->dialog) return w->dialog->modal;
        struct wlr_xdg_dialog_v1* d = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(w->toplevel);
        return d && d->modal;
    }

bool WlrootsBackend::has_mapped_live_parent(const ToplevelWrapper* w) const noexcept {
        if (!w || !w->toplevel || !w->toplevel->parent) return false;
        ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(w->toplevel->parent);
        if (!is_toplevel_mapped_live(p)) return false;
        const Workspace* ws = WorkspaceManager::instance().get_workspace(p->workspace_id);
        return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
    }

std::vector<WlrootsBackend::ToplevelWrapper*> WlrootsBackend::collect_descendants(const ToplevelWrapper* root,
                                                      bool modal_only,
                                                      bool include_minimized) const {
        std::vector<ToplevelWrapper*> out;
        if (!root || !root->toplevel) return out;
        std::vector<const ToplevelWrapper*> visited{root};
        std::vector<const ToplevelWrapper*> queue{root};
        size_t qi = 0;
        while (qi < queue.size()) {
            const ToplevelWrapper* cur = queue[qi++];
            for (const auto& cand : m_toplevels) {
                ToplevelWrapper* child = cand.get();
                if (!child || !child->toplevel || child->toplevel->parent != cur->toplevel) continue;
                if (std::find(visited.begin(), visited.end(), child) != visited.end()) continue;
                visited.push_back(child);
                queue.push_back(child);
                if (!is_toplevel_mapped_live(child)) continue;
                if (!include_minimized && child->state_machine.state() == WindowState::Minimized) continue;
                if (modal_only && !is_toplevel_modal(child)) continue;
                out.push_back(child);
            }
        }
        return out;
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_blocking_modal_descendant(const ToplevelWrapper* root) const {
        auto modals = collect_descendants(root, true, false);
        if (modals.empty()) return nullptr;
        // Prefer the most recently focused modal dialog.
        for (WindowWrapperBase* mru : m_focus_mru) {
            if (!mru || mru->wrapper_type != WrapperType::NativeToplevel) continue;
            auto* w = static_cast<ToplevelWrapper*>(mru);
            if (std::find(modals.begin(), modals.end(), w) != modals.end()) return w;
        }
        return modals.back();
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_root_ancestor(ToplevelWrapper* w) const noexcept {
        if (!w || !w->toplevel) return w;
        std::vector<ToplevelWrapper*> seen{w};
        ToplevelWrapper* cur = w;
        while (cur && cur->toplevel && cur->toplevel->parent) {
            ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(cur->toplevel->parent);
            if (!p || !is_toplevel_mapped_live(p)) break;
            if (std::find(seen.begin(), seen.end(), p) != seen.end()) break;
            seen.push_back(p);
            cur = p;
        }
        return cur;
    }

void WlrootsBackend::raise_active_detached_diffusions() noexcept {
        for (const auto& [id, st] : m_active_diffusions) {
            (void)id;
            if (st && st->diffusion_tree && (st->real_scene_tree == nullptr || st->is_close)) {
                wlr_scene_node_raise_to_top(&st->diffusion_tree->node);
            }
        }
    }

void WlrootsBackend::raise_family_above(ToplevelWrapper* anchor) {
        if (!anchor || !anchor->scene_tree) return;
        ToplevelWrapper* root = find_root_ancestor(anchor);
        if (!root || !root->scene_tree) root = anchor;
        auto raise_respecting_diffusion = [this](ToplevelWrapper* w) {
            if (!w || !w->scene_tree) return;
            const uint64_t wid = reinterpret_cast<uint64_t>(w);
            auto git = m_active_diffusions.find(wid);
            if (git != m_active_diffusions.end() && git->second && git->second->diffusion_tree) {
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
                wlr_scene_node_raise_to_top(&git->second->diffusion_tree->node);
            } else if (has_pending_max_diffusion(wid)) {
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
            } else {
                wlr_scene_node_set_enabled(&w->scene_tree->node, true);
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
            }
        };
        if (root->state_machine.state() != WindowState::Minimized) {
            raise_respecting_diffusion(root);
        }
        auto all = collect_descendants(root, false, false);
        // Non-modal children stay above parent; modal dialogs always stay topmost in the family.
        for (ToplevelWrapper* c : all) {
            if (c != anchor && !is_toplevel_modal(c) && c->scene_tree) {
                raise_respecting_diffusion(c);
            }
        }
        if (anchor != root && !is_toplevel_modal(anchor) && anchor->scene_tree &&
            anchor->state_machine.state() != WindowState::Minimized) {
            raise_respecting_diffusion(anchor);
        }
        for (ToplevelWrapper* c : all) {
            if (is_toplevel_modal(c) && c->scene_tree) {
                raise_respecting_diffusion(c);
            }
        }
        raise_active_detached_diffusions();
    }

void WlrootsBackend::detach_xdg_dialog(ToplevelWrapper* w) noexcept {
        if (!w) return;
        if (w->dialog_set_modal.link.next) {
            wl_list_remove(&w->dialog_set_modal.link);
            w->dialog_set_modal.link.next = nullptr;
        }
        if (w->dialog_destroy.link.next) {
            wl_list_remove(&w->dialog_destroy.link);
            w->dialog_destroy.link.next = nullptr;
        }
        w->dialog = nullptr;
    }

void WlrootsBackend::attach_xdg_dialog(ToplevelWrapper* w, struct wlr_xdg_dialog_v1* dlg) noexcept {
        if (!w || !dlg) return;
        if (w->dialog == dlg) return;
        detach_xdg_dialog(w);
        w->dialog = dlg;

        w->dialog_set_modal.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* tw = wl_container_of(l, tw, dialog_set_modal);
            if (!tw || !tw->backend || !tw->dialog) return;
            log::info("[XDGDialog] set_modal={} app_id='{}' has_parent={} mapped={}",
                      tw->dialog->modal,
                      (tw->toplevel && tw->toplevel->app_id) ? tw->toplevel->app_id : "unknown",
                      (tw->toplevel && tw->toplevel->parent != nullptr),
                      is_toplevel_mapped_live(tw));
            if (tw->dialog->modal && is_toplevel_mapped_live(tw)) {
                tw->backend->raise_family_above(tw);
                if (tw->toplevel && tw->toplevel->parent) {
                    ToplevelWrapper* parent = tw->backend->find_wrapper_for_xdg_toplevel(tw->toplevel->parent);
                    if (parent && tw->backend->m_active_toplevel == parent) {
                        tw->backend->focus_toplevel(tw);
                    }
                }
            }
        };
        wl_signal_add(&dlg->events.set_modal, &w->dialog_set_modal);

        w->dialog_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* tw = wl_container_of(l, tw, dialog_destroy);
            if (!tw) return;
            detach_xdg_dialog(tw);
        };
        wl_signal_add(&dlg->events.destroy, &w->dialog_destroy);
    }

void WlrootsBackend::handle_xdg_new_dialog(struct wl_listener* l, void* data) {
        WlrootsBackend* self = wl_container_of(l, self, m_xdg_new_dialog);
        auto* dlg = static_cast<struct wlr_xdg_dialog_v1*>(data);
        if (!self || !dlg || !dlg->xdg_toplevel) return;
        ToplevelWrapper* w = self->find_wrapper_for_xdg_toplevel(dlg->xdg_toplevel);
        if (!w) return;
        self->attach_xdg_dialog(w, dlg);
        log::info("[XDGDialog] Attached xdg_dialog_v1 (modal={}) to app_id='{}'",
                  dlg->modal, (w->toplevel && w->toplevel->app_id) ? w->toplevel->app_id : "unknown");
        if (dlg->modal && is_toplevel_mapped_live(w)) {
            self->raise_family_above(w);
        }
    }

void WlrootsBackend::focus_toplevel(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->surface) {
            if (m_active_toplevel != nullptr) {
                if (m_active_toplevel->toplevel && is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
                }
                m_active_toplevel = nullptr;
            }
            FocusManager::instance().set_keyboard_focus(nullptr);
            return;
        }

        // If a mapped modal dialog is open for this window, redirect focus to it instead of
        // letting the parent steal focus or rise above its modal dialog.
        if (ToplevelWrapper* blocking = find_blocking_modal_descendant(wrapper)) {
            if (blocking != wrapper) {
                wrapper = blocking;
            }
        }

        if (m_is_locked) {
            // When locked, ONLY the lock surface pointer is permitted to receive focus
            if (m_lock_surface == nullptr || wrapper->toplevel->base->surface != m_lock_surface) {
                return;
            }
        }
        if (wrapper->state_machine.state() == WindowState::Minimized) {
            wrapper->state_machine.request_restore();
            if (wrapper->scene_tree) {
                wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
            }
            log::info("[Window] Restored minimized window upon focus");
            std::string app_id_str = (wrapper->toplevel && wrapper->toplevel->app_id) ? wrapper->toplevel->app_id : "";
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);
        }
        if (m_active_toplevel != nullptr && m_active_toplevel != wrapper) {
            if (m_active_toplevel->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_toplevel->foreign_handle, false);
            }
            if (m_active_toplevel->toplevel) {
                if (is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
                }
                if (m_active_toplevel->frame) {
                    TinexusDecorationManager::instance().set_toplevel_active(m_active_toplevel->toplevel, false);
                }
            }
        }
        if (m_active_xwayland != nullptr) {
            if (m_active_xwayland->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_xwayland->foreign_handle, false);
            }
            if (m_active_xwayland->xsurface) {
                wlr_xwayland_surface_activate(m_active_xwayland->xsurface, false);
            }
            if (m_active_xwayland->frame) {
                m_active_xwayland->frame->set_active(false);
            }
            m_active_xwayland = nullptr;
        }
        m_active_toplevel = wrapper;
        if (wrapper) {
            if (!m_in_alttab) {
                const bool had_alttab = !m_alttab_snapshot.empty();
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                if (had_alttab) broadcast_alttab_state(false);
                touch_focus_mru(wrapper);
            }
        }
        log::info("[Window] Focus window app_id='{}' title='{}'",
                  wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                  wrapper->toplevel->title ? wrapper->toplevel->title : "untitled");
        if (wrapper->scene_tree) {
            raise_family_above(wrapper);
        }
        if (is_xdg_surface_initialized(wrapper->toplevel->base)) {
            wlr_xdg_toplevel_set_activated(wrapper->toplevel, true);
        }
        if (wrapper->frame && wrapper->toplevel) {
            TinexusDecorationManager::instance().set_toplevel_active(wrapper->toplevel, true);
        }
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, true);
        }
        FocusManager::instance().set_keyboard_focus(wrapper->toplevel->base->surface);

        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        std::string title_str = wrapper->toplevel->title ? wrapper->toplevel->title : app_id_str;
        if (TinexusServer::instance()) {
            if (!app_id_str.empty()) {
                TinexusServer::instance()->notify_app_focus_changed(app_id_str, 1);
            }
            TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
        }
    }

bool WlrootsBackend::wrapper_matches_app_id(const WindowWrapperBase* base,
                                const std::string& app_id) const noexcept {
        if (!base) return false;
        auto& resolver = tinexus::common::DesktopEntryResolver::instance();
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            const auto* w = static_cast<const ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->app_id || w->is_closing) return false;
            return resolver.matches_app_id_exact(app_id, w->toplevel->app_id);
        }
        const auto* xw = static_cast<const XwaylandWrapper*>(base);
        if (!xw->xsurface || !xw->xsurface->c_class || xw->is_closing) return false;
        return resolver.matches_app_id_exact(app_id, xw->xsurface->c_class);
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_best_window_by_app_id(const std::string& app_id) const noexcept {
        if (app_id.empty()) return nullptr;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();

        // 1. Most recently used matching window on the active workspace
        for (WindowWrapperBase* w : m_focus_mru) {
            if (wrapper_matches_app_id(w, app_id) &&
                resolve_wrapper_workspace_id(w) == active_ws) {
                return w;
            }
        }
        // 2. Most recently used matching window on any workspace
        for (WindowWrapperBase* w : m_focus_mru) {
            if (wrapper_matches_app_id(w, app_id)) {
                return w;
            }
        }
        // 3. Fallback scan if a mapped window has not entered MRU yet
        for (const auto& w : m_toplevels) {
            if (wrapper_matches_app_id(w.get(), app_id) &&
                resolve_wrapper_workspace_id(w.get()) == active_ws) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (wrapper_matches_app_id(xw.get(), app_id) &&
                resolve_wrapper_workspace_id(xw.get()) == active_ws) {
                return xw.get();
            }
        }
        for (const auto& w : m_toplevels) {
            if (wrapper_matches_app_id(w.get(), app_id)) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (wrapper_matches_app_id(xw.get(), app_id)) {
                return xw.get();
            }
        }
        return nullptr;
    }

void WlrootsBackend::focus_app(const std::string& app_id) noexcept {
        if (WindowWrapperBase* target = find_best_window_by_app_id(app_id)) {
            activate_wrapper_common(target);
        }
    }

bool WlrootsBackend::has_app(const std::string& app_id) const noexcept {
        return find_best_window_by_app_id(app_id) != nullptr;
    }

bool WlrootsBackend::restore_window_by_app_id(const std::string& app_id) noexcept {
        WindowWrapperBase* target = find_best_window_by_app_id(app_id);
        if (!target) return false;
        activate_wrapper_common(target);
        return true;
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_window_by_stable_id(uint64_t id) const noexcept {
        if (id == 0) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && w->stable_id == id && !w->is_closing) return w.get();
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (xw && xw->stable_id == id && !xw->is_closing) return xw.get();
        }
        return nullptr;
    }

bool WlrootsBackend::is_wrapper_minimized(const WindowWrapperBase* base) noexcept {
        if (!base) return true;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<const ToplevelWrapper*>(base)->state_machine.state() == WindowState::Minimized;
        }
        return static_cast<const XwaylandWrapper*>(base)->state_machine.state() == WindowState::Minimized;
    }

bool WlrootsBackend::is_wrapper_fullscreen(const WindowWrapperBase* base) noexcept {
        if (!base) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<const ToplevelWrapper*>(base)->is_fullscreen;
        }
        return static_cast<const XwaylandWrapper*>(base)->is_fullscreen;
    }

bool WlrootsBackend::is_wrapper_mapped_and_eligible(WindowWrapperBase* base, uint32_t active_ws) const noexcept {
        if (!base) return false;
        if (resolve_wrapper_workspace_id(base) != active_ws) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            const auto* w = static_cast<const ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped || w->is_closing) return false;
            return w->state_machine.state() != WindowState::Minimized;
        }
        const auto* xw = static_cast<const XwaylandWrapper*>(base);
        if (!xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped || xw->is_closing) return false;
        return xw->state_machine.state() != WindowState::Minimized;
    }

void WlrootsBackend::show_desktop_minimize() noexcept {
        if (m_is_locked || m_shell_appgrid_blur_active || !m_alttab_snapshot.empty()) return;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();

        std::vector<WindowWrapperBase*> bottom_to_top;
        auto push_unique = [&](WindowWrapperBase* w) {
            if (std::find(bottom_to_top.begin(), bottom_to_top.end(), w) == bottom_to_top.end()) {
                bottom_to_top.push_back(w);
            }
        };
        // Non-MRU mapped windows first (lowest), then reverse MRU (oldest -> most recent).
        for (const auto& w : m_toplevels) {
            if (is_wrapper_mapped_and_eligible(w.get(), active_ws) &&
                std::find(m_focus_mru.begin(), m_focus_mru.end(), w.get()) == m_focus_mru.end()) {
                push_unique(w.get());
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (is_wrapper_mapped_and_eligible(xw.get(), active_ws) &&
                std::find(m_focus_mru.begin(), m_focus_mru.end(), xw.get()) == m_focus_mru.end()) {
                push_unique(xw.get());
            }
        }
        for (auto it = m_focus_mru.rbegin(); it != m_focus_mru.rend(); ++it) {
            if (is_wrapper_mapped_and_eligible(*it, active_ws)) {
                push_unique(*it);
            }
        }
        if (bottom_to_top.empty()) {
            return;
        }

        uint64_t focused_id = 0;
        if (m_active_toplevel && is_wrapper_mapped_and_eligible(m_active_toplevel, active_ws)) {
            focused_id = m_active_toplevel->stable_id;
        } else if (m_active_xwayland && is_wrapper_mapped_and_eligible(m_active_xwayland, active_ws)) {
            focused_id = m_active_xwayland->stable_id;
        }

        std::vector<tinexus::comp::ShowDesktopEntry> batch;
        batch.reserve(bottom_to_top.size());
        for (WindowWrapperBase* w : bottom_to_top) {
            batch.push_back({w->stable_id, is_wrapper_fullscreen(w)});
        }
        m_show_desktop.add_minimized(active_ws, batch, focused_id);

        for (WindowWrapperBase* w : bottom_to_top) {
            if (w->wrapper_type == WrapperType::NativeToplevel) {
                toplevel_set_minimized(static_cast<ToplevelWrapper*>(w), true, true, false, true);
            } else {
                xwayland_set_minimized(static_cast<XwaylandWrapper*>(w), true, false, false, true);
            }
        }
        FocusManager::instance().set_keyboard_focus(nullptr);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_focused_window("", "", false, false);
        }
        log::info("[Gesture] Show desktop: minimized {} window(s) on workspace {}", batch.size(), active_ws);
    }

void WlrootsBackend::show_desktop_restore() noexcept {
        if (m_is_locked || m_shell_appgrid_blur_active || !m_alttab_snapshot.empty()) return;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        auto plan = m_show_desktop.take_restore_plan(active_ws);
        if (plan.entries.empty()) {
            return;
        }

        // Preserve any new window that is currently focused & non-minimized on this workspace.
        WindowWrapperBase* keep_on_top = nullptr;
        if (m_active_toplevel && is_wrapper_mapped_and_eligible(m_active_toplevel, active_ws)) {
            keep_on_top = m_active_toplevel;
        } else if (m_active_xwayland && is_wrapper_mapped_and_eligible(m_active_xwayland, active_ws)) {
            keep_on_top = m_active_xwayland;
        }
        if (keep_on_top) {
            const uint64_t keep_id = keep_on_top->stable_id;
            const bool was_in_plan = std::any_of(
                plan.entries.begin(), plan.entries.end(),
                [&](const auto& e) { return e.window_id == keep_id; });
            if (was_in_plan) keep_on_top = nullptr;
        }

        WindowWrapperBase* last_restored = nullptr;
        WindowWrapperBase* preferred_restored = nullptr;

        for (const auto& entry : plan.entries) {
            WindowWrapperBase* w = find_window_by_stable_id(entry.window_id);
            if (!w || !is_wrapper_minimized(w)) continue;
            if (w->wrapper_type == WrapperType::NativeToplevel) {
                auto* tw = static_cast<ToplevelWrapper*>(w);
                toplevel_set_minimized(tw, false, true, false, true);
                if (entry.was_fullscreen && !tw->is_fullscreen) {
                    toplevel_set_fullscreen(tw, true);
                }
            } else {
                auto* xw = static_cast<XwaylandWrapper*>(w);
                xwayland_set_minimized(xw, false, false, true);
                if (entry.was_fullscreen && !xw->is_fullscreen) {
                    xwayland_set_fullscreen(xw, true);
                }
            }
            last_restored = w;
            if (w->stable_id == plan.preferred_focus_id) {
                preferred_restored = w;
            }
        }

        if (keep_on_top) {
            // Keep the newly opened window strictly on top and focused.
            if (keep_on_top->wrapper_type == WrapperType::NativeToplevel) {
                focus_toplevel(static_cast<ToplevelWrapper*>(keep_on_top));
            } else {
                focus_xwayland(static_cast<XwaylandWrapper*>(keep_on_top));
            }
        } else if (WindowWrapperBase* target = preferred_restored ? preferred_restored : last_restored) {
            if (target->wrapper_type == WrapperType::NativeToplevel) {
                focus_toplevel(static_cast<ToplevelWrapper*>(target));
            } else {
                focus_xwayland(static_cast<XwaylandWrapper*>(target));
            }
        }
        log::info("[Gesture] Restore desktop: processed {} window(s) on workspace {} (keep_new_top={})",
                  plan.entries.size(), active_ws, keep_on_top != nullptr);
    }

bool WlrootsBackend::minimize_window_by_app_id(const std::string& app_id) noexcept {
        std::string canonical = get_canonical_app_id(app_id);
        for (const auto& w : m_toplevels) {
            if (w->toplevel && w->toplevel->app_id &&
                (std::string(w->toplevel->app_id) == app_id ||
                 get_canonical_app_id(w->toplevel->app_id) == canonical)) {
                if (w->state_machine.state() != WindowState::Minimized) {
                    toplevel_set_minimized(w.get(), true);
                }
                return true;
            }
        }
        for (const auto& w : m_xwayland_surfaces) {
            if (w->xsurface && w->xsurface->c_class &&
                (std::string(w->xsurface->c_class) == app_id ||
                 get_canonical_app_id(w->xsurface->c_class) == canonical)) {
                if (w->state_machine.state() != WindowState::Minimized) {
                    xwayland_set_minimized(w.get(), true);
                }
                return true;
            }
        }
        return false;
    }

void WlrootsBackend::fill_workspace_windows_payload(tinexus::ipcd::protocol::WorkspaceWindowsPayload& out) const noexcept {
        out = tinexus::ipcd::protocol::WorkspaceWindowsPayload{};
        auto& ws_mgr = WorkspaceManager::instance();
        out.active_workspace_id = ws_mgr.active_workspace_id();

        int32_t ref_w = 1920;
        int32_t ref_h = 1080;
        if (!m_outputs.empty() && m_outputs.front() && m_outputs.front()->get_wlr_output()) {
            OutputGeometry og = get_output_geometry(m_outputs.front()->get_wlr_output());
            if (og.logical_width > 0 && og.logical_height > 0) {
                ref_w = og.logical_width;
                ref_h = og.logical_height;
            }
        }
        out.output_width = ref_w;
        out.output_height = ref_h;

        auto append_entry = [&](uint64_t win_id, uint32_t ws_id, int32_t wx, int32_t wy,
                                int32_t ww, int32_t wh, bool focused, bool minimized, bool fullscreen,
                                bool maximized, bool has_ssd,
                                const std::string& app_id, const std::string& title) {
            if (out.count >= 24) return;
            auto& ent = out.entries[out.count++];
            ent = tinexus::ipcd::protocol::WorkspaceWindowEntry{};
            ent.window_id = win_id;
            ent.workspace_id = ws_id;
            ent.x = wx;
            ent.y = wy;
            ent.width = std::max<int32_t>(120, ww);
            ent.height = std::max<int32_t>(80, wh);
            ent.thumb_rev = get_thumb_rev(win_id);
            ent.is_focused = focused ? 1 : 0;
            ent.is_minimized = minimized ? 1 : 0;
            ent.is_fullscreen = fullscreen ? 1 : 0;
            ent.reserved = (maximized ? tinexus::ipcd::protocol::kWsWinFlagMaximized : 0u) |
                           (has_ssd   ? tinexus::ipcd::protocol::kWsWinFlagHasSsd   : 0u);
            if (!app_id.empty()) {
                std::strncpy(ent.app_id, app_id.c_str(), sizeof(ent.app_id) - 1);
            }
            if (!title.empty()) {
                std::strncpy(ent.title, title.c_str(), sizeof(ent.title) - 1);
            }
        };

        auto is_excluded_workspace_window = [](const char* raw_aid, const char* raw_ttl) -> bool {
            auto is_excluded_token = [](const char* raw) -> bool {
                if (!raw || !raw[0]) return false;
                const std::string low = tinexus::common::desktop::strip_desktop_suffix(
                    tinexus::common::desktop::to_lower(tinexus::common::desktop::trim_sv(raw)));
                return low == "tinexus-launcher" ||
                       low == "launcher" ||
                       low == "io.tinexus.shell.launcher" ||
                       low == "tinexus-dock" ||
                       low == "dock" ||
                       low == "io.tinexus.shell.dock" ||
                       low == "restintray" ||
                       low == "restintraywindow" ||
                       low == "restintraypopupwindow" ||
                       low == "tinexus-shell" ||
                       low == "io.tinexus.shell" ||
                       low == "io.tinexus.shell.topbar" ||
                       low == "tinexus-polkit-agent";
            };
            return is_excluded_token(raw_aid) || is_excluded_token(raw_ttl);
        };

        for (const auto& w : m_toplevels) {
            if (!w || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) continue;
            if (!w->toplevel->base->surface->mapped || w->is_closing) continue;
            if (w->toplevel->base->surface == m_lock_surface) continue;
            const char* raw_aid = w->toplevel->app_id ? w->toplevel->app_id : "";
            const char* raw_ttl = w->toplevel->title ? w->toplevel->title : "";
            if (is_excluded_workspace_window(raw_aid, raw_ttl)) {
                continue;
            }
            const bool is_min = (w->state_machine.state() == WindowState::Minimized);
            const bool is_max = w->is_maximized || (w->state_machine.state() == WindowState::Maximized);
            const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
            const int32_t wx = w->scene_tree ? w->scene_tree->node.x : w->saved_x;
            const int32_t wy = w->scene_tree ? w->scene_tree->node.y : w->saved_y;
            const int32_t gw = (w->toplevel->base->current.geometry.width > 0)
                ? w->toplevel->base->current.geometry.width
                : (w->saved_width > 0 ? w->saved_width : 800);
            const int32_t gh = (w->toplevel->base->current.geometry.height > 0)
                ? w->toplevel->base->current.geometry.height
                : (w->saved_height > 0 ? w->saved_height : 600);
            const int32_t ww = gw + (has_ssd ? 2 : 0);
            const int32_t wh = gh + (has_ssd ? 30 : 0);
            const std::string aid = raw_aid[0] ? get_canonical_app_id(raw_aid) : "application-x-executable";
            const std::string ttl = raw_ttl[0] ? raw_ttl : aid;
            // Keep each window in its real Space (including Dedicated Fullscreen Spaces >= 100)
            // so Overview renders every fullscreen app inside its own dedicated space card.
            append_entry(reinterpret_cast<uint64_t>(w.get()), w->workspace_id, wx, wy, ww, wh,
                         m_active_toplevel == w.get(), is_min, w->is_fullscreen, is_max, has_ssd, aid, ttl);
        }

        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped || xw->is_closing) continue;
            const char* raw_cls = xw->xsurface->c_class ? xw->xsurface->c_class : "";
            const char* raw_ttl = xw->xsurface->title ? xw->xsurface->title : "";
            if (is_excluded_workspace_window(raw_cls, raw_ttl)) {
                continue;
            }
            const bool is_min = (xw->state_machine.state() == WindowState::Minimized);
            const bool is_max = xw->is_maximized;
            const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
            const int32_t wx = xw->scene_tree ? xw->scene_tree->node.x : xw->xsurface->x;
            const int32_t wy = xw->scene_tree ? xw->scene_tree->node.y : xw->xsurface->y;
            const int32_t gw = xw->xsurface->width > 0 ? xw->xsurface->width : (xw->saved_width > 0 ? xw->saved_width : 800);
            const int32_t gh = xw->xsurface->height > 0 ? xw->xsurface->height : (xw->saved_height > 0 ? xw->saved_height : 600);
            const int32_t ww = gw + (has_ssd ? 2 : 0);
            const int32_t wh = gh + (has_ssd ? 30 : 0);
            const std::string aid = (xw->xsurface->c_class && xw->xsurface->c_class[0])
                ? get_canonical_app_id(xw->xsurface->c_class) : "application-x-executable";
            const std::string ttl = (xw->xsurface->title && xw->xsurface->title[0]) ? xw->xsurface->title : aid;
            // Keep each XWayland window in its real Space (including Dedicated Fullscreen Spaces).
            append_entry(reinterpret_cast<uint64_t>(xw.get()), xw->workspace_id, wx, wy, ww, wh,
                         m_active_xwayland == xw.get(), is_min, xw->is_fullscreen, is_max, has_ssd, aid, ttl);
        }
    }

bool WlrootsBackend::move_window_to_workspace(uint64_t window_id, uint32_t target_workspace_id) noexcept {
        auto& ws_mgr = WorkspaceManager::instance();
        const Workspace* target_ws = ws_mgr.get_workspace(target_workspace_id);
        if (!target_ws || target_ws->kind != WorkspaceKind::Desktop) {
            return false;
        }
        struct wlr_scene_tree* target_tree = ws_mgr.get_workspace_scene_tree(target_workspace_id);
        if (!target_tree) return false;

        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_fullscreen) {
                toplevel_set_fullscreen(w.get(), false);
            }
            if (w->workspace_id == target_workspace_id) return true;
            // Capture the window's last valid frame BEFORE moving it into an inactive workspace tree.
            capture_window_thumbnail(w.get(), true);
            const uint32_t prev_ws = w->workspace_id;
            w->workspace_id = target_workspace_id;
            w->restore_workspace_id = target_workspace_id;
            ws_mgr.add_window_to_workspace(target_workspace_id, window_id);
            restore_window_node(w->scene_tree, target_workspace_id);
            for (ToplevelWrapper* child : collect_descendants(w.get(), false, true)) {
                child->workspace_id = target_workspace_id;
                child->restore_workspace_id = target_workspace_id;
                ws_mgr.add_window_to_workspace(target_workspace_id, reinterpret_cast<uint64_t>(child));
                if (child->scene_tree) restore_window_node(child->scene_tree, target_workspace_id);
            }
            wlr_scene_node_set_enabled(&target_tree->node,
                                       target_ws->is_active || ws_mgr.has_active_animation());
            if (prev_ws == ws_mgr.active_workspace_id() && m_active_toplevel == w.get()) {
                if (w->frame) TinexusDecorationManager::instance().set_toplevel_active(w->toplevel, false);
                m_active_toplevel = nullptr;
                restore_top_window_focus();
            }
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            schedule_workspace_windows_notify();
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Moved native toplevel {} from workspace {} to {}",
                      window_id, prev_ws, target_workspace_id);
            return true;
        }

        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_fullscreen) {
                xwayland_set_fullscreen(xw.get(), false);
            }
            if (xw->workspace_id == target_workspace_id) return true;
            // Capture the window's last valid frame BEFORE moving it into an inactive workspace tree.
            capture_window_thumbnail(xw.get(), true);
            const uint32_t prev_ws = xw->workspace_id;
            xw->workspace_id = target_workspace_id;
            xw->restore_workspace_id = target_workspace_id;
            ws_mgr.add_window_to_workspace(target_workspace_id, window_id);
            restore_window_node(xw->scene_tree, target_workspace_id);
            wlr_scene_node_set_enabled(&target_tree->node,
                                       target_ws->is_active || ws_mgr.has_active_animation());
            if (prev_ws == ws_mgr.active_workspace_id() && m_active_xwayland == xw.get()) {
                m_active_xwayland = nullptr;
                restore_top_window_focus();
            }
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Moved XWayland window {} from workspace {} to {}",
                      window_id, prev_ws, target_workspace_id);
            return true;
        }
        return false;
    }

bool WlrootsBackend::close_window_by_id(uint64_t window_id) noexcept {
        if (m_is_locked || window_id == 0) {
            return false;
        }
        auto arm_pending_close = [this, window_id]() {
            if (!m_alttab_snapshot.empty() && m_pending_close_timer) {
                m_pending_close_window_id = window_id;
                wl_event_source_timer_update(m_pending_close_timer, 1500);
            }
        };
        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_closing || !w->toplevel) return false;
            if (ToplevelWrapper* modal = find_blocking_modal_descendant(w.get())) {
                log::info("[XDGDialog] Blocked close_window_by_id on parent with active modal child");
                focus_toplevel(modal);
                return false;
            }
            arm_pending_close();
            wlr_xdg_toplevel_send_close(w->toplevel);
            log::info("[Workspace] Requested graceful close for native toplevel {}", window_id);
            return true;
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_closing || !xw->xsurface) return false;
            arm_pending_close();
            wlr_xwayland_surface_close(xw->xsurface);
            log::info("[Workspace] Requested graceful close for XWayland window {}", window_id);
            return true;
        }
        return false;
    }

bool WlrootsBackend::focus_window_by_id(uint64_t window_id) noexcept {
        if (m_is_locked || window_id == 0) {
            return false;
        }
        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped) {
                return false;
            }
            if (w->workspace_id > 0 && w->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
                WorkspaceManager::instance().switch_workspace(w->workspace_id);
            }
            if (w->state_machine.state() == WindowState::Minimized) {
                toplevel_set_minimized(w.get(), false);
            }
            focus_toplevel(w.get());
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Focused native toplevel {} (ws={})", window_id, w->workspace_id);
            return true;
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_closing || !xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped) {
                return false;
            }
            if (xw->workspace_id > 0 && xw->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
                WorkspaceManager::instance().switch_workspace(xw->workspace_id);
            }
            if (xw->state_machine.state() == WindowState::Minimized) {
                xwayland_set_minimized(xw.get(), false);
            }
            focus_xwayland(xw.get());
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Focused XWayland window {} (ws={})", window_id, xw->workspace_id);
            return true;
        }
        return false;
    }

void WlrootsBackend::snap_active_window(SnapMode mode) noexcept {
        if (m_active_toplevel) {
            toplevel_set_snap(m_active_toplevel, mode);
        }
    }

void WlrootsBackend::maximize_active_window() noexcept {
        if (m_active_xwayland) {
            xwayland_set_maximized(m_active_xwayland, true);
        } else if (m_active_toplevel) {
            toplevel_set_maximized(m_active_toplevel, true);
        }
    }

void WlrootsBackend::restore_active_window() noexcept {
        if (m_active_xwayland) {
            if (m_active_xwayland->is_maximized) {
                xwayland_set_maximized(m_active_xwayland, false);
            } else if (m_active_xwayland->state_machine.snap_mode() != SnapMode::None) {
                m_active_xwayland->state_machine.request_restore();
            }
        } else if (m_active_toplevel) {
            if (m_active_toplevel->state_machine.state() == WindowState::Maximized) {
                toplevel_set_maximized(m_active_toplevel, false);
            } else if (m_active_toplevel->state_machine.snap_mode() != SnapMode::None) {
                toplevel_restore_snap(m_active_toplevel);
            }
        }
    }

void WlrootsBackend::fullscreen_active_window() noexcept {
        if (m_active_xwayland) {
            xwayland_set_fullscreen(m_active_xwayland, !m_active_xwayland->is_fullscreen);
        } else if (m_active_toplevel) {
            toplevel_set_fullscreen(m_active_toplevel, !m_active_toplevel->is_fullscreen);
        }
    }

void WlrootsBackend::dismiss_launcher() noexcept {
        // 1. Hide any launcher layer-surface nodes immediately so it cannot stay raised above the lock.
        for (auto* w : m_layer_surfaces) {
            if (!w || !w->layer_surface) continue;
            const char* ns = w->layer_surface->wl_namespace;
            if (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0)) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
            }
        }
        // 2. Hide and close any launcher XDG toplevels.
        for (const auto& w : m_toplevels) {
            if (!w || !w->toplevel || !w->toplevel->app_id) continue;
            std::string aid(w->toplevel->app_id);
            if (aid == "tinexus-launcher" || aid == "launcher" ||
                aid == tinexus::common::dbus::service::Launcher) {
                if (w->scene_tree) {
                    wlr_scene_node_set_enabled(&w->scene_tree->node, false);
                }
                wlr_xdg_toplevel_send_close(w->toplevel);
            }
        }
        // 3. Ask the running launcher process to dismiss cleanly so it does not reappear on unlock.
        const std::string sock_path =
            tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-launcher-single";
        int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (s >= 0) {
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(s, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                static constexpr const char kMsg[] = "dismiss\n";
                ssize_t wres = ::send(s, kMsg, sizeof(kMsg) - 1, MSG_NOSIGNAL);
                (void)wres;
                log::info("[Backend] Sent dismiss to running launcher via socket at {}", sock_path);
            }
            ::close(s);
        }
    }

bool WlrootsBackend::toggle_launcher() noexcept {
        if (m_is_locked) {
            log::warn("[Backend] Blocking toggle_launcher() while session is locked");
            dismiss_launcher();
            return false;
        }
        bool signaled = false;

        // 1. First attempt to signal running launcher instance via local socket
        const std::vector<std::string> candidates = {
            tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-launcher-single",
        };

        for (const auto& sock_path : candidates) {
            int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (s < 0) continue;

            struct timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 100000; // 100ms timeout
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(s, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                const char* msg = "toggle\n";
                ssize_t wres = ::send(s, msg, std::strlen(msg), MSG_NOSIGNAL);
                (void)wres;
                ::close(s);
                log::info("[Backend] Sent toggle to running launcher via socket at {}", sock_path);
                signaled = true;
                break;
            }
            ::close(s);
        }

        // 2. Assert keyboard focus to the launcher layer-surface AFTER sending IPC toggle
        for (const auto* w : m_layer_surfaces) {
            if (w && w->layer_surface) {
                const char* ns = w->layer_surface->wl_namespace;
                if (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0)) {
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (w->layer_surface->surface && w->layer_surface->surface->mapped) {
                        log::info("[Backend] Asserting keyboard focus to launcher surface={}",
                                  static_cast<void*>(w->layer_surface->surface));
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    return true;
                }
            }
        }

        if (signaled) {
            return true;
        }

        // 3. Check toplevels
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel && w->toplevel->app_id) {
                std::string aid(w->toplevel->app_id);
                if (aid == "tinexus-launcher" || aid == "launcher" || aid == tinexus::common::dbus::service::Launcher) {
                    log::info("[Backend] Closing existing launcher instance via XDG close");
                    wlr_xdg_toplevel_send_close(w->toplevel);
                    return true;
                }
            }
        }
        return false;
    }

} // namespace tinexus::comp
