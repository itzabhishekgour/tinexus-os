// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"
#include "comp/wlr_buffer_compat.hpp"

namespace tinexus::comp {

[[nodiscard]] bool WlrootsBackend::has_active_diffusion(uint64_t window_id) const noexcept {
        return m_active_diffusions.find(window_id) != m_active_diffusions.end();
    }

[[nodiscard]] bool WlrootsBackend::has_pending_max_diffusion(uint64_t window_id) const noexcept {
        return m_pending_max_diffusions.find(window_id) != m_pending_max_diffusions.end();
    }

int WlrootsBackend::handle_pending_max_diffusion_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        std::vector<uint64_t> due;
        int64_t next_rem = 0;
        for (const auto& [id, pm] : self->m_pending_max_diffusions) {
            if (now_ms >= pm.deadline_ms) {
                due.push_back(id);
            } else {
                const int64_t rem = std::max<int64_t>(10, pm.deadline_ms - now_ms);
                next_rem = (next_rem == 0) ? rem : std::min(next_rem, rem);
            }
        }
        for (uint64_t id : due) {
            self->maybe_trigger_pending_max_diffusion(id, 0, 0, true);
        }
        if (next_rem > 0 && self->m_pending_max_diffusion_timer) {
            wl_event_source_timer_update(self->m_pending_max_diffusion_timer, static_cast<int>(next_rem));
        }
        return 0;
    }

void WlrootsBackend::defer_maximized_diffusion(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const WorkArea& wa,
        const WorkArea& client_wa,
        bool is_xwayland) noexcept {
        if (!real_scene_tree || !out) return;
        AnimationManager::instance().cancel_animation(anim_id);
        PendingMaxDiffusion pm{};
        pm.window_id = anim_id;
        pm.real_scene_tree = real_scene_tree;
        pm.out = out;
        pm.wa = wa;
        pm.client_wa = client_wa;
        pm.is_xwayland = is_xwayland;
        pm.deadline_ms = monotonic_ms() + 450;
        m_pending_max_diffusions[anim_id] = pm;
        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        if (!m_pending_max_diffusion_timer && m_display) {
            struct wl_event_loop* loop = wl_display_get_event_loop(m_display);
            if (loop) {
                m_pending_max_diffusion_timer = wl_event_loop_add_timer(loop, handle_pending_max_diffusion_timer, this);
            }
        }
        if (m_pending_max_diffusion_timer) {
            wl_event_source_timer_update(m_pending_max_diffusion_timer, 450);
        }
    }

void WlrootsBackend::maybe_trigger_pending_max_diffusion(uint64_t window_id, int32_t cur_w, int32_t cur_h, bool force_timeout) noexcept {
        auto it = m_pending_max_diffusions.find(window_id);
        if (it == m_pending_max_diffusions.end()) return;
        const PendingMaxDiffusion pm = it->second;
        int32_t buf_w = 0, buf_h = 0;
        get_scene_tree_max_buffer_size(pm.real_scene_tree, buf_w, buf_h);
        if (!force_timeout) {
            if (std::abs(cur_w - pm.client_wa.width) > 2 || std::abs(cur_h - pm.client_wa.height) > 2) {
                return;
            }
            if (buf_w > 0 && buf_h > 0 &&
                (std::abs(buf_w - pm.client_wa.width) > 2 || std::abs(buf_h - pm.client_wa.height) > 2)) {
                return;
            }
        }
        m_pending_max_diffusions.erase(it);

        bool valid_live = false;
        int32_t geom_x = 0, geom_y = 0;
        int32_t w = cur_w, h = cur_h;
        TinexusWindowFrame* frame = nullptr;
        if (pm.is_xwayland) {
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                    !xw->is_closing && xw->is_maximized &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                    xw->scene_tree == pm.real_scene_tree) {
                    if (w <= 0) w = xw->xsurface->width;
                    if (h <= 0) h = xw->xsurface->height;
                    frame = xw->frame;
                    valid_live = true;
                    break;
                }
            }
        } else {
            for (const auto& tw : m_toplevels) {
                if (tw && reinterpret_cast<uint64_t>(tw.get()) == window_id &&
                    !tw->is_closing && tw->is_maximized &&
                    tw->state_machine.state() != WindowState::Minimized &&
                    tw->toplevel && tw->toplevel->base && tw->toplevel->base->surface &&
                    tw->toplevel->base->surface->mapped &&
                    tw->scene_tree == pm.real_scene_tree) {
                    if (w <= 0) w = tw->toplevel->base->current.geometry.width;
                    if (h <= 0) h = tw->toplevel->base->current.geometry.height;
                    if (!tw->frame && tw->toplevel->base->current.geometry.width > 0) {
                        geom_x = tw->toplevel->base->current.geometry.x;
                        geom_y = tw->toplevel->base->current.geometry.y;
                    }
                    frame = tw->frame;
                    valid_live = true;
                    break;
                }
            }
        }
        if (!valid_live) return;

        // Cancel any pre-map geometry animation and reset scale before snapshotting.
        AnimationManager::instance().cancel_animation(window_id);
        if (frame && w > 0 && h > 0) {
            frame->update_geometry(w, h);
        }
        apply_window_visual_transform_xy(pm.real_scene_tree, frame, 1.0, 1.0, 1.0);
        wlr_scene_node_set_position(&pm.real_scene_tree->node, pm.wa.x, pm.wa.y);
        wlr_scene_node_set_enabled(&pm.real_scene_tree->node, true);
        // Use the full maximized work area and let snapshot fill any smaller fallback buffer on timeout.
        const DiffusionRect max_rect{
            static_cast<double>(pm.wa.x),
            static_cast<double>(pm.wa.y),
            static_cast<double>(pm.wa.width),
            static_cast<double>(pm.wa.height)
        };
        if (const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG"); log_env && std::strcmp(log_env, "1") == 0) {
            log::info("[Diffusion] Pending max triggered win={} timeout={} cur={}x{} buf={}x{} target={}x{} rect=({:.0f},{:.0f} {:.0f}x{:.0f})",
                      window_id, force_timeout ? 1 : 0, w, h, buf_w, buf_h, pm.client_wa.width, pm.client_wa.height,
                      max_rect.x, max_rect.y, max_rect.w, max_rect.h);
        }
        if (!start_diffusion_open_animation(
                window_id, pm.real_scene_tree, pm.out, max_rect, DiffusionPadding{}, geom_x, geom_y, pm.is_xwayland, true)) {
            wlr_scene_node_set_enabled(&pm.real_scene_tree->node, true);
        }
    }

[[nodiscard]] std::pair<double, double> WlrootsBackend::compute_output_logo_anchor(struct wlr_output* out) const noexcept {
        if (!out) return {0.0, 16.0};
        const OutputGeometry out_geom = get_output_geometry(out);
        const WorkArea wa = out_geom.work_area();
        const double top_inset = (wa.y > out_geom.global_y)
            ? static_cast<double>(wa.y - out_geom.global_y)
            : 32.0;
        const double logo_x = static_cast<double>(out_geom.global_x) + static_cast<double>(out_geom.width) * 0.5;
        const double logo_y = static_cast<double>(out_geom.global_y) + top_inset * 0.5;
        return {logo_x, logo_y};
    }

