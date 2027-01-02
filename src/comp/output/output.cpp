// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/animation/animation_manager.hpp"
#include "comp/output/display_config_store.hpp"
#include "comp/output/output.hpp"
#include "comp/output/output_frame_state.hpp"
#include "comp/output/output_manager.hpp"
#include "comp/wlr_buffer_compat.hpp"
#include "comp/render/frame_scheduler.hpp"
#include "comp/surface/blur_manager.hpp"
#include "comp/workspace/workspace_manager.hpp"
#include "common/AtomicFile.hpp"
#include "common/RuntimePaths.hpp"
#include "common/logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

extern "C" {
#include <pixman.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pass.h>
#include <wlr/render/pixman.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_damage_ring.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/box.h>
#include <wlr/util/transform.h>
#define static
#include <wlr/types/wlr_scene.h>
#undef static
}

namespace tinexus::comp {

namespace {

void compute_night_light_gains(bool enabled, uint16_t kelvin, double& out_g, double& out_b) {
    out_g = 1.0;
    out_b = 1.0;
    if (!enabled) return;
    const int clamped_k = std::clamp(static_cast<int>(kelvin), 2700, 6500);
    const double t_scaled = static_cast<double>(clamped_k) / 100.0;
    const double g_ref = (99.4708025861 * std::log(65.0) - 161.1195681661) / 255.0;
    const double b_ref = (138.5177312231 * std::log(55.0) - 305.0447927307) / 255.0;
    const double g_raw = (99.4708025861 * std::log(t_scaled) - 161.1195681661) / 255.0;
    const double b_raw = (138.5177312231 * std::log(t_scaled - 10.0) - 305.0447927307) / 255.0;
    out_g = std::clamp(g_raw / g_ref, 0.35, 1.0);
    out_b = std::clamp(b_raw / b_ref, 0.20, 1.0);
}

bool node_is_descendant_of(struct wlr_scene_node* node, struct wlr_scene_tree* ancestor) {
    if (!node || !ancestor) return false;
    for (struct wlr_scene_node* cur = node; cur != nullptr; cur = (cur->parent ? &cur->parent->node : nullptr)) {
        if (cur == &ancestor->node) return true;
    }
    return false;
}

bool blur_rects_differ(const std::vector<BlurTargetBox>& a, const std::vector<BlurTargetBox>& b) {
    if (a.size() != b.size()) return true;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].x != b[i].x || a[i].y != b[i].y ||
            a[i].width != b[i].width || a[i].height != b[i].height ||
            a[i].radius != b[i].radius ||
            (a[i].opacity > 0.001f) != (b[i].opacity > 0.001f)) {
            return true;
        }
    }
    return false;
}

struct OverlayRenderCtx {
    struct wlr_output* output{nullptr};
    struct wlr_render_pass* pass{nullptr};
    struct wlr_scene_tree* skip_tree{nullptr};
    struct wlr_box out_box{};
    int32_t fb_w{0};
    int32_t fb_h{0};
    std::vector<struct wlr_texture*> drawn_textures;
};

void draw_overlay_buffer_cb(struct wlr_scene_buffer* scene_buf, int sx, int sy, void* data) {
    auto* ctx = static_cast<OverlayRenderCtx*>(data);
    if (!ctx || !scene_buf || !scene_buf->buffer || !ctx->pass) return;
    if (ctx->skip_tree && node_is_descendant_of(&scene_buf->node, ctx->skip_tree)) {
        return;
    }

    const int32_t local_x = sx - ctx->out_box.x;
    const int32_t local_y = sy - ctx->out_box.y;
    const int32_t lw = scene_buf->dst_width > 0 ? scene_buf->dst_width : scene_buf->buffer->width;
    const int32_t lh = scene_buf->dst_height > 0 ? scene_buf->dst_height : scene_buf->buffer->height;
    if (lw <= 0 || lh <= 0) return;

    struct wlr_texture* tex = wlr_texture_from_buffer(ctx->output->renderer, scene_buf->buffer);
    if (!tex) return;

    const float scale = ctx->output->scale > 0.0f ? ctx->output->scale : 1.0f;
    const float fx = static_cast<float>(local_x);
    const float fy = static_cast<float>(local_y);
    const float fw = static_cast<float>(lw);
    const float fh = static_cast<float>(lh);
    struct wlr_box dst_box{
        static_cast<int>(std::lround(fx * scale)),
        static_cast<int>(std::lround(fy * scale)),
        static_cast<int>(std::lround((fx + fw) * scale)) - static_cast<int>(std::lround(fx * scale)),
        static_cast<int>(std::lround((fy + fh) * scale)) - static_cast<int>(std::lround(fy * scale))
    };
    if (ctx->output->transform != WL_OUTPUT_TRANSFORM_NORMAL) {
        wlr_box_transform(&dst_box, &dst_box,
                          wlr_output_transform_invert(ctx->output->transform),
                          ctx->output->width, ctx->output->height);
    }

    const float opacity = scene_buf->opacity;
    struct wlr_render_texture_options tex_opts{};
    tex_opts.texture = tex;
    tex_opts.src_box = scene_buf->src_box;
    tex_opts.dst_box = dst_box;
    tex_opts.alpha = (opacity < 0.999f) ? &opacity : nullptr;
    tex_opts.transform = scene_buf->transform;
    tex_opts.filter_mode = scene_buf->filter_mode;
    tex_opts.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;

    wlr_render_pass_add_texture(ctx->pass, &tex_opts);
    // Keep overlay textures alive until wlr_render_pass_submit(ov_pass) completes
    ctx->drawn_textures.push_back(tex);
}

