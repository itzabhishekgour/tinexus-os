// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::refresh_window_thumbnails(bool force) noexcept {
        capture_all_eligible_thumbnails(force);
    }

int64_t WlrootsBackend::monotonic_us_now() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000000LL + static_cast<int64_t>(ts.tv_nsec) / 1000LL;
    }

bool WlrootsBackend::alttab_bench_enabled() noexcept {
        static const bool enabled = []() {
            const char* env = std::getenv("TINEXUS_ALTTAB_BENCH");
            return env && env[0] == '1';
        }();
        return enabled;
    }

void WlrootsBackend::cancel_pending_close() noexcept {
        m_pending_close_window_id = 0;
        if (m_pending_close_timer) {
            wl_event_source_timer_update(m_pending_close_timer, 0);
        }
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_wrapper_by_id(uint64_t win_id) const noexcept {
        if (win_id == 0) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && reinterpret_cast<uint64_t>(w.get()) == win_id && !w->is_closing) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (xw && reinterpret_cast<uint64_t>(xw.get()) == win_id && !xw->is_closing) {
                return xw.get();
            }
        }
        return nullptr;
    }

void WlrootsBackend::maybe_focus_pending_close_dialog(WindowWrapperBase* dialog_wrapper,
                                          struct wlr_xdg_toplevel* xdg_parent,
                                          struct wlr_xwayland_surface* xw_parent) noexcept {
        if (m_pending_close_window_id == 0 || !dialog_wrapper || m_alttab_snapshot.empty()) return;
        WindowWrapperBase* pending = find_wrapper_by_id(m_pending_close_window_id);
        if (!pending) {
            cancel_pending_close();
            return;
        }
        bool is_child = false;
        if (pending->wrapper_type == WrapperType::NativeToplevel && xdg_parent) {
            auto* pw = static_cast<ToplevelWrapper*>(pending);
            for (auto* cur = xdg_parent; cur; cur = cur->parent) {
                if (cur == pw->toplevel) { is_child = true; break; }
            }
        } else if (pending->wrapper_type == WrapperType::Xwayland && xw_parent) {
            auto* pw = static_cast<XwaylandWrapper*>(pending);
            for (auto* cur = xw_parent; cur; cur = cur->parent) {
                if (cur == pw->xsurface) { is_child = true; break; }
            }
        }
        if (!is_child) return;

        log::info("[AltTab-Comp] Pending close target {} opened dialog {} — hiding switcher and focusing dialog",
                  m_pending_close_window_id, static_cast<void*>(dialog_wrapper));
        cancel_pending_close();
        m_alttab_snapshot.clear();
        m_alttab_index = 0;
        m_alttab_total_eligible = 0;
        m_thumb_slow_mode = false;
        broadcast_alttab_state(false);
        focus_wrapper_any(dialog_wrapper);
        touch_focus_mru(dialog_wrapper);
    }

void WlrootsBackend::schedule_workspace_windows_notify() noexcept {
        if (m_shutting_down) return;
        if (!m_ws_windows_sync_timer) {
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
            return;
        }
        if (!m_ws_windows_sync_pending) {
            m_ws_windows_sync_pending = true;
            wl_event_source_timer_update(m_ws_windows_sync_timer, 20);
        }
    }

int WlrootsBackend::handle_ws_windows_sync_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        self->m_ws_windows_sync_pending = false;
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
        return 0;
    }

int WlrootsBackend::handle_pending_close_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const uint64_t target_id = self->m_pending_close_window_id;
        self->m_pending_close_window_id = 0;
        if (target_id == 0 || self->m_alttab_snapshot.empty()) return 0;
        WindowWrapperBase* target = self->find_wrapper_by_id(target_id);
        if (!target) return 0;
        log::info("[AltTab-Comp] Pending close target {} still open after 1500ms — hiding switcher and focusing window",
                  target_id);
        self->m_alttab_snapshot.clear();
        self->m_alttab_index = 0;
        self->m_alttab_total_eligible = 0;
        self->m_thumb_slow_mode = false;
        self->broadcast_alttab_state(false);
        self->focus_wrapper_any(target);
        self->touch_focus_mru(target);
        return 0;
    }

int64_t WlrootsBackend::monotonic_ms_now() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000LL + static_cast<int64_t>(ts.tv_nsec) / 1000000LL;
    }