void WlrootsBackend::collect_diffusion_scene_drawables(
        struct wlr_scene_tree* tree,
        int32_t offset_x,
        int32_t offset_y,
        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>>& out_items,
        bool ignore_root_enabled,
        bool include_unmapped_surfaces) {
        if (!tree || (!ignore_root_enabled && !include_unmapped_surfaces && !tree->node.enabled)) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            const int32_t nx = offset_x + node->x;
            const int32_t ny = offset_y + node->y;
            if (node->type == WLR_SCENE_NODE_TREE) {
                if (!node->enabled && !include_unmapped_surfaces) continue;
                collect_diffusion_scene_drawables(
                    wlr_scene_tree_from_node(node), nx, ny, out_items, false, include_unmapped_surfaces);
            } else if (node->type == WLR_SCENE_NODE_RECT) {
                if (!node->enabled) continue;
                out_items.emplace_back(true, wlr_scene_rect_from_node(node), nullptr, nx, ny);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                auto* sb = wlr_scene_buffer_from_node(node);
                if (!sb) continue;
                if (!node->enabled) {
                    if (!include_unmapped_surfaces) continue;
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(sb);
                    if (!ssurf || !ssurf->surface || !ssurf->surface->buffer) continue;
                }
                out_items.emplace_back(false, nullptr, sb, nx, ny);
            }
        }
    }

void WlrootsBackend::get_scene_tree_max_buffer_size(
        struct wlr_scene_tree* tree,
        int32_t& out_w,
        int32_t& out_h) noexcept {
        if (!tree) return;
        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>> drawables;
        collect_diffusion_scene_drawables(tree, 0, 0, drawables, true);
        int64_t best_area = 0;
        for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
            (void)rect_node; (void)nx; (void)ny;
            if (is_rect || !buf_node) continue;
            struct wlr_buffer* src_buf = buf_node->buffer;
            int32_t dw = buf_node->dst_width;
            int32_t dh = buf_node->dst_height;
            if (!src_buf) {
                struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                    src_buf = &ssurf->surface->buffer->base;
                    if (dw <= 0) dw = ssurf->surface->current.width;
                    if (dh <= 0) dh = ssurf->surface->current.height;
                }
            }
            if (!src_buf) continue;
            if (dw <= 0) dw = src_buf->width;
            if (dh <= 0) dh = src_buf->height;
            const int64_t area = static_cast<int64_t>(dw) * static_cast<int64_t>(dh);
            if (area > best_area) {
                best_area = area;
                out_w = dw;
                out_h = dh;
            }
        }
    }

struct wlr_buffer* WlrootsBackend::capture_window_diffusion_snapshot(
        struct wlr_scene_tree* real_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        int32_t geom_x,
        int32_t geom_y,
        double output_scale,
        bool log_debug,
        bool fill_if_smaller,
        double& out_snap_scale,
        int32_t& out_px_w,
        int32_t& out_px_h,
        bool include_unmapped_surfaces,
        bool ignore_root_enabled) noexcept {
        out_snap_scale = 1.0;
        out_px_w = 0;
        out_px_h = 0;
        if (!real_tree || !m_wlr_renderer || !m_wlr_allocator) return nullptr;
        const double snap_w = win_rect.w + pad.left + pad.right;
        const double snap_h = win_rect.h + pad.top + pad.bottom;
        if (snap_w <= 0.0 || snap_h <= 0.0) return nullptr;

        double snap_scale = std::max(1.0, output_scale);
        constexpr double kMaxSnapDim = 4096.0;
        if (snap_w * snap_scale > kMaxSnapDim) snap_scale = kMaxSnapDim / snap_w;
        if (snap_h * snap_scale > kMaxSnapDim) snap_scale = kMaxSnapDim / snap_h;
        snap_scale = std::max(0.25, snap_scale);

        const int32_t px_w = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(snap_w * snap_scale)));
        const int32_t px_h = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(snap_h * snap_scale)));

        const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
            m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
        if (!rfmts) return nullptr;
        const struct wlr_drm_format* fmt = nullptr;
        for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888}) {
            fmt = wlr_drm_format_set_get(rfmts, candidate);
            if (fmt) break;
        }
        if (!fmt) {
            log::warn("[Diffusion] Renderer lacks ARGB8888/ABGR8888 alpha format; falling back to standard open");
            return nullptr;
        }

        struct wlr_buffer* buf = wlr_allocator_create_buffer(m_wlr_allocator, px_w, px_h, fmt);
        if (!buf) {
            log::warn("[Diffusion] Failed to allocate {}x{} snapshot buffer", px_w, px_h);
            return nullptr;
        }

        struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_wlr_renderer, buf, nullptr);
        if (!pass) {
            safe_wlr_buffer_drop(buf);
            return nullptr;
        }

        struct wlr_render_rect_options clear_opts{};
        clear_opts.box = {0, 0, px_w, px_h};
        clear_opts.color = {0.0f, 0.0f, 0.0f, 0.0f};
        clear_opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
        wlr_render_pass_add_rect(pass, &clear_opts);

        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>> drawables;
        collect_diffusion_scene_drawables(real_tree, 0, 0, drawables, ignore_root_enabled, include_unmapped_surfaces);

        struct wlr_scene_buffer* fill_target_buf = nullptr;
        if (fill_if_smaller) {
            int64_t best_area = 0;
            int32_t best_dw = 0, best_dh = 0;
            for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
                (void)rect_node; (void)nx; (void)ny;
                if (is_rect || !buf_node) continue;
                struct wlr_buffer* src_buf = buf_node->buffer;
                int32_t dw = buf_node->dst_width;
                int32_t dh = buf_node->dst_height;
                if (!src_buf) {
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                    if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                        src_buf = &ssurf->surface->buffer->base;
                        if (dw <= 0) dw = ssurf->surface->current.width;
                        if (dh <= 0) dh = ssurf->surface->current.height;
                    }
                }
                if (!src_buf) continue;
                if (dw <= 0) dw = src_buf->width;
                if (dh <= 0) dh = src_buf->height;
                const int64_t area = static_cast<int64_t>(dw) * static_cast<int64_t>(dh);
                if (area > best_area) {
                    best_area = area;
                    best_dw = dw;
                    best_dh = dh;
                    fill_target_buf = buf_node;
                }
            }
            if (fill_target_buf && best_dw > 0 && best_dh > 0 &&
                static_cast<int32_t>(std::lround(best_dw * snap_scale)) >= px_w - 2 &&
                static_cast<int32_t>(std::lround(best_dh * snap_scale)) >= px_h - 2) {
                fill_target_buf = nullptr;
            }
        }

        const double origin_x = static_cast<double>(geom_x) - pad.left;
        const double origin_y = static_cast<double>(geom_y) - pad.top;
        std::vector<struct wlr_texture*> textures;
        textures.reserve(drawables.size());
        if (log_debug) {
            log::info("[DiffusionSnap] snap={}x{} scale={:.2f} origin=({:.0f},{:.0f}) drawables={}",
                      px_w, px_h, snap_scale, origin_x, origin_y, drawables.size());
        }

        for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
            if (is_rect && rect_node) {
                const int dx0 = static_cast<int>(std::lround((static_cast<double>(nx) - origin_x) * snap_scale));
                const int dy0 = static_cast<int>(std::lround((static_cast<double>(ny) - origin_y) * snap_scale));
                const int dx1 = static_cast<int>(std::lround((static_cast<double>(nx + rect_node->width) - origin_x) * snap_scale));
                const int dy1 = static_cast<int>(std::lround((static_cast<double>(ny + rect_node->height) - origin_y) * snap_scale));
                if (dx1 <= dx0 || dy1 <= dy0) continue;
                struct wlr_render_rect_options ro{};
                ro.box = {dx0, dy0, dx1 - dx0, dy1 - dy0};
                ro.color = {rect_node->color[0], rect_node->color[1], rect_node->color[2], rect_node->color[3]};
                ro.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                wlr_render_pass_add_rect(pass, &ro);
            } else if (!is_rect && buf_node) {
                struct wlr_buffer* src_buf = buf_node->buffer;
                int32_t dw = buf_node->dst_width;
                int32_t dh = buf_node->dst_height;
                if (!src_buf) {
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                    if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                        src_buf = &ssurf->surface->buffer->base;
                        if (dw <= 0) dw = ssurf->surface->current.width;
                        if (dh <= 0) dh = ssurf->surface->current.height;
                    }
                }
                if (!src_buf) {
                    if (log_debug) log::warn("[DiffusionSnap] skipped null buffer at ({},{})", nx, ny);
                    continue;
                }
                if (dw <= 0) dw = src_buf->width;
                if (dh <= 0) dh = src_buf->height;
                if (dw <= 0 || dh <= 0) continue;
                struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, src_buf);
                if (!tex) {
                    if (log_debug) log::warn("[DiffusionSnap] wlr_texture_from_buffer FAILED at ({},{}) {}x{}", nx, ny, dw, dh);
                    continue;
                }
                int dx0 = static_cast<int>(std::lround((static_cast<double>(nx) - origin_x) * snap_scale));
                int dy0 = static_cast<int>(std::lround((static_cast<double>(ny) - origin_y) * snap_scale));
                int dx1 = static_cast<int>(std::lround((static_cast<double>(nx + dw) - origin_x) * snap_scale));
                int dy1 = static_cast<int>(std::lround((static_cast<double>(ny + dh) - origin_y) * snap_scale));
                if (fill_target_buf && buf_node == fill_target_buf && (dx1 - dx0 < px_w - 2 || dy1 - dy0 < px_h - 2)) {
                    log::info("[Diffusion] Scaled smaller maximized snapshot buffer {}x{} -> {}x{} (no transparent gap)",
                              dx1 - dx0, dy1 - dy0, px_w, px_h);
                    dx0 = 0;
                    dy0 = 0;
                    dx1 = px_w;
                    dy1 = px_h;
                }
                if (log_debug) {
                    log::info("[DiffusionSnap] buf ({},{}) {}x{} bw={} bh={} -> dst=({},{}) {}x{} op={:.2f} src=({:.1f},{:.1f},{:.1f},{:.1f}) had_sb_buf={}",
                              nx, ny, dw, dh, src_buf->width, src_buf->height,
                              dx0, dy0, dx1 - dx0, dy1 - dy0, buf_node->opacity,
                              buf_node->src_box.x, buf_node->src_box.y, buf_node->src_box.width, buf_node->src_box.height,
                              buf_node->buffer != nullptr ? 1 : 0);
                }
                if (dx1 <= dx0 || dy1 <= dy0) {
                    wlr_texture_destroy(tex);
                    continue;
                }
                struct wlr_render_texture_options to{};
                to.texture = tex;
                to.src_box = buf_node->src_box;
                to.dst_box = {dx0, dy0, dx1 - dx0, dy1 - dy0};
                to.transform = buf_node->transform;
                to.alpha = (buf_node->opacity < 0.999f) ? &buf_node->opacity : nullptr;
                to.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                to.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                wlr_render_pass_add_texture(pass, &to);
                textures.push_back(tex);
            }
        }

        const bool submitted = wlr_render_pass_submit(pass);
        for (auto* t : textures) {
            if (t) wlr_texture_destroy(t);
        }
        if (!submitted) {
            safe_wlr_buffer_drop(buf);
            log::warn("[Diffusion] Offscreen snapshot render pass failed");
            return nullptr;
        }
        if (include_unmapped_surfaces && textures.empty()) {
            safe_wlr_buffer_drop(buf);
            if (log_debug) {
                log::info("[DiffusionSnap] skipping empty unmapped snapshot (no surface textures)");
            }
            return nullptr;
        }
        out_snap_scale = snap_scale;
        out_px_w = px_w;
        out_px_h = px_h;
        return buf;
    }