bool write_buffer_to_ppm_atomic(struct wlr_renderer* renderer, struct wlr_buffer* buf, const std::string& path) {
    if (!buf || path.empty()) return false;
    int w = buf->width;
    int h = buf->height;
    const uint8_t* raw_pixels = nullptr;
    size_t stride_bytes = 0;
    bool need_end_access = false;

    if (renderer && wlr_renderer_is_pixman(renderer)) {
        pixman_image_t* img = wlr_pixman_renderer_get_buffer_image(renderer, buf);
        if (img) {
            raw_pixels = reinterpret_cast<const uint8_t*>(pixman_image_get_data(img));
            w = pixman_image_get_width(img);
            h = pixman_image_get_height(img);
            stride_bytes = static_cast<size_t>(pixman_image_get_stride(img));
        }
    }
    if (!raw_pixels) {
        void* data = nullptr;
        uint32_t fmt = 0;
        size_t s = 0;
        if (wlr_buffer_begin_data_ptr_access(buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &fmt, &s)) {
            raw_pixels = static_cast<const uint8_t*>(data);
            stride_bytes = s;
            need_end_access = true;
        }
    }
    if (!raw_pixels || w <= 0 || h <= 0) {
        if (need_end_access) wlr_buffer_end_data_ptr_access(buf);
        return false;
    }

    const std::string tmp = path + ".tmp";
    std::ofstream ppm(tmp, std::ios::binary | std::ios::trunc);
    if (!ppm.is_open()) {
        if (need_end_access) wlr_buffer_end_data_ptr_access(buf);
        return false;
    }
    ppm << "P6\n" << w << " " << h << "\n255\n";
    for (int y = 0; y < h; ++y) {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(raw_pixels + (static_cast<size_t>(y) * stride_bytes));
        for (int x = 0; x < w; ++x) {
            const uint32_t px = row[x];
            ppm.put(static_cast<char>((px >> 16) & 0xFF));
            ppm.put(static_cast<char>((px >> 8) & 0xFF));
            ppm.put(static_cast<char>(px & 0xFF));
        }
    }
    ppm.close();
    if (need_end_access) wlr_buffer_end_data_ptr_access(buf);
    if (!ppm) {
        std::remove(tmp.c_str());
        return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

} // namespace

TinexusOutput::TinexusOutput(struct wlr_output* output, struct wlr_allocator* allocator, struct wlr_renderer* renderer, struct wlr_scene* scene)
    : m_output(output), m_allocator(allocator), m_renderer(renderer), m_scene(scene) {
    log::info("OutputManager: Detected new output '{}'", m_output->name);

    m_frame_listener.notify = handle_frame;
    wl_signal_add(&m_output->events.frame, &m_frame_listener);

    m_request_state_listener.notify = handle_request_state;
    wl_signal_add(&m_output->events.request_state, &m_request_state_listener);

    m_destroy_listener.notify = handle_destroy;
    wl_signal_add(&m_output->events.destroy, &m_destroy_listener);
}

TinexusOutput::~TinexusOutput() {
    cancel_eacces_retry_timer();
    if (m_mirror_source) {
        m_mirror_source->remove_mirror_dependent();
        m_mirror_source = nullptr;
    }
    release_mirror_sw_cursor_lock();
    release_backdrop_resources();
    if (m_output) {
        BlurManager::instance().release_output_resources(m_output);
    }
    if (m_frame_listener.link.next) {
        wl_list_remove(&m_frame_listener.link);
        m_frame_listener.link.next = nullptr;
    }
    if (m_request_state_listener.link.next) {
        wl_list_remove(&m_request_state_listener.link);
        m_request_state_listener.link.next = nullptr;
    }
    if (m_destroy_listener.link.next) {
        wl_list_remove(&m_destroy_listener.link);
        m_destroy_listener.link.next = nullptr;
    }
}

void TinexusOutput::release_backdrop_resources() {
    if (m_last_composed_buffer) {
        wlr_buffer_unlock(m_last_composed_buffer);
        m_last_composed_buffer = nullptr;
    }
    m_last_composed_was_locked = false;
    if (m_last_backdrop_buffer) {
        wlr_buffer_unlock(m_last_backdrop_buffer);
        m_last_backdrop_buffer = nullptr;
    }
    if (m_backdrop_swapchain) {
        safe_wlr_swapchain_destroy(m_backdrop_swapchain);
        m_backdrop_swapchain = nullptr;
    }
    m_prev_blur_targets.clear();
    m_backdrop_blur_stale = false;
}

void TinexusOutput::sync_mirror_sw_cursor_lock() noexcept {
    if (!m_output) return;
    const bool want_lock = m_output->enabled && ((m_mirror_source != nullptr) || (m_mirror_dependents > 0));
    if (want_lock && !m_mirror_sw_cursor_locked) {
        wlr_output_lock_software_cursors(m_output, true);
        m_mirror_sw_cursor_locked = true;
    } else if (!want_lock && m_mirror_sw_cursor_locked) {
        wlr_output_lock_software_cursors(m_output, false);
        m_mirror_sw_cursor_locked = false;
    }
}

void TinexusOutput::release_mirror_sw_cursor_lock() noexcept {
    if (m_mirror_sw_cursor_locked && m_output) {
        wlr_output_lock_software_cursors(m_output, false);
        m_mirror_sw_cursor_locked = false;
    }
}

void TinexusOutput::add_mirror_dependent() noexcept {
    ++m_mirror_dependents;
    sync_mirror_sw_cursor_lock();
    m_overlay_dirty = true;
    if (m_output && m_output->enabled) {
        wlr_output_schedule_frame(m_output);
    }
}

void TinexusOutput::remove_mirror_dependent() noexcept {
    if (m_mirror_dependents > 0) {
        --m_mirror_dependents;
    }
    sync_mirror_sw_cursor_lock();
    if (m_mirror_dependents == 0 && m_last_composed_buffer) {
        wlr_buffer_unlock(m_last_composed_buffer);
        m_last_composed_buffer = nullptr;
        m_last_composed_was_locked = false;
    }
}

void TinexusOutput::invalidate_unlocked_composed_buffer() noexcept {
    if (m_last_composed_buffer && !m_last_composed_was_locked) {
        wlr_buffer_unlock(m_last_composed_buffer);
        m_last_composed_buffer = nullptr;
    }
    m_overlay_dirty = true;
}

void TinexusOutput::set_destroy_callback(DestroyCallback cb) {
    m_destroy_callback = std::move(cb);
}

void TinexusOutput::set_composite_delegate(IOutputCompositeDelegate* delegate) {
    m_delegate = delegate;
}

void TinexusOutput::mark_overlay_dirty(bool schedule_frame) {
    m_overlay_dirty = true;
    if (schedule_frame && !m_commit_paused_eacces && m_output && m_output->enabled) {
        wlr_output_schedule_frame(m_output);
    }
}

void TinexusOutput::cancel_eacces_retry_timer() noexcept {
    if (m_eacces_retry_timer) {
        wl_event_source_remove(m_eacces_retry_timer);
        m_eacces_retry_timer = nullptr;
    }
}

void TinexusOutput::clear_eacces_pause_state(bool log_recovery) noexcept {
    cancel_eacces_retry_timer();
    const bool was_retrying = (m_commit_paused_eacces || m_eacces_retry_count > 0 || m_eacces_retry_exhausted_logged);
    m_commit_paused_eacces = false;
    m_eacces_retry_count = 0;
    m_eacces_retry_exhausted_logged = false;
    if (log_recovery && was_retrying) {
        log::info("OutputManager: Recovered output commits on '{}' after transient DRM EACCES/EPERM",
                  (m_output && m_output->name) ? m_output->name : "unknown");
    }
}

int TinexusOutput::handle_eacces_retry_timer(void* data) {
    auto* self = static_cast<TinexusOutput*>(data);
    if (!self) return 0;
    self->m_eacces_retry_timer = nullptr;
    if (!self->m_output || !self->m_output->enabled) {
        return 0;
    }
    if (self->m_delegate && !self->m_delegate->is_session_active()) {
        // Real VT switch already paused the session; wait for resume_after_session_reactivation().
        return 0;
    }
    // Allow exactly one bounded probe commit. If it fails with EACCES/EPERM again,
    // pause_commits_if_drm_master_lost() re-arms the next backoff step.
    self->m_commit_paused_eacces = false;
    self->m_overlay_dirty = true;
    wlr_output_schedule_frame(self->m_output);
    return 0;
}

bool TinexusOutput::pause_commits_if_drm_master_lost(int err) noexcept {
    if (err != EACCES && err != EPERM) {
        return false;
    }
    static constexpr int kBackoffMs[] = {250, 500, 1000, 2000, 2000, 2000};
    constexpr uint8_t kMaxRetries = sizeof(kBackoffMs) / sizeof(kBackoffMs[0]);

    const bool first_pause = (!m_commit_paused_eacces && m_eacces_retry_count == 0);
    m_commit_paused_eacces = true;
    m_overlay_dirty = true;

    if (first_pause) {
        log::warn("OutputManager: Pausing output commits on '{}' after DRM master loss (errno={} {}) with bounded retry",
                  (m_output && m_output->name) ? m_output->name : "unknown",
                  err,
                  std::strerror(err));
    }

    if (m_delegate && !m_delegate->is_session_active()) {
        cancel_eacces_retry_timer();
        return true;
    }

    if (m_eacces_retry_count >= kMaxRetries) {
        cancel_eacces_retry_timer();
        if (!m_eacces_retry_exhausted_logged) {
            m_eacces_retry_exhausted_logged = true;
            log::warn("OutputManager: Bounded DRM retry exhausted on '{}' after {} probes; staying paused until session reactivates",
                      (m_output && m_output->name) ? m_output->name : "unknown",
                      static_cast<unsigned>(m_eacces_retry_count));
        }
        return true;
    }

    if (m_output && m_output->event_loop && !m_eacces_retry_timer) {
        const int delay_ms = kBackoffMs[m_eacces_retry_count++];
        m_eacces_retry_timer = wl_event_loop_add_timer(
            m_output->event_loop, handle_eacces_retry_timer, this);
        if (m_eacces_retry_timer) {
            wl_event_source_timer_update(m_eacces_retry_timer, delay_ms);
        }
    }
    return true;
}

void TinexusOutput::request_frame_dump(const std::string& path) {
    m_pending_frame_dump_path = path;
    mark_overlay_dirty(true);
}

void TinexusOutput::publish_primary_display_state(const struct wlr_output* output) {
    try {
        tinexus::common::RuntimePaths::ensure_runtime_dir();
        const std::string run_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/display";

        auto write_file = [&](const std::string& path) {
            std::ostringstream df;
            if (!output) {
                df << "connector=none\nwidth=0\nheight=0\nrefresh_mhz=60000\nrefresh_hz=60.00\nmake=\nmodel=\n";
            } else {
                int32_t refresh_mhz = 60000;
                int mode_w = output->width;
                int mode_h = output->height;
                if (output->current_mode != nullptr) {
                    mode_w = output->current_mode->width;
                    mode_h = output->current_mode->height;
                    refresh_mhz = output->current_mode->refresh;
                } else if (output->refresh > 0) {
                    refresh_mhz = output->refresh;
                }
                double refresh_hz = refresh_mhz > 0 ? (static_cast<double>(refresh_mhz) / 1000.0) : 60.0;
                char hz_buf[32];
                std::snprintf(hz_buf, sizeof(hz_buf), "%.2f", refresh_hz);

                df << "connector=" << (output->name ? output->name : "unknown") << "\n";
                df << "width=" << mode_w << "\n";
                df << "height=" << mode_h << "\n";
                df << "refresh_mhz=" << refresh_mhz << "\n";
                df << "refresh_hz=" << hz_buf << "\n";
                df << "make=" << (output->make ? output->make : "") << "\n";
                df << "model=" << (output->model ? output->model : "") << "\n";
            }
            std::string write_err;
            if (!tinexus::common::write_file_atomic_locked(path, df.str(), &write_err, 0644)) {
                log::warn("OutputManager: Failed to atomically write '{}': {}", path, write_err);
            }
        };

        write_file(run_path);
    } catch (...) {}
}

bool TinexusOutput::initialize(bool start_enabled) {
    if (!wlr_output_init_render(m_output, m_allocator, m_renderer)) {
        log::error("OutputManager: Failed to initialize output renderer for '{}'", m_output->name);
        return false;
    }

    if (!start_enabled) {
        if (m_output->enabled) {
            disable();
        }
        struct wlr_output_mode* pref = wlr_output_preferred_mode(m_output);
        int32_t mode_w = pref ? pref->width : m_output->width;
        int32_t mode_h = pref ? pref->height : m_output->height;
        int32_t refresh_mhz = (pref && pref->refresh > 0) ? pref->refresh
                            : (m_output->refresh > 0 ? m_output->refresh : 60000);
        const std::string out_name = m_output->name ? m_output->name : "Unknown";
        OutputConfig cfg;
        cfg.name = out_name;
        cfg.width = mode_w;
        cfg.height = mode_h;
        cfg.refresh_rate_mhz = refresh_mhz;
        cfg.scale = m_output->scale > 0.0f ? m_output->scale : 1.0f;
        cfg.enabled = false;
        OutputManager::instance().add_output(cfg);
        log::info("OutputManager: Keeping output '{}' disabled per saved display profile (skipping initial enable)",
                  out_name);
        return true;
    }

    struct wlr_output_state state;
    wlr_output_state_init(&state);

    // Load saved display preferences: displays.toml is the single source of truth.
    // Only fall back to legacy top-level keys in settings.toml when displays.toml is empty.
    struct StartupDisplayPrefs {
        int width{0};
        int height{0};
        int refresh_mhz{0};
        float scale{1.0f};
        bool has_vrr{false};
        bool vrr_enabled{true};
    } prefs;
    {
        DisplayConfigStore store;
        const bool has_store = store.load() && !store.empty();
        if (has_store) {
            const std::string out_name = m_output->name ? m_output->name : "";
            const std::string out_id = DisplayConfigStore::make_stable_id(
                m_output->make ? m_output->make : "",
                m_output->model ? m_output->model : "",
                m_output->serial ? m_output->serial : "",
                out_name);
            if (const auto* entry = store.find_output_entry(out_id, out_name)) {
                if (entry->width > 0 && entry->height > 0) {
                    prefs.width = entry->width;
                    prefs.height = entry->height;
                }
                if (entry->refresh_mhz > 0) {
                    prefs.refresh_mhz = entry->refresh_mhz;
                }
                prefs.scale = std::clamp(entry->scale, 0.5f, 4.0f);
                prefs.has_vrr = true;
                prefs.vrr_enabled = entry->vrr;
            }
        } else {
            const auto legacy = DisplayConfigStore::load_legacy_settings(
                DisplayConfigStore::default_legacy_settings_path());
            if (legacy.present) {
                prefs.width = legacy.width;
                prefs.height = legacy.height;
                prefs.refresh_mhz = legacy.refresh_mhz;
                prefs.scale = std::clamp(legacy.scale, 0.5f, 4.0f);
                prefs.has_vrr = legacy.has_vrr;
                prefs.vrr_enabled = legacy.vrr_enabled;
            }
        }
    }

    struct wlr_output_mode* chosen_mode = nullptr;
    if (prefs.width > 0 && prefs.height > 0) {
        int32_t best_diff = INT32_MAX;
        struct wlr_output_mode* m = nullptr;
        wl_list_for_each(m, &m_output->modes, link) {
            if (m->width == prefs.width && m->height == prefs.height) {
                int32_t diff = (prefs.refresh_mhz > 0) ? std::abs(m->refresh - prefs.refresh_mhz) : 0;
                if (!chosen_mode || diff < best_diff) {
                    chosen_mode = m;
                    best_diff = diff;
                }
            }
        }
    }
    if (!chosen_mode) {
        chosen_mode = wlr_output_preferred_mode(m_output);
    }

    if (chosen_mode != nullptr) {
        log::info("OutputManager: Setting mode {}x{}@{}mHz for '{}'",
            chosen_mode->width, chosen_mode->height, chosen_mode->refresh, m_output->name);
        wlr_output_state_set_mode(&state, chosen_mode);
    } else if (prefs.width > 0 && prefs.height > 0) {
        wlr_output_state_set_custom_mode(&state, prefs.width, prefs.height,
                                         prefs.refresh_mhz > 0 ? prefs.refresh_mhz : 60000);
    } else {
        log::info("OutputManager: No preferred mode for '{}'. Setting custom mode 1280x720@60Hz.", m_output->name);
        wlr_output_state_set_custom_mode(&state, 1280, 720, 60000);
    }

    if (prefs.scale >= 0.5f && prefs.scale <= 4.0f) {
        wlr_output_state_set_scale(&state, prefs.scale);
    }

    wlr_output_state_set_enabled(&state, true);

    if (!wlr_output_commit_state(m_output, &state)) {
        log::error("OutputManager: Failed to commit saved/preferred output state for '{}', retrying preferred fallback", m_output->name);
        wlr_output_state_finish(&state);
        wlr_output_state_init(&state);
        if (struct wlr_output_mode* fb = wlr_output_preferred_mode(m_output)) {
            wlr_output_state_set_mode(&state, fb);
        }
        wlr_output_state_set_enabled(&state, true);
        if (!wlr_output_commit_state(m_output, &state)) {
            wlr_output_state_finish(&state);
            return false;
        }
    }

    wlr_output_state_finish(&state);
    log::info("OutputManager: Output '{}' successfully enabled.", m_output->name);

    const bool want_vrr = prefs.has_vrr ? prefs.vrr_enabled : true;
    if (m_output->adaptive_sync_supported &&
        ((want_vrr && m_output->adaptive_sync_status != WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED) ||
         (!want_vrr && m_output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED))) {
        struct wlr_output_state vrr_state;
        wlr_output_state_init(&vrr_state);
        wlr_output_state_set_adaptive_sync_enabled(&vrr_state, want_vrr);
        if (wlr_output_commit_state(m_output, &vrr_state)) {
            log::info("OutputManager: Adaptive sync (VRR) {} for '{}'", want_vrr ? "enabled" : "disabled", m_output->name);
        } else {
            log::debug("OutputManager: Adaptive sync state rejected for '{}'", m_output->name);
        }
        wlr_output_state_finish(&vrr_state);
    }

    struct wlr_output_mode* mode = m_output->current_mode ? m_output->current_mode : chosen_mode;

    int32_t refresh_mhz = 60000;
    int mode_w = m_output->width;
    int mode_h = m_output->height;
    if (m_output->current_mode != nullptr) {
        mode_w = m_output->current_mode->width;
        mode_h = m_output->current_mode->height;
        refresh_mhz = m_output->current_mode->refresh;
    } else if (m_output->refresh > 0) {
        refresh_mhz = m_output->refresh;
    } else if (mode != nullptr && mode->refresh > 0) {
        refresh_mhz = mode->refresh;
    }

    double refresh_hz = refresh_mhz > 0 ? (static_cast<double>(refresh_mhz) / 1000.0) : 60.0;
    uint32_t target_hz = static_cast<uint32_t>(std::round(refresh_hz));
    const std::string out_name = m_output->name ? m_output->name : "Unknown";
    if (target_hz > 0) {
        FrameScheduler::instance().set_output_refresh_rate(out_name, target_hz);
    }

    OutputConfig cfg;
    cfg.name = out_name;
    cfg.width = mode_w;
    cfg.height = mode_h;
    cfg.refresh_rate_mhz = refresh_mhz;
    cfg.scale = m_output->scale;
    cfg.enabled = true;
    OutputManager::instance().add_output(cfg);
    if (mode_w > 0) {
        WorkspaceManager::instance().set_viewport_width(static_cast<uint32_t>(mode_w));
    }

    if (OutputManager::instance().get_active_outputs().size() <= 1) {
        publish_primary_display_state(m_output);
    }

    return true;
}

void TinexusOutput::enable() {
    resume_after_session_reactivation();
}

void TinexusOutput::disable() {
    if (!m_output) return;
    set_mirror_source(nullptr);
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, false);
    wlr_output_commit_state(m_output, &state);
    wlr_output_state_finish(&state);
    sync_mirror_sw_cursor_lock();
}