bool WlrootsBackend::is_dock_layer_namespace(const char* ns) noexcept {
        return ns && (std::strcmp(ns, "dock") == 0 ||
                      std::strcmp(ns, "tinexus-dock") == 0 ||
                      std::strcmp(ns, "dock-menu") == 0 ||
                      std::strcmp(ns, "dock-stacks") == 0);
    }

bool WlrootsBackend::is_transient_menu_namespace(const char* ns) noexcept {
        return ns && (std::strcmp(ns, "tinexus-desktop-menu") == 0 ||
                      std::strcmp(ns, "dock-menu") == 0 ||
                      std::strcmp(ns, "dock-stacks") == 0 ||
                      std::strcmp(ns, "tinexus-tray-popup") == 0);
    }

void WlrootsBackend::dismiss_transient_layer_menus() noexcept {
        struct wlr_surface* focused = FocusManager::instance().keyboard_focus();
        if (!focused) return;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || lw->layer_surface->surface != focused) continue;
            if (is_transient_menu_namespace(lw->layer_surface->wl_namespace)) {
                log::info("[LayerShell] Dismissing transient menu '{}' (unfocusing)",
                          lw->layer_surface->wl_namespace);
                FocusManager::instance().set_keyboard_focus(nullptr);
                return;
            }
        }
    }

void WlrootsBackend::sync_dock_layer_visibility() noexcept {
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->scene_layer || !lw->scene_layer->tree) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if (!is_dock_layer_namespace(ns)) continue;
            const bool mapped = (lw->layer_surface->surface && lw->layer_surface->surface->mapped);
            const bool show = mapped && !m_is_locked && !m_shell_appgrid_blur_active &&
                              !WorkspaceManager::instance().is_active_space_fullscreen();
            wlr_scene_node_set_enabled(&lw->scene_layer->tree->node, show);
        }
    }

uint32_t WlrootsBackend::get_thumb_rev(uint64_t win_id) const noexcept {
        auto it = m_thumb_slots.find(win_id);
        return (it != m_thumb_slots.end()) ? it->second.revision : 0u;
    }

void WlrootsBackend::release_window_thumbnail(uint64_t win_id) noexcept {
        auto it = m_thumb_slots.find(win_id);
        if (it == m_thumb_slots.end()) return;
        const uint32_t slot = it->second.slot_index;
        m_thumb_slots.erase(it);
        if (slot < tinexus::common::shm::kMaxThumbSlots) {
            m_thumb_slot_owners[slot] = 0;
            m_thumb_shm.clear_slot(slot);
        }
    }

void WlrootsBackend::update_thumb_timer_state() noexcept {
        if (!m_thumb_timer) return;
        if (m_shutting_down || m_is_locked) {
            m_preview_timer_was_active = false;
            m_preview_timer_was_alttab = false;
            wl_event_source_timer_update(m_thumb_timer, 0);
            return;
        }
        const bool want_alttab = !m_alttab_snapshot.empty();
        const bool want_overview = !want_alttab && m_shell_appgrid_blur_active;
        const bool want_active = want_alttab || want_overview;
        if (want_active && (!m_preview_timer_was_active || m_preview_timer_was_alttab != want_alttab)) {
            log_preview_mode_status(want_alttab ? "alttab-open" : "overview-open");
        }
        m_preview_timer_was_active = want_active;
        m_preview_timer_was_alttab = want_alttab;

        if (want_alttab) {
            wl_event_source_timer_update(
                m_thumb_timer,
                is_live_preview_gpu_active() ? 33 : (m_thumb_slow_mode ? 1000 : 66));
        } else if (want_overview) {
            wl_event_source_timer_update(m_thumb_timer, is_live_preview_gpu_active() ? 33 : 250);
        } else {
            wl_event_source_timer_update(m_thumb_timer, 0);
        }
    }