bool WlrootsBackend::init_strip_fallback_nodes(DiffusionAnimState& st) noexcept {
        if (!st.diffusion_tree || !st.snapshot_buf) return false;
        if (!st.strips.empty()) return true;
        st.strips.reserve(st.strip_count);
        for (size_t i = 0; i < st.strip_count; ++i) {
            struct wlr_scene_buffer* sb = wlr_scene_buffer_create(st.diffusion_tree, st.snapshot_buf);
            if (!sb) {
                for (auto* created : st.strips) {
                    if (created) wlr_scene_buffer_set_buffer(created, nullptr);
                }
                st.strips.clear();
                return false;
            }
            wlr_scene_node_set_enabled(&sb->node, false);
            st.strips.push_back(sb);
        }
        return true;
    }

void WlrootsBackend::release_gl_warp_resources(DiffusionAnimState& st) noexcept {
        if (st.warp_scene_buf) {
            wlr_scene_buffer_set_buffer(st.warp_scene_buf, nullptr);
            wlr_scene_node_destroy(&st.warp_scene_buf->node);
            st.warp_scene_buf = nullptr;
        }
        for (auto*& wb : st.warp_buffers) {
            if (wb) {
                safe_wlr_buffer_drop(wb);
                wb = nullptr;
            }
        }
        if (st.snapshot_tex) {
            wlr_texture_destroy(st.snapshot_tex);
            st.snapshot_tex = nullptr;
        }
        st.use_gl_warp = false;
    }

[[nodiscard]] size_t WlrootsBackend::active_warp_diffusion_count() const noexcept {
        size_t n = 0;
        for (const auto& [id, st] : m_active_diffusions) {
            (void)id;
            if (st && !st->is_fade) ++n;
        }
        return n;
    }

bool WlrootsBackend::init_fade_node(DiffusionAnimState& st) noexcept {
        if (!st.diffusion_tree || !st.snapshot_buf) return false;
        struct wlr_scene_buffer* sb = wlr_scene_buffer_create(st.diffusion_tree, st.snapshot_buf);
        if (!sb) return false;
        const int32_t dst_w = std::max<int32_t>(
            1, static_cast<int32_t>(std::lround(st.win_rect.w + st.pad.left + st.pad.right)));
        const int32_t dst_h = std::max<int32_t>(
            1, static_cast<int32_t>(std::lround(st.win_rect.h + st.pad.top + st.pad.bottom)));
        wlr_scene_buffer_set_dest_size(sb, dst_w, dst_h);
        wlr_scene_buffer_set_filter_mode(sb, WLR_SCALE_FILTER_BILINEAR);
        wlr_scene_node_set_position(
            &sb->node,
            static_cast<int32_t>(std::lround(st.win_rect.x - st.pad.left)),
            static_cast<int32_t>(std::lround(st.win_rect.y - st.pad.top)));
        st.fade_scene_buf = sb;
        st.is_fade = true;
        return true;
    }