void TinexusOutput::invalidate_backdrop_cache() {
    release_backdrop_resources();
    if (m_output) {
        if (m_scene) {
            if (struct wlr_scene_output* bd = wlr_scene_get_scene_output(m_scene, m_output)) {
                wlr_damage_ring_add_whole(&bd->damage_ring);
            }
        }
        BlurManager::instance().release_output_resources(m_output);
    }
    m_prev_blur_targets.clear();
    m_overlay_dirty = true;
}

void TinexusOutput::resume_after_session_reactivation() {
    if (!m_output) return;
    clear_eacces_pause_state(false);

    // Discard stale swapchain buffers before re-committing after suspend / VT switch
    release_backdrop_resources();
    BlurManager::instance().release_output_resources(m_output);

    struct wlr_output_state state;
    wlr_output_state_init(&state);
    if (m_output->current_mode) {
        wlr_output_state_set_mode(&state, m_output->current_mode);
    } else if (struct wlr_output_mode* mode = wlr_output_preferred_mode(m_output)) {
        wlr_output_state_set_mode(&state, mode);
    } else {
        wlr_output_state_set_custom_mode(&state, 1280, 720, 60000);
    }
    wlr_output_state_set_enabled(&state, true);
    if (!wlr_output_commit_state(m_output, &state)) {
        wlr_output_state_finish(&state);
        struct wlr_output_state retry;
        wlr_output_state_init(&retry);
        if (m_output->current_mode) {
            wlr_output_state_set_mode(&retry, m_output->current_mode);
        } else if (struct wlr_output_mode* mode = wlr_output_preferred_mode(m_output)) {
            wlr_output_state_set_mode(&retry, mode);
        }
        wlr_output_state_set_enabled(&retry, true);
        if (m_scene) {
            if (auto* bd_scene_out = wlr_scene_get_scene_output(m_scene, m_output)) {
                wlr_damage_ring_add_whole(&bd_scene_out->damage_ring);
                if (wlr_output_configure_primary_swapchain(m_output, &retry, &m_output->swapchain) && m_output->swapchain) {
                    struct wlr_scene_output_state_options s_opts{};
                    s_opts.swapchain = m_output->swapchain;
                    wlr_scene_output_build_state(bd_scene_out, &retry, &s_opts);
                } else {
                    wlr_scene_output_build_state(bd_scene_out, &retry, nullptr);
                }
            }
        }
        if (!wlr_output_commit_state(m_output, &retry)) {
            log::warn("OutputManager: Resume commit for '{}' deferred/failed; scheduling repaint",
                      m_output->name ? m_output->name : "unknown");
        }
        wlr_output_state_finish(&retry);
    } else {
        wlr_output_state_finish(&state);
    }

    if (m_scene) {
        if (auto* bd_scene_out = wlr_scene_get_scene_output(m_scene, m_output)) {
            wlr_damage_ring_add_whole(&bd_scene_out->damage_ring);
        }
    }
    sync_mirror_sw_cursor_lock();
    mark_overlay_dirty(true);
    wlr_output_schedule_frame(m_output);
}