int WlrootsBackend::handle_thumb_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const bool need = !self->m_is_locked &&
                          (self->m_shell_appgrid_blur_active || !self->m_alttab_snapshot.empty());
        if (!need) {
            self->m_thumb_slow_mode = false;
            self->update_thumb_timer_state();
            return 0;
        }
        if (!self->m_alttab_snapshot.empty()) {
            self->maybe_retry_gpu_preview_after_backoff(monotonic_ms_now());
            if (self->is_live_preview_gpu_active()) {
                self->mark_all_outputs_overlay_dirty(true);
            } else {
                tinexus::ipcd::protocol::AltTabThumbRevsPayload revs{};
                if (self->capture_alttab_thumbnails_budgeted(revs) && TinexusServer::instance()) {
                    TinexusServer::instance()->notify_alttab_thumb_revs(revs);
                }
            }
        } else if (self->m_shell_appgrid_blur_active) {
            self->maybe_retry_gpu_preview_after_backoff(monotonic_ms_now());
            if (self->is_live_preview_gpu_active()) {
                self->mark_all_outputs_overlay_dirty(true);
            } else if (self->capture_all_eligible_thumbnails(false) && TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
        self->update_thumb_timer_state();
        return 0;
    }

bool WlrootsBackend::capture_window_thumbnail(WindowWrapperBase* base, bool force,
                                  int64_t min_interval_ms,
                                  int64_t* out_duration_us) noexcept {
        if (out_duration_us) *out_duration_us = 0;
        if (m_shutting_down || !base || !m_thumb_shm.is_open() || !m_wlr_renderer) return false;
        const uint64_t win_id = reinterpret_cast<uint64_t>(base);
        const int64_t now_ms = monotonic_ms_now();
        auto slot_it = m_thumb_slots.find(win_id);
        if (!force && slot_it != m_thumb_slots.end() &&
            (now_ms - slot_it->second.last_capture_ms) < min_interval_ms) {
            return false;
        }
        const int64_t start_us = monotonic_us_now();

        struct wlr_surface* root_surface = nullptr;
        struct wlr_scene_tree* scene_tree = nullptr;
        int32_t win_w = 0;
        int32_t win_h = 0;
        int32_t geom_x = 0;
        int32_t geom_y = 0;

        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped) {
                return false;
            }
            root_surface = w->toplevel->base->surface;
            scene_tree = w->scene_tree;
            const int32_t surf_w = root_surface->current.width;
            const int32_t surf_h = root_surface->current.height;
            const int32_t gw = w->toplevel->base->current.geometry.width > 0
                ? w->toplevel->base->current.geometry.width
                : (surf_w > 0 ? surf_w : w->saved_width);
            const int32_t gh = w->toplevel->base->current.geometry.height > 0
                ? w->toplevel->base->current.geometry.height
                : (surf_h > 0 ? surf_h : w->saved_height);
            const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
            win_w = gw + (has_ssd ? 2 : 0);
            win_h = gh + (has_ssd ? 30 : 0);
            if (!has_ssd && w->toplevel->base->current.geometry.width > 0) {
                geom_x = w->toplevel->base->current.geometry.x;
                geom_y = w->toplevel->base->current.geometry.y;
            }
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (xw->is_closing || !xw->xsurface || !xw->xsurface->surface ||
                !xw->xsurface->surface->mapped) {
                return false;
            }
            root_surface = xw->xsurface->surface;
            scene_tree = xw->scene_tree;
            const int32_t gw = xw->xsurface->width > 0 ? xw->xsurface->width : xw->saved_width;
            const int32_t gh = xw->xsurface->height > 0 ? xw->xsurface->height : xw->saved_height;
            const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
            win_w = gw + (has_ssd ? 2 : 0);
            win_h = gh + (has_ssd ? 30 : 0);
        }
        if (!root_surface || win_w <= 0 || win_h <= 0) return false;
        // On SHM/Pixman fallback ticks while Overview/Alt+Tab is open, keep sending
        // throttled frame_done so inactive-workspace video clients keep rendering.
        if (!force && !is_live_preview_gpu_active() && (m_shell_appgrid_blur_active || !m_alttab_snapshot.empty())) {
            auto fd_it = m_preview_last_frame_done_ms.find(win_id);
            if (fd_it == m_preview_last_frame_done_ms.end() || (now_ms - fd_it->second) >= 66) {
                struct timespec ts{};
                clock_gettime(CLOCK_MONOTONIC, &ts);
                send_surface_tree_frame_done(root_surface, &ts);
                m_preview_last_frame_done_ms[win_id] = now_ms;
            }
        }
        // Hash current.seq across root surface + all mapped subsurfaces so video playback
        // updating only a child wl_subsurface always triggers thumbnail recapture.
        struct SeqHashCtx {
            uint64_t hash{14695981039346656037ull};
            uint32_t count{0};
        } seq_ctx;
        wlr_surface_for_each_surface(root_surface,
            [](struct wlr_surface* s, int /*sx*/, int /*sy*/, void* data) {
                if (!s || !s->mapped) return;
                auto* c = static_cast<SeqHashCtx*>(data);
                c->hash ^= static_cast<uint64_t>(s->current.seq);
                c->hash *= 1099511628211ull;
                c->hash ^= static_cast<uint64_t>(s->current.width) << 32 | static_cast<uint64_t>(s->current.height);
                c->hash *= 1099511628211ull;
                ++c->count;
            }, &seq_ctx);
        const uint32_t cur_seq = static_cast<uint32_t>(seq_ctx.hash ^ (seq_ctx.hash >> 32) ^ seq_ctx.count);
        if (!force && slot_it != m_thumb_slots.end() &&
            slot_it->second.revision > 0 &&
            slot_it->second.last_surface_seq == cur_seq) {
            // Entire surface+subsurface tree unchanged since last capture — skip readback.
            return false;
        }

        // Match WindowThumbShm capacity (480x300) for sharper SHM/fallback previews at zero extra memory.
        constexpr int32_t kTargetMaxW = static_cast<int32_t>(tinexus::common::shm::kMaxThumbW);
        constexpr int32_t kTargetMaxH = static_cast<int32_t>(tinexus::common::shm::kMaxThumbH);
        double scale = std::min(static_cast<double>(kTargetMaxW) / static_cast<double>(win_w),
                                static_cast<double>(kTargetMaxH) / static_cast<double>(win_h));
        if (scale > 1.0) scale = 1.0;
        const uint16_t tw = static_cast<uint16_t>(std::clamp<int32_t>(
            static_cast<int32_t>(std::lround(win_w * scale)), 32, static_cast<int32_t>(tinexus::common::shm::kMaxThumbW)));
        const uint16_t th = static_cast<uint16_t>(std::clamp<int32_t>(
            static_cast<int32_t>(std::lround(win_h * scale)), 24, static_cast<int32_t>(tinexus::common::shm::kMaxThumbH)));

        struct ThumbBufItem {
            struct wlr_buffer* buf{nullptr};
            int32_t lx{0};
            int32_t ly{0};
            int32_t dw{0};
            int32_t dh{0};
            struct wlr_fbox src_box{};
            enum wl_output_transform transform{WL_OUTPUT_TRANSFORM_NORMAL};
            float opacity{1.0f};
        };
        struct CollectCtx {
            std::vector<ThumbBufItem> items;
            int32_t origin_x{0};
            int32_t origin_y{0};
        } collect_ctx;

        if (scene_tree && scene_tree->node.enabled) {
            int tree_lx = 0, tree_ly = 0;
            // Check bool return: false means an ancestor workspace tree is disabled, so layout
            // coordinates are unreliable; fall through cleanly to wlr_surface_for_each_surface.
            if (wlr_scene_node_coords(&scene_tree->node, &tree_lx, &tree_ly)) {
                collect_ctx.origin_x = tree_lx + geom_x;
                collect_ctx.origin_y = tree_ly + geom_y;
                wlr_scene_node_for_each_buffer(&scene_tree->node,
                    [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                        auto* ctx = static_cast<CollectCtx*>(data);
                        if (!sb || !sb->buffer) return;
                        const int32_t dw = sb->dst_width > 0 ? sb->dst_width : sb->buffer->width;
                        const int32_t dh = sb->dst_height > 0 ? sb->dst_height : sb->buffer->height;
                        if (dw <= 0 || dh <= 0) return;
                        ThumbBufItem it{};
                        it.buf = sb->buffer;
                        it.lx = sx - ctx->origin_x;
                        it.ly = sy - ctx->origin_y;
                        it.dw = dw;
                        it.dh = dh;
                        it.src_box = sb->src_box;
                        it.transform = sb->transform;
                        it.opacity = sb->opacity;
                        ctx->items.push_back(it);
                    }, &collect_ctx);
            }
        } else {
            collect_ctx.origin_x = geom_x;
            collect_ctx.origin_y = geom_y;
            wlr_surface_for_each_surface(root_surface,
                [](struct wlr_surface* s, int sx, int sy, void* data) {
                    auto* ctx = static_cast<CollectCtx*>(data);
                    if (!s || !s->buffer || !s->mapped) return;
                    const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                    const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                    if (dw <= 0 || dh <= 0) return;
                    ThumbBufItem it{};
                    it.buf = &s->buffer->base;
                    it.lx = sx - ctx->origin_x;
                    it.ly = sy - ctx->origin_y;
                    it.dw = dw;
                    it.dh = dh;
                    it.opacity = 1.0f;
                    ctx->items.push_back(it);
                }, &collect_ctx);
        }
        if (collect_ctx.items.empty()) {
            // Fallback: walk wl_surface tree directly (covers windows on disabled inactive workspace trees)
            collect_ctx.origin_x = geom_x;
            collect_ctx.origin_y = geom_y;
            wlr_surface_for_each_surface(root_surface,
                [](struct wlr_surface* s, int sx, int sy, void* data) {
                    auto* ctx = static_cast<CollectCtx*>(data);
                    if (!s || !s->buffer || !s->mapped) return;
                    const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                    const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                    if (dw <= 0 || dh <= 0) return;
                    ThumbBufItem it{};
                    it.buf = &s->buffer->base;
                    it.lx = sx - ctx->origin_x;
                    it.ly = sy - ctx->origin_y;
                    it.dw = dw;
                    it.dh = dh;
                    it.opacity = 1.0f;
                    ctx->items.push_back(it);
                }, &collect_ctx);
        }

        if (collect_ctx.items.empty()) {
            return false;
        }

        const uint32_t dst_stride = static_cast<uint32_t>(tw) * 4u;
        m_thumb_pixel_buf.resize(static_cast<size_t>(th) * dst_stride);
        bool captured = false;

        if (!m_thumb_scratch_buf && m_wlr_allocator && m_wlr_renderer) {
            const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
                m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
            const struct wlr_drm_format* fmt = nullptr;
            if (rfmts) {
                for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888,
                                          DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888}) {
                    fmt = wlr_drm_format_set_get(rfmts, candidate);
                    if (fmt) break;
                }
            }
            if (fmt) {
                m_thumb_scratch_buf = wlr_allocator_create_buffer(
                    m_wlr_allocator,
                    static_cast<int>(tinexus::common::shm::kMaxThumbW),
                    static_cast<int>(tinexus::common::shm::kMaxThumbH),
                    fmt);
            }
        }

        auto read_texture_as_argb8888 = [](struct wlr_texture* tex, uint16_t rw, uint16_t rh,
                                           uint32_t stride_bytes, uint8_t* dst_bytes) -> bool {
            if (!tex || !dst_bytes || rw == 0 || rh == 0) return false;
            std::vector<uint32_t> fmts;
            fmts.push_back(DRM_FORMAT_ARGB8888);
            const uint32_t pref = wlr_texture_preferred_read_format(tex);
            if (pref != 0 && pref != DRM_FORMAT_ARGB8888) {
                fmts.push_back(pref);
            }
            for (uint32_t f : {DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888, DRM_FORMAT_XRGB8888}) {
                if (std::find(fmts.begin(), fmts.end(), f) == fmts.end()) {
                    fmts.push_back(f);
                }
            }
            for (uint32_t fmt : fmts) {
                if (fmt != DRM_FORMAT_ARGB8888 && fmt != DRM_FORMAT_XRGB8888 &&
                    fmt != DRM_FORMAT_ABGR8888 && fmt != DRM_FORMAT_XBGR8888) {
                    continue;
                }
                struct wlr_texture_read_pixels_options ropts{
                    .data = dst_bytes,
                    .format = fmt,
                    .stride = stride_bytes,
                    .dst_x = 0,
                    .dst_y = 0,
                    .src_box = {0, 0, rw, rh},
                };
                if (!wlr_texture_read_pixels(tex, &ropts)) {
                    continue;
                }
                const bool swap_rb = (fmt == DRM_FORMAT_ABGR8888 || fmt == DRM_FORMAT_XBGR8888);
                const bool force_opaque = (fmt == DRM_FORMAT_XRGB8888 || fmt == DRM_FORMAT_XBGR8888);
                if (swap_rb || force_opaque) {
                    uint32_t* px = reinterpret_cast<uint32_t*>(dst_bytes);
                    const size_t total = static_cast<size_t>(rw) * rh;
                    for (size_t i = 0; i < total; ++i) {
                        uint32_t v = px[i];
                        if (swap_rb) {
                            v = (v & 0xFF00FF00u) | ((v & 0x000000FFu) << 16) | ((v & 0x00FF0000u) >> 16);
                        }
                        if (force_opaque) {
                            v |= 0xFF000000u;
                        }
                        px[i] = v;
                    }
                }
                return true;
            }
            return false;
        };

        if (m_thumb_scratch_buf && m_wlr_renderer) {
            struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_wlr_renderer, m_thumb_scratch_buf, nullptr);
            if (pass) {
                struct wlr_render_rect_options bg{};
                bg.box = {0, 0, tw, th};
                bg.color = {0.09f, 0.09f, 0.11f, 1.0f};
                bg.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                wlr_render_pass_add_rect(pass, &bg);

                std::vector<struct wlr_texture*> drawn;
                drawn.reserve(collect_ctx.items.size());
                const double rx = static_cast<double>(tw) / static_cast<double>(win_w);
                const double ry = static_cast<double>(th) / static_cast<double>(win_h);
                for (const auto& it : collect_ctx.items) {
                    struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, it.buf);
                    if (!tex) continue;
                    const int dx = static_cast<int>(std::lround(it.lx * rx));
                    const int dy = static_cast<int>(std::lround(it.ly * ry));
                    const int dw_px = std::max(1, static_cast<int>(std::lround((it.lx + it.dw) * rx)) - dx);
                    const int dh_px = std::max(1, static_cast<int>(std::lround((it.ly + it.dh) * ry)) - dy);
                    struct wlr_render_texture_options opts{};
                    opts.texture = tex;
                    opts.src_box = it.src_box;
                    opts.dst_box = {dx, dy, dw_px, dh_px};
                    opts.alpha = (it.opacity < 0.999f) ? &it.opacity : nullptr;
                    opts.transform = it.transform;
                    opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                    opts.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                    wlr_render_pass_add_texture(pass, &opts);
                    drawn.push_back(tex);
                }
                const bool submitted = wlr_render_pass_submit(pass);
                for (auto* t : drawn) {
                    if (t) wlr_texture_destroy(t);
                }

                if (submitted) {
                    struct wlr_texture* out_tex = wlr_texture_from_buffer(m_wlr_renderer, m_thumb_scratch_buf);
                    if (out_tex) {
                        captured = read_texture_as_argb8888(out_tex, tw, th, dst_stride, m_thumb_pixel_buf.data());
                        wlr_texture_destroy(out_tex);
                    }
                }
            }
        }

        // Software pixel readback fallback (Pixman/headless/unbuffered targets)
        if (!captured) {
            std::fill_n(reinterpret_cast<uint32_t*>(m_thumb_pixel_buf.data()),
                        static_cast<size_t>(tw) * th, 0xFF17181Cu);
            const double rx = static_cast<double>(tw) / static_cast<double>(win_w);
            const double ry = static_cast<double>(th) / static_cast<double>(win_h);
            for (const auto& it : collect_ctx.items) {
                const int bw = it.buf->width;
                const int bh = it.buf->height;
                if (bw <= 0 || bh <= 0) continue;

                std::vector<uint8_t> tmp;
                const uint32_t* src_argb = nullptr;
                size_t src_stride_px = 0;
                uint32_t buf_fmt = DRM_FORMAT_ARGB8888;
                void* ptr_data = nullptr;
                size_t ptr_stride = 0;
                bool end_access = false;

                if (wlr_buffer_begin_data_ptr_access(it.buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &ptr_data, &buf_fmt, &ptr_stride) &&
                    ptr_data && (buf_fmt == DRM_FORMAT_ARGB8888 || buf_fmt == DRM_FORMAT_XRGB8888)) {
                    src_argb = static_cast<const uint32_t*>(ptr_data);
                    src_stride_px = ptr_stride / 4u;
                    end_access = true;
                } else if (struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, it.buf)) {
                    tmp.resize(static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u);
                    if (bw <= UINT16_MAX && bh <= UINT16_MAX &&
                        read_texture_as_argb8888(tex, static_cast<uint16_t>(bw), static_cast<uint16_t>(bh),
                                                 static_cast<uint32_t>(bw) * 4u, tmp.data())) {
                        src_argb = reinterpret_cast<const uint32_t*>(tmp.data());
                        src_stride_px = static_cast<size_t>(bw);
                        buf_fmt = DRM_FORMAT_ARGB8888;
                    }
                    wlr_texture_destroy(tex);
                }

                if (src_argb && src_stride_px > 0) {
                    const int dx0 = std::max(0, static_cast<int>(std::lround(it.lx * rx)));
                    const int dy0 = std::max(0, static_cast<int>(std::lround(it.ly * ry)));
                    const int dx1 = std::min<int>(tw, static_cast<int>(std::lround((it.lx + it.dw) * rx)));
                    const int dy1 = std::min<int>(th, static_cast<int>(std::lround((it.ly + it.dh) * ry)));
                    uint32_t* dst_argb = reinterpret_cast<uint32_t*>(m_thumb_pixel_buf.data());
                    const bool force_opaque = (buf_fmt == DRM_FORMAT_XRGB8888);
                    for (int dy = dy0; dy < dy1; ++dy) {
                        const double v = (dy1 > dy0) ? static_cast<double>(dy - dy0) / static_cast<double>(dy1 - dy0) : 0.0;
                        const int sy = std::clamp(static_cast<int>(v * bh), 0, bh - 1);
                        const uint32_t* srow = src_argb + static_cast<size_t>(sy) * src_stride_px;
                        uint32_t* drow = dst_argb + static_cast<size_t>(dy) * tw;
                        for (int dx = dx0; dx < dx1; ++dx) {
                            const double u = (dx1 > dx0) ? static_cast<double>(dx - dx0) / static_cast<double>(dx1 - dx0) : 0.0;
                            const int sx = std::clamp(static_cast<int>(u * bw), 0, bw - 1);
                            uint32_t px = srow[sx];
                            if (force_opaque) px |= 0xFF000000u;
                            drow[dx] = px;
                        }
                    }
                    captured = true;
                }
                if (end_access) {
                    wlr_buffer_end_data_ptr_access(it.buf);
                }
            }
        }

        if (!captured) {
            static uint32_t s_fail_logs = 0;
            if (s_fail_logs < 8) {
                ++s_fail_logs;
                log::warn("[Thumb] Failed to read pixels for window {} ({}x{}, items={})",
                          win_id, tw, th, collect_ctx.items.size());
            }
            return false;
        }

        uint32_t slot_idx = 0;
        uint32_t next_rev = 1;
        if (slot_it != m_thumb_slots.end()) {
            slot_idx = slot_it->second.slot_index;
            next_rev = slot_it->second.revision + 1u;
            if (next_rev == 0) next_rev = 1u;
            slot_it->second.revision = next_rev;
            slot_it->second.last_capture_ms = now_ms;
            slot_it->second.last_surface_seq = cur_seq;
        } else {
            bool found_free = false;
            for (uint32_t i = 0; i < tinexus::common::shm::kMaxThumbSlots; ++i) {
                if (m_thumb_slot_owners[i] == 0) {
                    slot_idx = i;
                    found_free = true;
                    break;
                }
            }
            if (!found_free) {
                // Evict oldest non-selected window slot so the active Alt+Tab tile always keeps live preview
                const uint64_t selected_wid = (!m_alttab_snapshot.empty() && m_alttab_index < m_alttab_snapshot.size())
                    ? reinterpret_cast<uint64_t>(m_alttab_snapshot[m_alttab_index]) : 0;
                int64_t oldest_ms = INT64_MAX;
                for (const auto& [old_wid, entry] : m_thumb_slots) {
                    if (old_wid == selected_wid && m_thumb_slots.size() > 1) continue;
                    if (entry.last_capture_ms < oldest_ms) {
                        oldest_ms = entry.last_capture_ms;
                        slot_idx = entry.slot_index;
                    }
                }
                const uint64_t evicted_wid = m_thumb_slot_owners[slot_idx];
                if (evicted_wid != 0) m_thumb_slots.erase(evicted_wid);
            }
            m_thumb_slot_owners[slot_idx] = win_id;
            m_thumb_slots[win_id] = ThumbSlotEntry{slot_idx, next_rev, now_ms, cur_seq};
        }

        const bool ok = m_thumb_shm.write_slot(slot_idx, win_id, next_rev, tw, th, dst_stride, m_thumb_pixel_buf.data());
        const int64_t elapsed_us = monotonic_us_now() - start_us;
        if (out_duration_us) *out_duration_us = elapsed_us;
        if (alttab_bench_enabled()) {
            log::info("[AltTab-Bench] win={} {}x{} ok={} capture_us={}", win_id, tw, th, ok, elapsed_us);
        }
        return ok;
    }