void WlrootsBackend::apply_diffusion_frame_to_nodes(DiffusionAnimState& st, double t, double elapsed_ms) noexcept {
        st.last_t = std::clamp(t, 0.0, 1.0);
        if (st.is_fade) {
            if (st.fade_scene_buf) {
                const float op = static_cast<float>(st.last_t);
                wlr_scene_buffer_set_opacity(st.fade_scene_buf, op);
                wlr_scene_node_set_enabled(&st.fade_scene_buf->node, op > 0.005f);
            }
            ++st.frame_count;
            if (st.log_ticks) {
                log::info("[DiffusionTick] mode=fade win={} elapsed_ms={:.2f} t={:.4f}",
                          st.window_id, elapsed_ms, st.last_t);
            }
            return;
        }
        if (st.use_gl_warp) {
            const DiffusionMeshParams mp = compute_diffusion_mesh(
                st.win_rect, st.pad, st.canvas_rect, st.logo_x, st.logo_y, t, st.mesh_rows,
                st.neck_half_w, st.output_w);
            if (!mp.visible) {
                if (st.warp_scene_buf) {
                    wlr_scene_node_set_enabled(&st.warp_scene_buf->node, false);
                }
                if (st.log_ticks) {
                    log::info("[DiffusionTick] mode=gl_warp win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} visible=0",
                              st.window_id, elapsed_ms, t, mp.padded_top, mp.padded_bottom);
                }
                return;
            }
            struct wlr_buffer* free_buf = nullptr;
            size_t chosen = st.warp_buf_idx;
            for (size_t attempt = 0; attempt < st.warp_buffers.size(); ++attempt) {
                const size_t idx = (st.warp_buf_idx + 1 + attempt) % st.warp_buffers.size();
                if (st.warp_buffers[idx] && st.warp_buffers[idx]->n_locks == 0) {
                    free_buf = st.warp_buffers[idx];
                    chosen = idx;
                    break;
                }
            }
            if (!free_buf) {
                // All swapchain buffers are locked by the scene/GPU; skip this frame safely.
                return;
            }
            const int64_t t0_us = monotonic_us_now();
            const bool ok = m_diffusion_gl_warp.render(
                m_wlr_renderer, st.snapshot_tex, free_buf, mp, st.snap_scale);
            const int64_t dt_us = std::max<int64_t>(0, monotonic_us_now() - t0_us);
            if (ok) {
                st.warp_buf_idx = chosen;
                ++st.frame_count;
                st.warp_us_sum += dt_us;
                st.warp_us_max = std::max(st.warp_us_max, dt_us);
                wlr_scene_buffer_set_buffer(st.warp_scene_buf, free_buf);
                wlr_scene_buffer_set_dest_size(
                    st.warp_scene_buf,
                    std::max<int32_t>(1, static_cast<int32_t>(std::lround(st.canvas_rect.w))),
                    std::max<int32_t>(1, static_cast<int32_t>(std::lround(st.canvas_rect.h))));
                wlr_scene_buffer_set_filter_mode(st.warp_scene_buf, WLR_SCALE_FILTER_BILINEAR);
                wlr_scene_node_set_position(
                    &st.warp_scene_buf->node,
                    static_cast<int32_t>(std::lround(st.canvas_rect.x)),
                    static_cast<int32_t>(std::lround(st.canvas_rect.y)));
                wlr_scene_node_set_enabled(&st.warp_scene_buf->node, true);
                if (st.log_ticks) {
                    log::info("[DiffusionTick] mode=gl_warp win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} warp_us={}",
                              st.window_id, elapsed_ms, t, mp.padded_top, mp.padded_bottom, dt_us);
                }
                return;
            }
            log::warn("[Diffusion] GLES2 warp render failed; falling back to strip path for win={}", st.window_id);
            release_gl_warp_resources(st);
            if (!init_strip_fallback_nodes(st)) {
                return;
            }
        }

        const DiffusionFrame f = compute_diffusion_frame(
            st.win_rect, st.pad, st.logo_x, st.logo_y, t, st.strip_count,
            st.neck_half_w, st.output_w);
        const size_t count = std::min(st.strips.size(), f.strips.size());
        for (size_t i = 0; i < count; ++i) {
            struct wlr_scene_buffer* sb = st.strips[i];
            if (!sb) continue;
            const DiffusionStrip& gs = f.strips[i];
            if (!gs.enabled || gs.dst_h <= 0 || gs.dst_w <= 0) {
                wlr_scene_node_set_enabled(&sb->node, false);
                continue;
            }
            const double sx = std::clamp(gs.src_x * st.snap_scale, 0.0, static_cast<double>(st.snap_px_w));
            const double sy = std::clamp(gs.src_y * st.snap_scale, 0.0, static_cast<double>(st.snap_px_h));
            const double sw = std::clamp(gs.src_w * st.snap_scale, 1.0, static_cast<double>(st.snap_px_w) - sx);
            const double sh = std::clamp(gs.src_h * st.snap_scale, 1.0, static_cast<double>(st.snap_px_h) - sy);
            struct wlr_fbox sbox{sx, sy, sw, sh};
            wlr_scene_buffer_set_source_box(sb, &sbox);
            wlr_scene_buffer_set_dest_size(sb, gs.dst_w, gs.dst_h);
            wlr_scene_buffer_set_filter_mode(sb, WLR_SCALE_FILTER_BILINEAR);
            wlr_scene_node_set_position(&sb->node, gs.dst_x, gs.dst_y);
            wlr_scene_node_set_enabled(&sb->node, true);
        }
        ++st.frame_count;
        if (st.log_ticks) {
            log::info("[DiffusionTick] mode=strips win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} visible={}/{}",
                      st.window_id, elapsed_ms, f.t, f.win_top, f.win_bottom, f.visible_strip_count, count);
        }
    }

void WlrootsBackend::count_scene_nodes_and_buffers(
        struct wlr_scene_tree* tree,
        size_t& out_nodes,
        size_t& out_buffers) noexcept {
        if (!tree) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            ++out_nodes;
            if (node->type == WLR_SCENE_NODE_TREE) {
                count_scene_nodes_and_buffers(wlr_scene_tree_from_node(node), out_nodes, out_buffers);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                ++out_buffers;
            }
        }
    }

void WlrootsBackend::cleanup_diffusion_state(uint64_t window_id, bool restore_real) noexcept {
        if (auto pmit = m_pending_max_diffusions.find(window_id); pmit != m_pending_max_diffusions.end()) {
            struct wlr_scene_tree* real_tree = pmit->second.real_scene_tree;
            const bool is_xw = pmit->second.is_xwayland;
            m_pending_max_diffusions.erase(pmit);
            if (restore_real && real_tree) {
                bool safe_enable = false;
                if (is_xw) {
                    for (const auto& xw : m_xwayland_surfaces) {
                        if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                            !xw->is_closing && xw->state_machine.state() != WindowState::Minimized &&
                            xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                            xw->scene_tree == real_tree) {
                            safe_enable = true;
                            break;
                        }
                    }
                } else {
                    for (const auto& w : m_toplevels) {
                        if (w && reinterpret_cast<uint64_t>(w.get()) == window_id &&
                            !w->is_closing && w->state_machine.state() != WindowState::Minimized &&
                            w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                            w->toplevel->base->surface->mapped &&
                            w->scene_tree == real_tree) {
                            safe_enable = true;
                            break;
                        }
                    }
                }
                if (safe_enable) {
                    wlr_scene_node_set_enabled(&real_tree->node, true);
                }
            }
        }

        auto it = m_active_diffusions.find(window_id);
        if (it == m_active_diffusions.end()) return;
        std::unique_ptr<DiffusionAnimState> st = std::move(it->second);
        m_active_diffusions.erase(it);
        if (!st || st->cleaned_up) return;
        st->cleaned_up = true;

        const bool was_gl_warp = st->use_gl_warp;
        const uint64_t fcount = st->frame_count;
        const int64_t avg_us = (fcount > 0) ? (st->warp_us_sum / static_cast<int64_t>(fcount)) : 0;
        const int64_t max_us = st->warp_us_max;

        release_gl_warp_resources(*st);
        if (st->fade_scene_buf) {
            wlr_scene_buffer_set_buffer(st->fade_scene_buf, nullptr);
            st->fade_scene_buf = nullptr;
        }
        for (auto* sb : st->strips) {
            if (sb) {
                wlr_scene_buffer_set_buffer(sb, nullptr);
            }
        }
        st->strips.clear();
        if (st->diffusion_tree) {
            wlr_scene_node_destroy(&st->diffusion_tree->node);
            st->diffusion_tree = nullptr;
        }
        if (st->snapshot_buf) {
            safe_wlr_buffer_drop(st->snapshot_buf);
            st->snapshot_buf = nullptr;
        }

        if (st->log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=after mode={} win={} restore={} frames={} warp_us_avg={} warp_us_max={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      was_gl_warp ? "gl_warp" : "strips", window_id, restore_real ? 1 : 0,
                      fcount, avg_us, max_us, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        if (!restore_real || !st->real_scene_tree) return;
        bool safe_to_enable = false;
        if (st->is_xwayland) {
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                    !xw->is_closing &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                    xw->scene_tree == st->real_scene_tree) {
                    safe_to_enable = true;
                    break;
                }
            }
        } else {
            for (const auto& w : m_toplevels) {
                if (w && reinterpret_cast<uint64_t>(w.get()) == window_id &&
                    !w->is_closing &&
                    w->state_machine.state() != WindowState::Minimized &&
                    w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                    w->toplevel->base->surface->mapped &&
                    w->scene_tree == st->real_scene_tree) {
                    safe_to_enable = true;
                    break;
                }
            }
        }
        if (safe_to_enable) {
            wlr_scene_node_set_enabled(&st->real_scene_tree->node, true);
        }
    }