bool TinexusOutput::apply_config_internal(const PendingDisplayConfig& cfg, bool allow_scene_buffer, bool* out_changed) {
    if (out_changed) *out_changed = false;
    if (!m_output) return false;

    const bool pure_night_light = (cfg.flags == (1 << 3));

    auto find_best_mode = [&]() -> struct wlr_output_mode* {
        struct wlr_output_mode* best = nullptr;
        int32_t best_diff = INT32_MAX;
        struct wlr_output_mode* m = nullptr;
        wl_list_for_each(m, &m_output->modes, link) {
            if (m->width == cfg.width && m->height == cfg.height) {
                int32_t diff = (cfg.refresh_mhz > 0) ? std::abs(m->refresh - cfg.refresh_mhz) : 0;
                if (!best || diff < best_diff) {
                    best = m;
                    best_diff = diff;
                }
            }
        }
        return best;
    };

    struct wlr_output_mode* selected_mode = nullptr;
    int32_t target_w = cfg.width;
    int32_t target_h = cfg.height;
    int32_t target_mhz = cfg.refresh_mhz;
    if ((cfg.flags & (1u << 0)) != 0 && cfg.width > 0 && cfg.height > 0) {
        selected_mode = find_best_mode();
        if (selected_mode) {
            target_w = selected_mode->width;
            target_h = selected_mode->height;
            target_mhz = selected_mode->refresh;
        }
    }

    bool needs_enable = false;
    const uint8_t diff_flags = output_config_diff_flags(
        m_output, cfg.flags, target_w, target_h, target_mhz,
        cfg.scale, cfg.vrr_enabled, cfg.transform, &needs_enable);

    // True no-op: when output is already enabled and every requested field
    // matches current hardware state, skip commit and preserve caches/blur FBOs.
    if (!pure_night_light && !needs_enable && diff_flags == 0) {
        return true;
    }

    if (!pure_night_light) {
        release_backdrop_resources();
        BlurManager::instance().release_output_resources(m_output);
    }

    if ((cfg.flags & (1 << 3)) != 0) {
        double g_gain = 1.0;
        double b_gain = 1.0;
        compute_night_light_gains(cfg.night_light, cfg.night_light_temp, g_gain, b_gain);
        m_night_light_enabled = cfg.night_light;
        m_night_light_temp = static_cast<uint16_t>(std::clamp(static_cast<int>(cfg.night_light_temp), 2700, 6500));
        m_night_light_g = static_cast<float>(g_gain);
        m_night_light_b = static_cast<float>(b_gain);
    }

    auto try_commit = [&](bool with_scene, bool override_vrr, bool force_vrr_val) -> bool {
        struct wlr_output_state state{};
        wlr_output_state_init(&state);
        if (needs_enable) {
            wlr_output_state_set_enabled(&state, true);
        }

        if ((diff_flags & (1u << 0)) != 0 && cfg.width > 0 && cfg.height > 0) {
            if (selected_mode) {
                log::info("[DisplayConfig] Selected hardware mode {}x{}@{}mHz (requested {}x{}@{}mHz)",
                          selected_mode->width, selected_mode->height, selected_mode->refresh,
                          cfg.width, cfg.height, cfg.refresh_mhz);
                wlr_output_state_set_mode(&state, selected_mode);
            } else {
                log::info("[DisplayConfig] Requesting custom mode {}x{}@{}mHz on '{}'",
                          cfg.width, cfg.height, cfg.refresh_mhz > 0 ? cfg.refresh_mhz : 60000,
                          m_output->name ? m_output->name : "Unknown");
                wlr_output_state_set_custom_mode(&state, cfg.width, cfg.height,
                                                 cfg.refresh_mhz > 0 ? cfg.refresh_mhz : 60000);
            }
        }

        if ((diff_flags & (1u << 1)) != 0 && cfg.scale >= 0.5f && cfg.scale <= 4.0f) {
            wlr_output_state_set_scale(&state, cfg.scale);
        }

        if ((diff_flags & (1u << 4)) != 0) {
            wlr_output_state_set_transform(&state, static_cast<enum wl_output_transform>(cfg.transform % 8));
        }

        if (m_output->adaptive_sync_supported) {
            if ((diff_flags & (1u << 2)) != 0) {
                wlr_output_state_set_adaptive_sync_enabled(&state, cfg.vrr_enabled);
            } else if (override_vrr) {
                wlr_output_state_set_adaptive_sync_enabled(&state, force_vrr_val);
            }
        }

        std::vector<uint16_t> gamma_table;
        if ((cfg.flags & (1 << 3)) != 0) {
            const size_t gamma_sz = wlr_output_get_gamma_size(m_output);
            if (gamma_sz > 1) {
                gamma_table.resize(gamma_sz * 3);
                double g_gain = 1.0;
                double b_gain = 1.0;
                compute_night_light_gains(cfg.night_light, cfg.night_light_temp, g_gain, b_gain);
                for (size_t i = 0; i < gamma_sz; ++i) {
                    double t = static_cast<double>(i) / static_cast<double>(gamma_sz - 1);
                    gamma_table[i] = static_cast<uint16_t>(std::clamp(t, 0.0, 1.0) * 65535.0);
                    gamma_table[gamma_sz + i] = static_cast<uint16_t>(std::clamp(t * g_gain, 0.0, 1.0) * 65535.0);
                    gamma_table[2 * gamma_sz + i] = static_cast<uint16_t>(std::clamp(t * b_gain, 0.0, 1.0) * 65535.0);
                }
                wlr_output_state_set_gamma_lut(&state, gamma_sz,
                                               gamma_table.data(),
                                               gamma_table.data() + gamma_sz,
                                               gamma_table.data() + 2 * gamma_sz);
            }
        }

        if (with_scene && m_scene) {
            if (struct wlr_scene_output* so = wlr_scene_get_scene_output(m_scene, m_output)) {
                wlr_damage_ring_add_whole(&so->damage_ring);
                if (wlr_output_configure_primary_swapchain(m_output, &state, &m_output->swapchain) && m_output->swapchain) {
                    struct wlr_scene_output_state_options s_opts{};
                    s_opts.swapchain = m_output->swapchain;
                    wlr_scene_output_build_state(so, &state, &s_opts);
                }
            }
        }

        const bool ok = wlr_output_test_state(m_output, &state) && wlr_output_commit_state(m_output, &state);
        wlr_output_state_finish(&state);
        return ok;
    };

    bool ok = false;
    if (pure_night_light) {
        const size_t gamma_sz = wlr_output_get_gamma_size(m_output);
        if (gamma_sz > 1) {
            ok = try_commit(false, false, false);
            if (!ok && allow_scene_buffer) {
                ok = try_commit(true, false, false);
            }
            m_night_light_hw_gamma = ok;
            if (!ok && m_night_light_enabled) {
                // Reset CRTC gamma LUT to linear identity before falling back to SW pass
                // so a previously programmed warm LUT never stacks with color-temp shader.
                struct wlr_output_state id_state{};
                wlr_output_state_init(&id_state);
                std::vector<uint16_t> id_lut(gamma_sz * 3);
                for (size_t i = 0; i < gamma_sz; ++i) {
                    const uint16_t v = static_cast<uint16_t>(
                        (static_cast<double>(i) / static_cast<double>(gamma_sz - 1)) * 65535.0);
                    id_lut[i] = v;
                    id_lut[gamma_sz + i] = v;
                    id_lut[2 * gamma_sz + i] = v;
                }
                wlr_output_state_set_gamma_lut(&id_state, gamma_sz,
                                               id_lut.data(),
                                               id_lut.data() + gamma_sz,
                                               id_lut.data() + 2 * gamma_sz);
                if (wlr_output_test_state(m_output, &id_state)) {
                    wlr_output_commit_state(m_output, &id_state);
                }
                wlr_output_state_finish(&id_state);
            }
        } else {
            m_night_light_hw_gamma = false;
        }
        if (!ok) {
            // Fall back cleanly to compositor color-temperature shader pass when CRTC GAMMA_LUT
            // is unsupported or rejected on this display driver.
            ok = true;
            m_overlay_dirty = true;
        }
    } else {
        ok = try_commit(allow_scene_buffer, false, false);
        if (!ok && allow_scene_buffer) {
            ok = try_commit(false, false, false);
        }
        if (!ok && (cfg.flags & (1 << 0)) != 0 && (cfg.flags & (1 << 2)) == 0 &&
            m_output->adaptive_sync_supported &&
            m_output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED) {
            ok = try_commit(allow_scene_buffer, true, false) || try_commit(false, true, false);
        }
        if ((cfg.flags & (1 << 3)) != 0) {
            m_night_light_hw_gamma = ok && (wlr_output_get_gamma_size(m_output) > 1);
        }
    }
    if (ok && m_scene) {
        if (struct wlr_scene_output* so = wlr_scene_get_scene_output(m_scene, m_output)) {
            wlr_damage_ring_add_whole(&so->damage_ring);
        }
    }
    if (ok && out_changed) {
        *out_changed = true;
    }
    return ok;
}