bool WlrootsBackend::capture_alttab_thumbnails_budgeted(tinexus::ipcd::protocol::AltTabThumbRevsPayload& out_revs) noexcept {
        out_revs = {};
        if (m_alttab_snapshot.empty()) return false;
        static constexpr int64_t kTickBudgetUs = 4000;      // 4 ms/tick compositor budget
        static constexpr int64_t kSlowSingleCaptureUs = 12000; // >12 ms -> back off to static/1fps
        const int64_t tick_start_us = monotonic_us_now();
        int64_t used_us = 0;
        const size_t n = std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries);
        const size_t sel_idx = std::min(m_alttab_index, n - 1);
        uint8_t updated = 0;

        auto try_one = [&](size_t idx, int64_t interval_ms) {
            if (idx >= n || updated >= tinexus::ipcd::protocol::kMaxAltTabEntries) return;
            WindowWrapperBase* base = m_alttab_snapshot[idx];
            if (!base) return;
            int64_t dur_us = 0;
            if (capture_window_thumbnail(base, false, interval_ms, &dur_us)) {
                const uint64_t wid = reinterpret_cast<uint64_t>(base);
                out_revs.entries[updated].window_id = wid;
                out_revs.entries[updated].thumb_rev = get_thumb_rev(wid);
                ++updated;
            }
            used_us += dur_us;
            if (dur_us > kSlowSingleCaptureUs && !m_thumb_slow_mode) {
                m_thumb_slow_mode = true;
                log::warn("[AltTab-Thumb] Slow capture ({} us) — falling back to static/low-rate previews", dur_us);
            }
        };

        // Selected window gets ~15 fps (66 ms) priority; other visible windows share remaining budget at ~4 fps (250 ms)
        const int64_t sel_interval = m_thumb_slow_mode ? 1000 : 66;
        const int64_t other_interval = m_thumb_slow_mode ? 1500 : 250;
        try_one(sel_idx, sel_interval);

        const size_t max_others = std::min<size_t>(n - 1, tinexus::common::shm::kMaxThumbSlots - 1);
        for (size_t step = 0; step < max_others && used_us < kTickBudgetUs; ++step) {
            const size_t idx = (m_thumb_rr_cursor + step) % n;
            if (idx == sel_idx) continue;
            try_one(idx, other_interval);
        }
        if (n > 0) {
            m_thumb_rr_cursor = (m_thumb_rr_cursor + 1) % n;
        }
        if (alttab_bench_enabled() && (updated > 0 || used_us > 0)) {
            log::info("[AltTab-Bench] tick updated={} total_us={} slow_mode={} windows={}",
                      static_cast<int>(updated), monotonic_us_now() - tick_start_us, m_thumb_slow_mode, n);
        }
        out_revs.count = updated;
        return updated > 0;
    }

bool WlrootsBackend::capture_all_eligible_thumbnails(bool force) noexcept {
        bool any_updated = false;
        for (const auto& w : m_toplevels) {
            if (!w || w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) continue;
            if (!w->toplevel->base->surface->mapped || w->toplevel->base->surface == m_lock_surface) continue;
            if (w->state_machine.state() == WindowState::Minimized && get_thumb_rev(reinterpret_cast<uint64_t>(w.get())) > 0) {
                continue;
            }
            if (capture_window_thumbnail(w.get(), force)) {
                any_updated = true;
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || xw->is_closing || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped) continue;
            if (xw->state_machine.state() == WindowState::Minimized && get_thumb_rev(reinterpret_cast<uint64_t>(xw.get())) > 0) {
                continue;
            }
            if (capture_window_thumbnail(xw.get(), force)) {
                any_updated = true;
            }
        }
        return any_updated;
    }

} // namespace tinexus::comp