void WlrootsBackend::cancel_all_diffusion_animations() noexcept {
        if (m_pending_max_diffusion_timer) {
            wl_event_source_remove(m_pending_max_diffusion_timer);
            m_pending_max_diffusion_timer = nullptr;
        }
        m_pending_max_diffusions.clear();
        std::vector<uint64_t> ids;
        ids.reserve(m_active_diffusions.size());
        for (const auto& [id, st] : m_active_diffusions) {
            (void)st;
            ids.push_back(id);
        }
        for (uint64_t id : ids) {
            cleanup_diffusion_state(id, false);
        }
        for (auto& [id, ps] : m_pending_close_snapshots) {
            (void)id;
            if (ps.snapshot_buf) {
                safe_wlr_buffer_drop(ps.snapshot_buf);
                ps.snapshot_buf = nullptr;
            }
        }
        m_pending_close_snapshots.clear();
    }

uint64_t WlrootsBackend::make_close_diffusion_anim_id() noexcept {
        return 0x8000000000000000ULL | (m_next_close_diffusion_id++);
    }

void WlrootsBackend::prune_stale_pending_close_snapshots(int64_t now_ms) noexcept {
        for (auto it = m_pending_close_snapshots.begin(); it != m_pending_close_snapshots.end(); ) {
            if (now_ms - it->second.captured_ms > 5000) {
                if (it->second.snapshot_buf) safe_wlr_buffer_drop(it->second.snapshot_buf);
                it = m_pending_close_snapshots.erase(it);
            } else {
                ++it;
            }
        }
    }

void WlrootsBackend::discard_pending_close_snapshot(uint64_t window_id) noexcept {
        auto it = m_pending_close_snapshots.find(window_id);
        if (it == m_pending_close_snapshots.end()) return;
        if (it->second.snapshot_buf) {
            safe_wlr_buffer_drop(it->second.snapshot_buf);
        }
        m_pending_close_snapshots.erase(it);
    }

[[nodiscard]] bool WlrootsBackend::is_toplevel_eligible_for_close_diffusion(const ToplevelWrapper* wrapper) const noexcept {
        if (!wrapper || m_shutting_down || m_is_locked || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->scene_tree) {
            return false;
        }
        if (wrapper->is_fullscreen || wrapper->toplevel->parent != nullptr) return false;
        if (wrapper->state_machine.state() == WindowState::Minimized) return false;
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        if (std::string_view(app_id) == "tinexus-launcher" ||
            std::string_view(app_id) == "launcher" ||
            std::string_view(app_id) == tinexus::common::dbus::service::Launcher) {
            return false;
        }
        if (wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) return false;
        if (!wrapper->scene_tree->node.parent) return false;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (!wrapper->scene_tree->node.enabled && m_active_diffusions.find(anim_id) == m_active_diffusions.end()) {
            return false;
        }
        return true;
    }

[[nodiscard]] bool WlrootsBackend::is_xwayland_eligible_for_close_diffusion(const XwaylandWrapper* wrapper) const noexcept {
        if (!wrapper || m_shutting_down || m_is_locked || !wrapper->xsurface || !wrapper->scene_tree) {
            return false;
        }
        if (wrapper->is_fullscreen || wrapper->xsurface->parent != nullptr || wrapper->xsurface->override_redirect) {
            return false;
        }
        if (wrapper->state_machine.state() == WindowState::Minimized) return false;
        if (wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) return false;
        if (!wrapper->scene_tree->node.parent) return false;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (!wrapper->scene_tree->node.enabled && m_active_diffusions.find(anim_id) == m_active_diffusions.end()) {
            return false;
        }
        return true;
    }

bool WlrootsBackend::compute_toplevel_diffusion_geometry(
        ToplevelWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad,
        int32_t& out_geom_x,
        int32_t& out_geom_y) noexcept {
        out_ptr = nullptr;
        out_win_rect = {};
        out_pad = {};
        out_geom_x = 0;
        out_geom_y = 0;
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->scene_tree) return false;
        struct wlr_output* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out) out = get_output_for_toplevel(wrapper);
        if (!out) return false;
        const int32_t cw = wrapper->toplevel->base->current.geometry.width > 0
            ? wrapper->toplevel->base->current.geometry.width
            : wrapper->last_notified_w;
        const int32_t ch = wrapper->toplevel->base->current.geometry.height > 0
            ? wrapper->toplevel->base->current.geometry.height
            : wrapper->last_notified_h;
        if (wrapper->is_maximized) {
            const WorkArea wa = get_output_work_area(out);
            if (wa.width <= 0 || wa.height <= 0) return false;
            out_win_rect = {static_cast<double>(wa.x), static_cast<double>(wa.y),
                            static_cast<double>(wa.width), static_cast<double>(wa.height)};
            out_pad = {};
        } else {
            int32_t bw = cw > 0 ? cw : 0;
            int32_t bh = ch > 0 ? ch : 0;
            if (bw <= 0 || bh <= 0) {
                get_scene_tree_max_buffer_size(wrapper->scene_tree, bw, bh);
            }
            if (bw < 4 || bh < 4) return false;
            const int32_t total_w = bw + (wrapper->frame ? 2 : 0);
            const int32_t total_h = bh + (wrapper->frame ? 30 : 0);
            const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                     wrapper->frame->shadow_tree->node.enabled);
            out_pad = has_shadow
                ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowTop),
                               static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowBottom)}
                : DiffusionPadding{};
            if (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0) {
                out_geom_x = wrapper->toplevel->base->current.geometry.x;
                out_geom_y = wrapper->toplevel->base->current.geometry.y;
            }
            out_win_rect = {
                static_cast<double>(wrapper->scene_tree->node.x + out_geom_x),
                static_cast<double>(wrapper->scene_tree->node.y + out_geom_y),
                static_cast<double>(total_w),
                static_cast<double>(total_h)
            };
        }
        out_ptr = out;
        return true;
    }