bool TinexusOutput::request_display_config(int32_t width,
                                           int32_t height,
                                           int32_t refresh_mhz,
                                           float scale,
                                           bool vrr_enabled,
                                           bool night_light,
                                           uint8_t flags,
                                           std::function<void(bool)> on_applied,
                                           uint16_t night_light_temp,
                                           uint8_t transform) {
    if (!m_output) return false;

    PendingDisplayConfig cfg{};
    cfg.active = true;
    cfg.width = width;
    cfg.height = height;
    cfg.refresh_mhz = refresh_mhz;
    cfg.scale = scale;
    cfg.vrr_enabled = vrr_enabled;
    cfg.night_light = night_light;
    cfg.flags = flags;
    cfg.night_light_temp = night_light_temp;
    cfg.transform = static_cast<uint8_t>(transform % 8);
    cfg.retries_left = 8;
    cfg.on_applied = std::move(on_applied);

    // Coalesce pure Planckian night-light temperature updates onto the next frame()
    // so at most one deterministic CRTC GAMMA_LUT / shader commit runs per vblank.
    if (flags == (1 << 3) && m_output->enabled) {
        if (m_pending_config.active) {
            m_pending_config.night_light = night_light;
            m_pending_config.night_light_temp = night_light_temp;
            m_pending_config.flags |= (1 << 3);
            if (cfg.on_applied) {
                m_pending_config.on_applied = std::move(cfg.on_applied);
            }
        } else {
            m_pending_config = std::move(cfg);
        }
        m_overlay_dirty = true;
        wlr_output_schedule_frame(m_output);
        return true;
    }

    // If this request is a pure no-op and no other config commit is pending,
    // succeed immediately without queuing a deferred commit or touching DRM.
    if (flags != (1u << 3) && m_output->enabled && !m_pending_config.active) {
        int32_t target_w = cfg.width;
        int32_t target_h = cfg.height;
        int32_t target_mhz = cfg.refresh_mhz;
        if ((cfg.flags & (1u << 0)) != 0 && cfg.width > 0 && cfg.height > 0) {
            struct wlr_output_mode* best = nullptr;
            int32_t best_diff = INT32_MAX;
            struct wlr_output_mode* m = nullptr;
            wl_list_for_each(m, &m_output->modes, link) {
                if (m->width == cfg.width && m->height == cfg.height) {
                    int32_t diff = (cfg.refresh_mhz > 0) ? std::abs(m->refresh - cfg.refresh_mhz) : 0;
                    if (!best || diff < best_diff) {
                        best = m;
                        best_diff = diff;
                    }
                }
            }
            if (best) {
                target_w = best->width;
                target_h = best->height;
                target_mhz = best->refresh;
            }
        }
        bool needs_enable = false;
        const uint8_t diff_flags = output_config_diff_flags(
            m_output, cfg.flags, target_w, target_h, target_mhz,
            cfg.scale, cfg.vrr_enabled, cfg.transform, &needs_enable);
        if (!needs_enable && diff_flags == 0) {
            if (cfg.on_applied) cfg.on_applied(true);
            return true;
        }
    }

    // If a DRM page-flip is already in-flight, defer atomic KMS mode commit to next frame()
    // so DRM never rejects with -EBUSY.
    if (m_output->enabled && !m_output->frame_pending) {
        bool changed = false;
        if (apply_config_internal(cfg, true, &changed)) {
            if (cfg.on_applied) cfg.on_applied(true);
            if (changed) {
                mark_overlay_dirty(true);
                wlr_output_schedule_frame(m_output);
            }
            return true;
        }
    }

    m_pending_config = std::move(cfg);
    m_overlay_dirty = true;
    wlr_output_schedule_frame(m_output);
    return true;
}

void TinexusOutput::set_mirror_source(TinexusOutput* source) noexcept {
    if (source == this) source = nullptr;
    if (m_mirror_source != source) {
        if (m_mirror_source) {
            m_mirror_source->remove_mirror_dependent();
        }
        m_mirror_source = source;
        if (m_mirror_source) {
            m_mirror_source->add_mirror_dependent();
            if (m_delegate && m_delegate->is_session_locked()) {
                m_mirror_source->invalidate_unlocked_composed_buffer();
            }
        }
        sync_mirror_sw_cursor_lock();
        m_overlay_dirty = true;
        if (m_output && m_output->enabled) {
            wlr_output_schedule_frame(m_output);
        }
    }
}

void TinexusOutput::frame() {
    if (!m_scene || !m_output) return;
    if (m_commit_paused_eacces || (m_delegate && !m_delegate->is_session_active())) return;

    struct wlr_scene_output* bd_scene_out = wlr_scene_get_scene_output(m_scene, m_output);
    if (!bd_scene_out) {
        return;
    }

    // Apply any pending display configuration (mode, scale, transform, VRR) BEFORE
    // entering the Mirror early-return branch so simultaneous mode+mirror updates apply.
    if (m_pending_config.active) {
        PendingDisplayConfig cfg = std::move(m_pending_config);
        m_pending_config = PendingDisplayConfig{};
        const bool ok = apply_config_internal(cfg, true);
        if (!ok && m_output->frame_pending && cfg.retries_left > 0) {
            --cfg.retries_left;
            m_pending_config = std::move(cfg);
            wlr_output_schedule_frame(m_output);
        } else {
            if (cfg.on_applied) {
                cfg.on_applied(ok);
            }
            constexpr uint8_t kLayoutConfigFlags = (1u << 0) | (1u << 1) | (1u << 4);
            if (ok && m_delegate && (cfg.flags & kLayoutConfigFlags) != 0) {
                m_delegate->on_output_config_applied(m_output, cfg.flags);
            }
        }
        wlr_damage_ring_add_whole(&bd_scene_out->damage_ring);
        m_overlay_dirty = true;
    }

    // Decision 4: Aspect-ratio preserving letterbox mirror when source output differs in shape.
    // Security invariant (Audit A): check session lock BEFORE touching any source buffer.
    // When locked, never fall back to last_backdrop_buffer() or to the desktop scene commit;
    // render opaque black + lock surface (or a composed buffer captured strictly while locked).
    if (m_mirror_source && m_mirror_source->get_wlr_output()) {
        struct wlr_output* src_out = m_mirror_source->get_wlr_output();
        const bool locked = (m_delegate && m_delegate->is_session_locked());
        if (locked) {
            if (m_output->frame_pending) {
                // Pending flip will trigger the next frame callback automatically;
                // avoid re-scheduling inside frame() (prevents event-loop busy-spin).
                m_overlay_dirty = true;
                return;
            }
            if (wlr_output_configure_primary_swapchain(m_output, nullptr, &m_output->swapchain) && m_output->swapchain) {
                if (struct wlr_buffer* dst_buf = wlr_swapchain_acquire(m_output->swapchain)) {
                    struct wlr_buffer* src_locked_buf =
                        (src_out && src_out->enabled && m_mirror_source->last_composed_was_locked())
                            ? m_mirror_source->last_composed_buffer()
                            : nullptr;
                    struct wlr_texture* src_tex = src_locked_buf
                        ? wlr_texture_from_buffer(m_renderer, src_locked_buf)
                        : nullptr;
                    struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_renderer, dst_buf, nullptr);
                    if (pass) {
                        struct wlr_render_rect_options bg{};
                        bg.box = {0, 0, dst_buf->width, dst_buf->height};
                        bg.color = {0.0f, 0.0f, 0.0f, 1.0f};
                        bg.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                        wlr_render_pass_add_rect(pass, &bg);
                        if (src_tex && src_locked_buf) {
                            const auto lb = DisplayConfigStore::compute_mirror_letterbox(
                                src_locked_buf->width, src_locked_buf->height, dst_buf->width, dst_buf->height);
                            struct wlr_render_texture_options opts{};
                            opts.texture = src_tex;
                            opts.dst_box = {lb.x, lb.y, lb.width, lb.height};
                            opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                            opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                            wlr_render_pass_add_texture(pass, &opts);
                        } else if (m_delegate) {
                            m_delegate->render_output_lock_surfaces(m_output, pass, dst_buf->width, dst_buf->height);
                        }
                        // Cursor is rendered inside the mirror source's composed frame (both
                        // outputs lock software cursors while mirroring so no unscaled HW or
                        // duplicate SW cursor is drawn on the mirrored output).
                        wlr_render_pass_submit(pass);
                    }
                    if (src_tex) wlr_texture_destroy(src_tex);
                    if (!m_pending_frame_dump_path.empty()) {
                        write_buffer_to_ppm_atomic(m_renderer, dst_buf, m_pending_frame_dump_path);
                        m_pending_frame_dump_path.clear();
                    }
                    struct wlr_output_state out_state{};
                    wlr_output_state_init(&out_state);
                    prepare_frame_flip_state(m_output, &out_state, dst_buf);
                    errno = 0;
                    const bool ok = wlr_output_commit_state(m_output, &out_state);
                    const int commit_err = ok ? 0 : errno;
                    wlr_output_state_finish(&out_state);
                    wlr_buffer_unlock(dst_buf);
                    if (ok) {
                        clear_eacces_pause_state(true);
                        struct timespec now{};
                        clock_gettime(CLOCK_MONOTONIC, &now);
                        wlr_scene_output_send_frame_done(bd_scene_out, &now);
                    } else if (!pause_commits_if_drm_master_lost(commit_err)) {
                        m_overlay_dirty = true;
                        wlr_output_schedule_frame(m_output);
                    }
                }
            }
            return;
        }
        struct wlr_buffer* src_buf = m_mirror_source->last_composed_buffer();
        if (m_output->frame_pending) {
            m_overlay_dirty = true;
            return;
        }
        if (!src_out || !src_out->enabled || !src_buf) {
            // Do not busy-spin scheduling this output inside frame(). Wake the
            // mirror source once if enabled; on_mirror_source_committed() will
            // schedule this output as soon as a composed buffer is ready.
            m_overlay_dirty = true;
            if (src_out && src_out->enabled && !src_buf) {
                m_mirror_source->mark_overlay_dirty(true);
            }
            return;
        }
        if (wlr_output_configure_primary_swapchain(m_output, nullptr, &m_output->swapchain) && m_output->swapchain) {
            if (struct wlr_buffer* dst_buf = wlr_swapchain_acquire(m_output->swapchain)) {
                struct wlr_texture* src_tex = wlr_texture_from_buffer(m_renderer, src_buf);
                struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_renderer, dst_buf, nullptr);
                if (pass) {
                    struct wlr_render_rect_options bg{};
                    bg.box = {0, 0, dst_buf->width, dst_buf->height};
                    bg.color = {0.0f, 0.0f, 0.0f, 1.0f};
                    bg.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                    wlr_render_pass_add_rect(pass, &bg);
                    if (src_tex) {
                        const auto lb = DisplayConfigStore::compute_mirror_letterbox(
                            src_buf->width, src_buf->height, dst_buf->width, dst_buf->height);
                        struct wlr_render_texture_options opts{};
                        opts.texture = src_tex;
                        opts.dst_box = {lb.x, lb.y, lb.width, lb.height};
                        opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                        opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                        wlr_render_pass_add_texture(pass, &opts);
                    }
                    // Cursor is already baked into src_buf at exact source coordinates.
                    wlr_render_pass_submit(pass);
                }
                if (src_tex) wlr_texture_destroy(src_tex);
                if (!m_pending_frame_dump_path.empty()) {
                    write_buffer_to_ppm_atomic(m_renderer, dst_buf, m_pending_frame_dump_path);
                    m_pending_frame_dump_path.clear();
                }
                struct wlr_output_state out_state{};
                wlr_output_state_init(&out_state);
                prepare_frame_flip_state(m_output, &out_state, dst_buf);
                errno = 0;
                const bool ok = wlr_output_commit_state(m_output, &out_state);
                const int commit_err = ok ? 0 : errno;
                wlr_output_state_finish(&out_state);
                wlr_buffer_unlock(dst_buf);
                if (ok) {
                    clear_eacces_pause_state(true);
                    struct timespec now{};
                    clock_gettime(CLOCK_MONOTONIC, &now);
                    wlr_scene_output_send_frame_done(bd_scene_out, &now);
                } else if (!pause_commits_if_drm_master_lost(commit_err)) {
                    m_overlay_dirty = true;
                    wlr_output_schedule_frame(m_output);
                }
            }
        }
        return;
    }

    const bool has_anims = AnimationManager::instance().has_active_animations() ||
                           WorkspaceManager::instance().has_active_animation() ||
                           (m_delegate && m_delegate->has_active_overlay_animations());
    const bool bd_needs_frame = wlr_scene_output_needs_frame(bd_scene_out);
    struct wlr_scene* pre_ov_scene = m_delegate ? m_delegate->get_overlay_scene() : m_composite_info.overlay_scene;
    struct wlr_scene_output* pre_ov_scene_out = pre_ov_scene ? wlr_scene_get_scene_output(pre_ov_scene, m_output) : nullptr;
    const bool ov_needs_frame = pre_ov_scene_out && wlr_scene_output_needs_frame(pre_ov_scene_out);
    const bool ov_dirty = m_overlay_dirty;
    m_overlay_dirty = false;

    if (!has_anims && !bd_needs_frame && !ov_needs_frame && !ov_dirty) {
        m_last_frame_time = {0, 0};
        if (m_delegate) {
            m_delegate->reset_global_anim_clock();
        }
        return;
    }

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    if (has_anims) {
        const double first_frame_dt = (m_output && m_output->refresh > 0)
            ? std::clamp(1000.0 / static_cast<double>(m_output->refresh), 1.0 / 240.0, 1.0 / 60.0)
            : (1.0 / 60.0);
        if (m_delegate) {
            m_delegate->step_global_animations(now, first_frame_dt);
        } else {
            double dt = first_frame_dt;
            if (m_last_frame_time.tv_sec != 0 || m_last_frame_time.tv_nsec != 0) {
                dt = static_cast<double>(now.tv_sec - m_last_frame_time.tv_sec) +
                     static_cast<double>(now.tv_nsec - m_last_frame_time.tv_nsec) / 1e9;
                dt = std::clamp(dt, 0.0, 0.05);
            }
            if (dt > 0.0) {
                if (AnimationManager::instance().has_active_animations()) {
                    AnimationManager::instance().tick(dt);
                }
                if (WorkspaceManager::instance().has_active_animation()) {
                    WorkspaceManager::instance().tick_animation(dt);
                }
            }
        }
    } else if (m_delegate) {
        m_delegate->reset_global_anim_clock();
    }
    m_last_frame_time = now;

    if (m_delegate) {
        m_delegate->query_output_composite_info(m_output, m_composite_info);
    } else {
        m_composite_info = OutputCompositeInfo{};
    }

    const bool need_sw_night_light = m_night_light_enabled && !m_night_light_hw_gamma;
    const bool need_mirror_capture = (m_mirror_dependents > 0);
    const bool fullscreen_scanout_bypass = !need_mirror_capture &&
        (m_composite_info.fullscreen_active && !m_composite_info.has_visible_overlay && !m_composite_info.has_modal_overlay && !need_sw_night_light);
    const bool need_composite = !fullscreen_scanout_bypass &&
                                (need_mirror_capture || m_composite_info.has_visible_overlay || !m_composite_info.blur_targets.empty() || need_sw_night_light) &&
                                m_composite_info.overlay_scene != nullptr;

    if (!need_composite) {
        if (m_was_compositing) {
            wlr_damage_ring_add_whole(&bd_scene_out->damage_ring);
            release_backdrop_resources();
            m_was_compositing = false;
        }
        if (!m_pending_frame_dump_path.empty()) {
            struct wlr_output_state dump_state{};
            wlr_output_state_init(&dump_state);
            if (wlr_scene_output_build_state(bd_scene_out, &dump_state, nullptr) && dump_state.buffer) {
                write_buffer_to_ppm_atomic(m_renderer, dump_state.buffer, m_pending_frame_dump_path);
                m_pending_frame_dump_path.clear();
                wlr_output_commit_state(m_output, &dump_state);
            }
            wlr_output_state_finish(&dump_state);
        } else {
            errno = 0;
            if (!wlr_scene_output_commit(bd_scene_out, nullptr)) {
                const int commit_err = errno;
                if (pause_commits_if_drm_master_lost(commit_err)) {
                    return;
                }
                log::error("OutputManager: Failed to commit scene output for '{}'", m_output->name);
            } else {
                clear_eacces_pause_state(true);
                static bool first_commit_logged = false;
                if (!first_commit_logged) {
                    log::info("OutputManager: First successful scene output commit on '{}'", m_output->name);
                    first_commit_logged = true;
                }
            }
        }
        wlr_scene_output_send_frame_done(bd_scene_out, &now);
        if (m_composite_info.overlay_scene) {
            if (auto* ov_so = wlr_scene_get_scene_output(m_composite_info.overlay_scene, m_output)) {
                wlr_scene_output_send_frame_done(ov_so, &now);
            }
        }
    } else {
        m_was_compositing = true;
        bool committed = false;

        // 1. Update clean unblurred backdrop swapchain only if backdrop changed or resized
        const bool backdrop_resized = !m_last_backdrop_buffer ||
            m_last_backdrop_buffer->width != m_output->width ||
            m_last_backdrop_buffer->height != m_output->height;
        const bool rects_changed = blur_rects_differ(m_prev_blur_targets, m_composite_info.blur_targets);

        if (bd_needs_frame || backdrop_resized) {
            if (m_last_backdrop_buffer &&
                (m_last_backdrop_buffer->width != m_output->width ||
                 m_last_backdrop_buffer->height != m_output->height)) {
                release_backdrop_resources();
                wlr_damage_ring_add_whole(&bd_scene_out->damage_ring);
            }

            if (wlr_output_configure_primary_swapchain(m_output, nullptr, &m_backdrop_swapchain) && m_backdrop_swapchain) {
                struct wlr_output_state bd_state{};
                wlr_output_state_init(&bd_state);
                struct wlr_scene_output_state_options bd_opts{};
                bd_opts.swapchain = m_backdrop_swapchain;

                if (wlr_scene_output_build_state(bd_scene_out, &bd_state, &bd_opts) && bd_state.buffer) {
                    if (m_last_backdrop_buffer) {
                        wlr_buffer_unlock(m_last_backdrop_buffer);
                        m_last_backdrop_buffer = nullptr;
                    }
                    m_last_backdrop_buffer = wlr_buffer_lock(bd_state.buffer);

                    // Expand backdrop damage ring rects by blur kernel radius (~24px) where touching blur surfaces
                    pixman_region32_t expanded_blur_dmg;
                    pixman_region32_init(&expanded_blur_dmg);
                    bool intersects_blur = backdrop_resized;
                    const float scale = m_output->scale > 0.0f ? m_output->scale : 1.0f;
                    const int32_t pad_px = static_cast<int32_t>(std::ceil(static_cast<float>(BlurManager::instance().config().radius) * scale));
                    if (!backdrop_resized && (bd_state.committed & WLR_OUTPUT_STATE_DAMAGE) && !m_composite_info.blur_targets.empty()) {
                        BlurManager::expand_damage_near_blur(&bd_state.damage,
                                                             m_composite_info.blur_targets,
                                                             pad_px,
                                                             &expanded_blur_dmg,
                                                             &intersects_blur);
                        if (intersects_blur && pixman_region32_not_empty(&expanded_blur_dmg)) {
                            wlr_damage_ring_add(&bd_scene_out->damage_ring, &expanded_blur_dmg);
                        }
                    } else if (!m_composite_info.blur_targets.empty()) {
                        intersects_blur = true;
                    }
                    pixman_region32_fini(&expanded_blur_dmg);

                    if (m_composite_info.blur_targets.empty()) {
                        BlurManager::instance().invalidate_output(m_output);
                        m_backdrop_blur_stale = false;
                    } else if (intersects_blur) {
                        BlurManager::instance().invalidate_output(m_output);
                        if (wlr_renderer_is_gles2(m_renderer)) {
                            BlurManager::instance().prepare_output_blur(
                                m_output, m_renderer, m_last_backdrop_buffer,
                                true, m_composite_info.blur_targets);
                        }
                        m_backdrop_blur_stale = false;
                    } else {
                        const bool was_stale = m_backdrop_blur_stale;
                        m_backdrop_blur_stale = true;
                        if (wlr_renderer_is_gles2(m_renderer)) {
                            const bool dirty = was_stale && rects_changed;
                            if (BlurManager::instance().prepare_output_blur(
                                    m_output, m_renderer, m_last_backdrop_buffer,
                                    dirty, m_composite_info.blur_targets) && dirty) {
                                m_backdrop_blur_stale = false;
                            }
                        }
                    }
                }
                wlr_output_state_finish(&bd_state);
            }
        } else if (wlr_renderer_is_gles2(m_renderer) && !m_composite_info.blur_targets.empty() && m_last_backdrop_buffer) {
            if (rects_changed) {
                const bool dirty = m_backdrop_blur_stale;
                if (BlurManager::instance().prepare_output_blur(
                        m_output, m_renderer, m_last_backdrop_buffer, dirty, m_composite_info.blur_targets) && dirty) {
                    m_backdrop_blur_stale = false;
                }
            }
        }
        m_prev_blur_targets = m_composite_info.blur_targets;

        // 2. Compose Final Frame onto Output Primary Swapchain
        struct wlr_buffer* out_buffer = nullptr;
        if (m_last_backdrop_buffer &&
            wlr_output_configure_primary_swapchain(m_output, nullptr, &m_output->swapchain) &&
            m_output->swapchain) {
            out_buffer = wlr_swapchain_acquire(m_output->swapchain);
        }

        if (out_buffer && m_last_backdrop_buffer) {
            // Pass 2a: Blit cached clean backdrop into out_buffer
            struct wlr_texture* bd_tex = wlr_texture_from_buffer(m_renderer, m_last_backdrop_buffer);
            struct wlr_render_pass* bd_pass = wlr_renderer_begin_buffer_pass(m_renderer, out_buffer, nullptr);
            if (bd_pass && bd_tex) {
                struct wlr_render_texture_options opts{};
                opts.texture = bd_tex;
                opts.dst_box = {0, 0, out_buffer->width, out_buffer->height};
                opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                wlr_render_pass_add_texture(bd_pass, &opts);
                wlr_render_pass_submit(bd_pass);
            } else if (bd_pass) {
                wlr_render_pass_submit(bd_pass);
            }
            if (bd_tex) {
                wlr_texture_destroy(bd_tex);
            }

            // Pass 2b: GLES2 Dual-Kawase Vibrancy + Dithered SDF Blur (or no-op on Pixman)
            bool gles2_blurred = false;
            if (wlr_renderer_is_gles2(m_renderer) && !m_composite_info.blur_targets.empty()) {
                gles2_blurred = BlurManager::instance().composite_output_blur(
                    m_output, m_renderer, out_buffer, m_composite_info.blur_targets);
            }

            // Pass 2b.5: Design (b) compositor-drawn live window preview textures (strictly under ov_scene chrome)
            bool drew_live_previews = false;
            if (m_delegate) {
                drew_live_previews = m_delegate->render_output_live_previews(m_output, m_renderer, out_buffer, now);
            }
            (void)drew_live_previews;

            // Pass 2c: Draw overlays (Snap Preview Pixman fallback, TopBar, Dock, Launcher, Popups, Cursors)
            OverlayRenderCtx ov_ctx{};
            struct wlr_scene_output* ov_scene_out = wlr_scene_get_scene_output(m_composite_info.overlay_scene, m_output);
            struct wlr_render_pass* ov_pass = wlr_renderer_begin_buffer_pass(m_renderer, out_buffer, nullptr);
            if (ov_pass) {
                // Decision 2 (security invariant): in composite mode, wlr_scene_output_for_each_buffer
                // skips wlr_scene_rect nodes, so draw an explicit opaque black cover behind lock surfaces
                // whenever locked. Guarantees zero desktop leakage across every output and crash/hotplug.
                if (m_composite_info.is_locked) {
                    struct wlr_render_rect_options lock_bg{};
                    lock_bg.box = {0, 0, out_buffer->width, out_buffer->height};
                    lock_bg.color = {0.0f, 0.0f, 0.0f, 1.0f};
                    lock_bg.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                    wlr_render_pass_add_rect(ov_pass, &lock_bg);
                }
                if (!gles2_blurred && m_composite_info.has_snap_preview &&
                    m_composite_info.snap_preview_box.width > 0 && m_composite_info.snap_preview_box.height > 0) {
                    // Graceful Pixman fallback: clean frosted translucent tint + border
                    const auto& sb = m_composite_info.snap_preview_box;
                    const float a = std::clamp(sb.opacity, 0.0f, 1.0f);
                    struct wlr_render_rect_options fill_opts{};
                    fill_opts.box = {sb.x, sb.y, sb.width, sb.height};
                    fill_opts.color = {0.32f * 0.24f * a, 0.56f * 0.24f * a, 0.88f * 0.24f * a, 0.24f * a};
                    fill_opts.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                    wlr_render_pass_add_rect(ov_pass, &fill_opts);

                    struct wlr_render_rect_options border_opts{};
                    border_opts.color = {0.82f * 0.50f * a, 0.91f * 0.50f * a, 1.0f * 0.50f * a, 0.50f * a};
                    border_opts.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                    border_opts.box = {sb.x, sb.y, sb.width, 2};
                    wlr_render_pass_add_rect(ov_pass, &border_opts);
                    border_opts.box = {sb.x, sb.y + sb.height - 2, sb.width, 2};
                    wlr_render_pass_add_rect(ov_pass, &border_opts);
                    border_opts.box = {sb.x, sb.y, 2, sb.height};
                    wlr_render_pass_add_rect(ov_pass, &border_opts);
                    border_opts.box = {sb.x + sb.width - 2, sb.y, 2, sb.height};
                    wlr_render_pass_add_rect(ov_pass, &border_opts);
                }

                if (ov_scene_out) {
                    ov_ctx.output = m_output;
                    ov_ctx.pass = ov_pass;
                    ov_ctx.skip_tree = nullptr;
                    ov_ctx.out_box = {ov_scene_out->x, ov_scene_out->y, 0, 0};
                    ov_ctx.fb_w = out_buffer->width;
                    ov_ctx.fb_h = out_buffer->height;
                    if (!m_composite_info.is_locked) {
                        wlr_scene_output_for_each_buffer(ov_scene_out, draw_overlay_buffer_cb, &ov_ctx);
                    } else if (m_delegate) {
                        m_delegate->render_output_lock_surfaces(m_output, ov_pass, out_buffer->width, out_buffer->height);
                        // Also draw authorized legacy layer-shell lock surface if active (greeter/fallback)
                        wlr_scene_output_for_each_buffer(ov_scene_out, draw_overlay_buffer_cb, &ov_ctx);
                    }
                }

                wlr_output_add_software_cursors_to_render_pass(m_output, ov_pass, nullptr);
                if (need_sw_night_light && !wlr_renderer_is_gles2(m_renderer)) {
                    const float warmth = std::clamp(1.0f - m_night_light_b, 0.0f, 0.85f);
                    const float a = 0.24f * warmth;
                    struct wlr_render_rect_options nl_rect{};
                    nl_rect.box = {0, 0, out_buffer->width, out_buffer->height};
                    nl_rect.color = {1.0f * a, 0.62f * a, 0.22f * a, a};
                    nl_rect.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                    wlr_render_pass_add_rect(ov_pass, &nl_rect);
                }
                wlr_render_pass_submit(ov_pass);
            }
            if (need_sw_night_light && wlr_renderer_is_gles2(m_renderer)) {
                BlurManager::instance().apply_color_temperature(
                    m_output, m_renderer, out_buffer, m_night_light_g, m_night_light_b);
            }
            for (auto* tex : ov_ctx.drawn_textures) {
                if (tex) {
                    wlr_texture_destroy(tex);
                }
            }
            ov_ctx.drawn_textures.clear();

            int commit_errno = 0;
            if (m_output->frame_pending) {
                // Skip competing atomic commit while a page-flip is already in-flight (-EBUSY).
                m_overlay_dirty = true;
                wlr_output_schedule_frame(m_output);
            } else {
                if (!m_pending_frame_dump_path.empty()) {
                    write_buffer_to_ppm_atomic(m_renderer, out_buffer, m_pending_frame_dump_path);
                    m_pending_frame_dump_path.clear();
                }
                struct wlr_output_state out_state{};
                wlr_output_state_init(&out_state);
                prepare_frame_flip_state(m_output, &out_state, out_buffer);
                errno = 0;
                if (wlr_output_commit_state(m_output, &out_state)) {
                    committed = true;
                    clear_eacces_pause_state(true);
                } else {
                    commit_errno = errno;
                    if (!pause_commits_if_drm_master_lost(commit_errno)) {
                        log::warn("OutputManager: Composite frame commit failed on '{}' (pending={}, buf={}x{}, errno={}) — {}",
                                  m_output->name ? m_output->name : "unknown",
                                  m_output->frame_pending,
                                  out_buffer->width, out_buffer->height, commit_errno,
                                  commit_errno == EBUSY ? "deferring retry to next frame" : "falling back to scene commit");
                    }
                }
                wlr_output_state_finish(&out_state);
            }
            if (m_mirror_dependents > 0 && committed) {
                if (m_last_composed_buffer) {
                    wlr_buffer_unlock(m_last_composed_buffer);
                    m_last_composed_buffer = nullptr;
                }
                m_last_composed_buffer = wlr_buffer_lock(out_buffer);
                m_last_composed_was_locked = m_composite_info.is_locked;
                if (m_delegate) {
                    m_delegate->on_mirror_source_committed(m_output);
                }
            }
            wlr_buffer_unlock(out_buffer);

            if (committed) {
                wlr_scene_output_send_frame_done(bd_scene_out, &now);
                if (ov_scene_out) {
                    wlr_scene_output_send_frame_done(ov_scene_out, &now);
                }
            } else if (m_commit_paused_eacces) {
                return;
            } else if (commit_errno == EBUSY) {
                // Retry on the next frame instead of immediately issuing a second
                // DRM atomic commit (which triggers a duplicate EBUSY and drops overlays).
                m_overlay_dirty = true;
                wlr_output_schedule_frame(m_output);
            } else if (!m_output->frame_pending) {
                errno = 0;
                if (!wlr_scene_output_commit(bd_scene_out, nullptr)) {
                    if (pause_commits_if_drm_master_lost(errno)) {
                        return;
                    }
                } else {
                    clear_eacces_pause_state(true);
                }
                wlr_scene_output_send_frame_done(bd_scene_out, &now);
                if (ov_scene_out) {
                    wlr_scene_output_send_frame_done(ov_scene_out, &now);
                }
            }
        } else {
            if (out_buffer) wlr_buffer_unlock(out_buffer);
            wlr_scene_output_commit(bd_scene_out, nullptr);
            wlr_scene_output_send_frame_done(bd_scene_out, &now);
            if (m_composite_info.overlay_scene) {
                if (auto* ov_so = wlr_scene_get_scene_output(m_composite_info.overlay_scene, m_output)) {
                    wlr_scene_output_send_frame_done(ov_so, &now);
                }
            }
        }
    }

    if (!m_commit_paused_eacces &&
        (AnimationManager::instance().has_active_animations() ||
         WorkspaceManager::instance().has_active_animation() ||
         (m_delegate && m_delegate->has_active_overlay_animations()))) {
        wlr_output_schedule_frame(m_output);
    }
}