bool WlrootsBackend::compute_xwayland_diffusion_geometry(
        XwaylandWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad) noexcept {
        out_ptr = nullptr;
        out_win_rect = {};
        out_pad = {};
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return false;
        struct wlr_output* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out) out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
        if (!out) return false;
        if (wrapper->is_maximized) {
            const WorkArea wa = get_output_work_area(out);
            if (wa.width <= 0 || wa.height <= 0) return false;
            out_win_rect = {static_cast<double>(wa.x), static_cast<double>(wa.y),
                            static_cast<double>(wa.width), static_cast<double>(wa.height)};
            out_pad = {};
        } else {
            int32_t bw = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : wrapper->last_notified_w;
            int32_t bh = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : wrapper->last_notified_h;
            if (bw <= 0 || bh <= 0) {
                get_scene_tree_max_buffer_size(wrapper->scene_tree, bw, bh);
            }
            if (bw < 4 || bh < 4) return false;
            const int32_t total_w = bw + (wrapper->frame ? 2 : 0);
            const int32_t total_h = bh + (wrapper->frame ? 30 : 0);
            const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                     wrapper->frame->shadow_tree->node.enabled);
            out_pad = has_shadow
                ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowTop),
                               static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowBottom)}
                : DiffusionPadding{};
            out_win_rect = {
                static_cast<double>(wrapper->scene_tree->node.x),
                static_cast<double>(wrapper->scene_tree->node.y),
                static_cast<double>(total_w),
                static_cast<double>(total_h)
            };
        }
        out_ptr = out;
        return true;
    }

void WlrootsBackend::cache_pending_close_snapshot_for_toplevel(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || !is_toplevel_eligible_for_close_diffusion(wrapper)) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (m_active_diffusions.find(anim_id) != m_active_diffusions.end()) return;
        const int64_t now_ms = monotonic_ms();
        prune_stale_pending_close_snapshots(now_ms);
        discard_pending_close_snapshot(anim_id);

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        m_pending_close_snapshots[anim_id] = PendingCloseSnapshot{
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, now_ms
        };
    }

void WlrootsBackend::cache_pending_close_snapshot_for_xwayland(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || !is_xwayland_eligible_for_close_diffusion(wrapper)) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (m_active_diffusions.find(anim_id) != m_active_diffusions.end()) return;
        const int64_t now_ms = monotonic_ms();
        prune_stale_pending_close_snapshots(now_ms);
        discard_pending_close_snapshot(anim_id);

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        m_pending_close_snapshots[anim_id] = PendingCloseSnapshot{
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, now_ms
        };
    }

bool WlrootsBackend::start_diffusion_close_from_snapshot(
        struct wlr_buffer* snapshot_buf,
        struct wlr_scene_tree* parent_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        double logo_x,
        double logo_y,
        double output_w,
        double snap_scale,
        int32_t px_w,
        int32_t px_h,
        bool is_xwayland,
        double start_t) noexcept {
        if (!snapshot_buf || !parent_tree || m_shutting_down) {
            if (snapshot_buf) safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }
        const double clamped_start_t = std::clamp(start_t, 0.0, 1.0);
        if (clamped_start_t <= 0.02) {
            safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        const uint64_t close_id = make_close_diffusion_anim_id();

        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=close_before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      close_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        // Keep detached close diffusion above all workspace and fullscreen windows,
        // while staying below m_scene_tree_top (TopBar and RestInTray in m_overlay_scene).
        struct wlr_scene_tree* close_parent = m_scene_tree_fullscreen
            ? m_scene_tree_fullscreen
            : (m_scene_tree_normal ? m_scene_tree_normal : parent_tree);
        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(close_parent);
        if (!diffusion_tree) {
            safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_raise_to_top(&diffusion_tree->node);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = close_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = logo_x;
        st->logo_y = logo_y;
        st->output_w = output_w;
        st->last_t = clamped_start_t;
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = nullptr; // Detached from closing window
        st->is_xwayland = is_xwayland;
        st->is_close = true;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        apply_diffusion_frame_to_nodes(*st, clamped_start_t, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started close diffusion mode={} reason={} win={} xw={} start_t={:.3f} active_warps={} logo=({:.1f},{:.1f}) win=({:.0f},{:.0f} {:.0f}x{:.0f}) out_w={:.0f}",
                      mode_str, reason_str, close_id, is_xwayland ? 1 : 0, clamped_start_t, active_warps,
                      logo_x, logo_y, win_rect.x, win_rect.y, win_rect.w, win_rect.h, output_w);
        }
        m_active_diffusions[close_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        const double base_duration_sec = use_fade
            ? kDiffusionFadeDurationSec
            : kDefaultDiffusionCloseDurationSec;
        const double duration_sec = base_duration_sec * clamped_start_t;
        AnimationManager::instance().start_animation({
            .window_id = close_id,
            .target_handle = nullptr,
            .type = WindowAnimationType::CloseDiffusion,
            .curve = use_fade ? AnimationCurve::EaseInCubic : AnimationCurve::Linear,
            .duration_sec = duration_sec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, close_id, clamped_start_t](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(close_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double progress = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = clamped_start_t * (1.0 - progress);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, close_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(close_id, false);
            },
            .on_cancel = [this, alive, close_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(close_id, false);
            }
        });
        return true;
    }

void WlrootsBackend::try_start_close_diffusion_for_toplevel(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->close_diffusion_triggered) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (!is_toplevel_eligible_for_close_diffusion(wrapper)) {
            discard_pending_close_snapshot(anim_id);
            return;
        }
        wrapper->close_diffusion_triggered = true;

        // 1. If closing mid-open-diffusion, seamlessly reverse from current t using the live snapshot.
        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && !git->second->is_close && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* parent_tree = gs.diffusion_tree ? gs.diffusion_tree->node.parent : wrapper->scene_tree->node.parent;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding pad = gs.pad;
            const double lx = gs.logo_x, ly = gs.logo_y, ow = gs.output_w, ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            discard_pending_close_snapshot(anim_id);
            (void)start_diffusion_close_from_snapshot(
                transferred_snap, parent_tree, wr, pad, lx, ly, ow, ss, pw, ph, false, st);
            return;
        }

        // 2. Reuse snapshot captured when close_toplevel_with_fade ran (if still fresh).
        if (auto pit = m_pending_close_snapshots.find(anim_id); pit != m_pending_close_snapshots.end()) {
            PendingCloseSnapshot ps = pit->second;
            m_pending_close_snapshots.erase(pit);
            if (monotonic_ms() - ps.captured_ms <= 5000 && ps.snapshot_buf) {
                (void)start_diffusion_close_from_snapshot(
                    ps.snapshot_buf, ps.parent_tree ? ps.parent_tree : wrapper->scene_tree->node.parent,
                    ps.win_rect, ps.pad, ps.logo_x, ps.logo_y, ps.output_w,
                    ps.snap_scale, ps.snap_px_w, ps.snap_px_h, false, 1.0);
                return;
            }
            if (ps.snapshot_buf) safe_wlr_buffer_drop(ps.snapshot_buf);
        }

        // 3. Self-close (CSD button, Ctrl+Q, exit, kill): snapshot current scene tree now.
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, true);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        (void)start_diffusion_close_from_snapshot(
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, 1.0);
    }

void WlrootsBackend::try_start_close_diffusion_for_xwayland(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->close_diffusion_triggered) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (!is_xwayland_eligible_for_close_diffusion(wrapper)) {
            discard_pending_close_snapshot(anim_id);
            return;
        }
        wrapper->close_diffusion_triggered = true;

        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && !git->second->is_close && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* parent_tree = gs.diffusion_tree ? gs.diffusion_tree->node.parent : wrapper->scene_tree->node.parent;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding pad = gs.pad;
            const double lx = gs.logo_x, ly = gs.logo_y, ow = gs.output_w, ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            discard_pending_close_snapshot(anim_id);
            (void)start_diffusion_close_from_snapshot(
                transferred_snap, parent_tree, wr, pad, lx, ly, ow, ss, pw, ph, true, st);
            return;
        }

        if (auto pit = m_pending_close_snapshots.find(anim_id); pit != m_pending_close_snapshots.end()) {
            PendingCloseSnapshot ps = pit->second;
            m_pending_close_snapshots.erase(pit);
            if (monotonic_ms() - ps.captured_ms <= 5000 && ps.snapshot_buf) {
                (void)start_diffusion_close_from_snapshot(
                    ps.snapshot_buf, ps.parent_tree ? ps.parent_tree : wrapper->scene_tree->node.parent,
                    ps.win_rect, ps.pad, ps.logo_x, ps.logo_y, ps.output_w,
                    ps.snap_scale, ps.snap_px_w, ps.snap_px_h, true, 1.0);
                return;
            }
            if (ps.snapshot_buf) safe_wlr_buffer_drop(ps.snapshot_buf);
        }

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, true);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        (void)start_diffusion_close_from_snapshot(
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, 1.0);
    }

void WlrootsBackend::resolve_minimize_tray_anchor(
        const std::string& app_id,
        struct wlr_output* out,
        double& out_x,
        double& out_y,
        double& out_neck_half_w) const noexcept {
        const OutputGeometry out_geom = get_output_geometry(out);
        constexpr double kDefaultChipH = 37.44; // clamp(48 * 0.78, 34, 50)
        constexpr double kDefaultSlotW = kDefaultChipH + 4.0;
        constexpr double kDefaultGap = 8.0;
        constexpr double kBotMargin = 14.0;
        double chip_h = kDefaultChipH;
        double slot_w = kDefaultSlotW;

        auto ascii_lower = [](std::string s) {
            for (char& c : s) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            return s;
        };
        const std::string canon = get_canonical_app_id(app_id);
        const std::string want_lower = ascii_lower(canon.empty() ? app_id : canon);

        auto on_output = [&](const DockIconTarget& t) {
            if (t.w <= 0 || t.h <= 0) return false;
            const int32_t cx = t.x + t.w / 2;
            const int32_t cy = t.y + t.h / 2;
            return cx >= out_geom.global_x - 64 && cx <= out_geom.global_x + out_geom.width + 64 &&
                   cy >= out_geom.global_y && cy <= out_geom.global_y + out_geom.height + 64;
        };

        auto match_it = m_dock_icons.find(app_id);
        if (match_it == m_dock_icons.end() && !canon.empty()) {
            match_it = m_dock_icons.find(canon);
        }
        if (match_it == m_dock_icons.end() && !want_lower.empty()) {
            for (auto it = m_dock_icons.begin(); it != m_dock_icons.end(); ++it) {
                if (ascii_lower(get_canonical_app_id(it->first)) == want_lower ||
                    ascii_lower(it->first) == want_lower) {
                    match_it = it;
                    break;
                }
            }
        }

        if (match_it != m_dock_icons.end() && on_output(match_it->second)) {
            const auto& t = match_it->second;
            const double tray_h = static_cast<double>(t.h) + 14.0;
            out_x = static_cast<double>(t.x) + static_cast<double>(t.w) * 0.5;
            out_y = static_cast<double>(out_geom.global_y + out_geom.height) - kBotMargin - tray_h * 0.5;
            out_neck_half_w = std::clamp(static_cast<double>(t.w) * 0.35, 12.0, kDefaultDiffusionNeckHalfWidth);
            return;
        }

        // Fallback prediction for a newly minimized app not yet echoed back by tinexus-dock.
        std::unordered_set<int32_t> unique_xs;
        for (const auto& [k, t] : m_dock_icons) {
            (void)k;
            if (!on_output(t)) continue;
            unique_xs.insert(t.x + t.w / 2);
            chip_h = static_cast<double>(t.h);
            slot_w = static_cast<double>(t.w);
        }
        const size_t existing_count = unique_xs.size();
        const double tray_h = chip_h + 14.0;
        const double center_x = static_cast<double>(out_geom.global_x) + static_cast<double>(out_geom.width) * 0.5;
        if (existing_count == 0) {
            out_x = center_x;
        } else {
            const double new_row_w = static_cast<double>(existing_count + 1) * slot_w +
                                     static_cast<double>(existing_count) * kDefaultGap;
            out_x = center_x + new_row_w * 0.5 - slot_w * 0.5;
        }
        out_y = static_cast<double>(out_geom.global_y + out_geom.height) - kBotMargin - tray_h * 0.5;
        out_neck_half_w = std::clamp(slot_w * 0.35, 12.0, kDefaultDiffusionNeckHalfWidth);
    }

bool WlrootsBackend::start_diffusion_tray_from_snapshot(
        uint64_t anim_id,
        struct wlr_buffer* snapshot_buf,
        struct wlr_scene_tree* real_scene_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        double anchor_x,
        double anchor_y,
        double neck_half_w,
        double output_w,
        double snap_scale,
        int32_t px_w,
        int32_t px_h,
        bool is_xwayland,
        bool is_minimize,
        double start_t) noexcept {
        if (!snapshot_buf || !real_scene_tree || !real_scene_tree->node.parent || m_shutting_down) {
            if (snapshot_buf) safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }
        const double clamped_start_t = std::clamp(start_t, 0.0, 1.0);
        const double target_t = is_minimize ? 0.0 : 1.0;
        const double dist_t = std::abs(clamped_start_t - target_t);
        if (dist_t <= 0.02) {
            safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);

        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase={}_before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      is_minimize ? "min" : "restore", anim_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        // Parent tray diffusion in screen-space m_scene_tree_fullscreen (below m_overlay_scene
        // TopBar/RestInTray) so it stays pinned above sliding workspaces and elevated windows.
        struct wlr_scene_tree* diffusion_parent = m_scene_tree_fullscreen
            ? m_scene_tree_fullscreen
            : (m_scene_tree_normal ? m_scene_tree_normal : real_scene_tree->node.parent);
        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(diffusion_parent);
        if (!diffusion_tree) {
            safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_raise_to_top(&diffusion_tree->node);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = anim_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = anchor_x;
        st->logo_y = anchor_y;
        st->neck_half_w = neck_half_w;
        st->output_w = output_w;
        st->last_t = clamped_start_t;
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = real_scene_tree;
        st->is_xwayland = is_xwayland;
        st->is_close = is_minimize;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        apply_diffusion_frame_to_nodes(*st, clamped_start_t, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started {} diffusion mode={} reason={} win={} xw={} start_t={:.3f} active_warps={} anchor=({:.1f},{:.1f}) neck={:.1f} win=({:.0f},{:.0f} {:.0f}x{:.0f}) out_w={:.0f}",
                      is_minimize ? "minimize" : "restore",
                      mode_str, reason_str, anim_id, is_xwayland ? 1 : 0, clamped_start_t, active_warps,
                      anchor_x, anchor_y, neck_half_w, win_rect.x, win_rect.y, win_rect.w, win_rect.h, output_w);
        }
        m_active_diffusions[anim_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        const double base_duration_sec = use_fade
            ? kDiffusionFadeDurationSec
            : kDefaultDiffusionDurationSec;
        const double duration_sec = base_duration_sec * dist_t;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = nullptr,
            .type = is_minimize ? WindowAnimationType::MinimizeDiffusion : WindowAnimationType::RestoreDiffusion,
            .curve = use_fade ? (is_minimize ? AnimationCurve::EaseInCubic : AnimationCurve::EaseOutCubic) : AnimationCurve::Linear,
            .duration_sec = duration_sec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, anim_id, clamped_start_t, target_t](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(anim_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double progress = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = diffusion_lerp(clamped_start_t, target_t, progress);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, anim_id, is_minimize](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, !is_minimize);
            },
            .on_cancel = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, false);
            }
        });
        return true;
    }