void TinexusOutput::handle_frame(struct wl_listener* listener, void* data) {
    (void)data;
    TinexusOutput* self = wl_container_of(listener, self, m_frame_listener);
    self->frame();
}

void TinexusOutput::handle_request_state(struct wl_listener* listener, void* data) {
    TinexusOutput* self = wl_container_of(listener, self, m_request_state_listener);
    auto* event = static_cast<struct wlr_output_event_request_state*>(data);
    if (!self->m_output || self->m_commit_paused_eacces ||
        (self->m_delegate && !self->m_delegate->is_session_active())) {
        return;
    }
    errno = 0;
    if (!wlr_output_commit_state(self->m_output, event->state)) {
        self->pause_commits_if_drm_master_lost(errno);
    } else {
        self->clear_eacces_pause_state(true);
    }
}

void TinexusOutput::handle_destroy(struct wl_listener* listener, void* data) {
    (void)data;
    TinexusOutput* self = wl_container_of(listener, self, m_destroy_listener);
    self->cancel_eacces_retry_timer();
    const std::string out_name = (self->m_output && self->m_output->name) ? self->m_output->name : "";
    log::info("OutputManager: Output '{}' destroyed", out_name.empty() ? "unknown" : out_name);

    if (self->m_mirror_source) {
        self->m_mirror_source->remove_mirror_dependent();
        self->m_mirror_source = nullptr;
    }
    self->release_mirror_sw_cursor_lock();
    self->release_backdrop_resources();
    if (self->m_output) {
        BlurManager::instance().release_output_resources(self->m_output);
    }

    if (!out_name.empty()) {
        OutputManager::instance().remove_output(out_name);
        FrameScheduler::instance().remove_output_refresh_rate(out_name);
    }

    if (self->m_frame_listener.link.next) {
        wl_list_remove(&self->m_frame_listener.link);
        self->m_frame_listener.link.next = nullptr;
    }
    if (self->m_request_state_listener.link.next) {
        wl_list_remove(&self->m_request_state_listener.link);
        self->m_request_state_listener.link.next = nullptr;
    }
    if (self->m_destroy_listener.link.next) {
        wl_list_remove(&self->m_destroy_listener.link);
        self->m_destroy_listener.link.next = nullptr;
    }

    auto cb = std::move(self->m_destroy_callback);
    if (cb) {
        cb(self);
    }
}

} // namespace tinexus::comp