bool WlrootsBackend::try_start_tray_diffusion_for_toplevel(ToplevelWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept {
        if (!wrapper || !wrapper->scene_tree || !wrapper->toplevel || m_shutting_down || m_is_locked) return false;
        const std::string_view raw_app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        if (wrapper->is_fullscreen || wrapper->is_closing ||
            raw_app_id == "tinexus-launcher" ||
            raw_app_id == "launcher" ||
            raw_app_id == tinexus::common::dbus::service::Launcher) {
            return false;
        }
        if (is_minimize && wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
            return false;
        }

        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return false;
        win_rect.x = static_cast<double>(target_x);
        win_rect.y = static_cast<double>(target_y);

        double anchor_x = 0.0, anchor_y = 0.0, neck_hw = kDefaultDiffusionNeckHalfWidth;
        resolve_minimize_tray_anchor(app_id, out, anchor_x, anchor_y, neck_hw);
        const OutputGeometry out_geom = get_output_geometry(out);

        // If already in an opposite diffusion animation, seamlessly reverse using its live snapshot.
        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* real_tree = gs.real_scene_tree ? gs.real_scene_tree : wrapper->scene_tree;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding p = gs.pad;
            const double ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            if (!is_minimize) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            }
            return start_diffusion_tray_from_snapshot(
                anim_id, transferred_snap, real_tree, wr, p, anchor_x, anchor_y, neck_hw,
                static_cast<double>(out_geom.width), ss, pw, ph, false, is_minimize, st);
        }

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, false, !is_minimize);
        if (!snap) return false;

        if (!is_minimize) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
            wrapper->opacity = 1.0;
        }
        return start_diffusion_tray_from_snapshot(
            anim_id, snap, wrapper->scene_tree, win_rect, pad, anchor_x, anchor_y, neck_hw,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, is_minimize,
            is_minimize ? 1.0 : 0.0);
    }

bool WlrootsBackend::try_start_tray_diffusion_for_xwayland(XwaylandWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept {
        if (!wrapper || !wrapper->scene_tree || !wrapper->xsurface || m_shutting_down || m_is_locked) return false;
        if (wrapper->is_fullscreen || wrapper->is_closing || wrapper->xsurface->override_redirect) return false;
        if (is_minimize && wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
            return false;
        }

        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return false;
        win_rect.x = static_cast<double>(target_x);
        win_rect.y = static_cast<double>(target_y);

        double anchor_x = 0.0, anchor_y = 0.0, neck_hw = kDefaultDiffusionNeckHalfWidth;
        resolve_minimize_tray_anchor(app_id, out, anchor_x, anchor_y, neck_hw);
        const OutputGeometry out_geom = get_output_geometry(out);

        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* real_tree = gs.real_scene_tree ? gs.real_scene_tree : wrapper->scene_tree;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding p = gs.pad;
            const double ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            if (!is_minimize) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            }
            return start_diffusion_tray_from_snapshot(
                anim_id, transferred_snap, real_tree, wr, p, anchor_x, anchor_y, neck_hw,
                static_cast<double>(out_geom.width), ss, pw, ph, true, is_minimize, st);
        }

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, false, !is_minimize);
        if (!snap) return false;

        if (!is_minimize) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
            wrapper->opacity = 1.0;
        }
        return start_diffusion_tray_from_snapshot(
            anim_id, snap, wrapper->scene_tree, win_rect, pad, anchor_x, anchor_y, neck_hw,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, is_minimize,
            is_minimize ? 1.0 : 0.0);
    }

bool WlrootsBackend::init_gl_warp_resources(DiffusionAnimState& st) noexcept {
        if (!m_wlr_renderer || !m_wlr_allocator || !wlr_renderer_is_gles2(m_wlr_renderer)) {
            return false;
        }
        if (!m_diffusion_gl_warp.init(m_wlr_renderer)) {
            return false;
        }
        const DiffusionRect canvas = compute_diffusion_canvas_bounds(
            st.win_rect, st.pad, st.logo_x, st.logo_y, st.neck_half_w);
        double warp_scale = std::max(1.0, st.snap_scale);
        constexpr double kMaxWarpDim = 4096.0;
        if (canvas.w * warp_scale > kMaxWarpDim) warp_scale = kMaxWarpDim / canvas.w;
        if (canvas.h * warp_scale > kMaxWarpDim) warp_scale = kMaxWarpDim / canvas.h;
        const int32_t wpx = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(canvas.w * warp_scale)));
        const int32_t hpx = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(canvas.h * warp_scale)));

        const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
            m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
        if (!rfmts) return false;
        const struct wlr_drm_format* fmt = nullptr;
        for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888}) {
            fmt = wlr_drm_format_set_get(rfmts, candidate);
            if (fmt) break;
        }
        if (!fmt) return false;

        struct wlr_texture* snap_tex = wlr_texture_from_buffer(m_wlr_renderer, st.snapshot_buf);
        if (!snap_tex || !wlr_texture_is_gles2(snap_tex)) {
            if (snap_tex) wlr_texture_destroy(snap_tex);
            return false;
        }
        st.snapshot_tex = snap_tex;

        for (auto*& wb : st.warp_buffers) {
            wb = wlr_allocator_create_buffer(m_wlr_allocator, wpx, hpx, fmt);
            if (!wb) {
                release_gl_warp_resources(st);
                return false;
            }
        }
        st.warp_scene_buf = wlr_scene_buffer_create(st.diffusion_tree, nullptr);
        if (!st.warp_scene_buf) {
            release_gl_warp_resources(st);
            return false;
        }
        wlr_scene_node_set_enabled(&st.warp_scene_buf->node, false);
        st.canvas_rect = canvas;
        st.warp_px_w = wpx;
        st.warp_px_h = hpx;
        st.use_gl_warp = true;
        return true;
    }

bool WlrootsBackend::start_diffusion_open_animation(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        int32_t geom_x,
        int32_t geom_y,
        bool is_xwayland,
        bool fill_if_smaller) noexcept {
        if (!real_scene_tree || !out || !real_scene_tree->node.parent) return false;
        cleanup_diffusion_state(anim_id, true);

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      anim_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        double snap_scale = 1.0;
        int32_t px_w = 0;
        int32_t px_h = 0;
        struct wlr_buffer* snapshot_buf = capture_window_diffusion_snapshot(
            real_scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, fill_if_smaller, snap_scale, px_w, px_h);
        if (!snapshot_buf) return false;

        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(real_scene_tree->node.parent);
        if (!diffusion_tree) {
            safe_wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_place_above(&diffusion_tree->node, &real_scene_tree->node);

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom_for_diffusion = get_output_geometry(out);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = anim_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = logo_x;
        st->logo_y = logo_y;
        st->output_w = static_cast<double>(out_geom_for_diffusion.width);
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = real_scene_tree;
        st->is_xwayland = is_xwayland;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                safe_wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        // Hide real window without mutating its position, scale, or opacity.
        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        apply_diffusion_frame_to_nodes(*st, 0.0, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started open diffusion mode={} reason={} win={} xw={} active_warps={} logo=({:.1f},{:.1f}) win=({:.0f},{:.0f} {:.0f}x{:.0f}) pad=({:.0f},{:.0f},{:.0f},{:.0f})",
                      mode_str, reason_str, anim_id, is_xwayland ? 1 : 0, active_warps, logo_x, logo_y,
                      win_rect.x, win_rect.y, win_rect.w, win_rect.h,
                      pad.left, pad.top, pad.right, pad.bottom);
        }
        m_active_diffusions[anim_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = nullptr,
            .type = WindowAnimationType::OpenDiffusion,
            .curve = AnimationCurve::EaseOutCubic,
            .duration_sec = use_fade ? kDiffusionFadeDurationSec : kDefaultDiffusionOpenDurationSec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, anim_id](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(anim_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double raw_p = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = AnimationManager::interpolate(raw_p, a.curve);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, true);
            },
            .on_cancel = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, true);
            }
        });
        return true;
    }

} // namespace tinexus::comp
