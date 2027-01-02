// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-wallpaper (Milestones 1, 3, 4, 5, 7 — Final)
// ============================================================================
// Pure C++20 Wayland LAYER_BACKGROUND daemon.
//
// Milestone 1: Per-output surface map — wl_output + wp_fractional_scale_v1
// Milestone 3: D-Bus event loop — poll(wayland + dbus, -1)
// Milestone 4: CPU cross-fade — dual-buffer ping-pong via timerfd at 60fps
// Milestone 5: Dynamic solar schedule — .twallpaper + timerfd CLOCK_REALTIME
// Milestone 7: WALLPAPER_STATUS_QUERY → WallpaperStatusPayload response
// ============================================================================

#include "wallpaper/wallpaper_provider.hpp"
#include "wallpaper/solar_schedule.hpp"
#include "wallpaper/shm_surface.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/OutputTelemetry.hpp>
#include <common/logger.hpp>
#include <common/RuntimePaths.hpp>
#include <common/DBusNames.hpp>
#include <sys/inotify.h>
#include "wallpaper/wallpaper_dbus.hpp"

#include <wlr-layer-shell-unstable-v1-client-protocol.h>
#include <wayland-client.h>

// wp_fractional_scale_v1 (wlroots >= 0.17) — advertised by tinexus-comp
extern "C" {
#include <fractional-scale-v1-client-protocol.h>
#include <viewporter-client-protocol.h>
}
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <csignal>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <cstring>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <unistd.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <ctime>
#include <cmath>
#include <algorithm>
#include <memory>

using namespace tinexus;
namespace fs = std::filesystem;

// ─────────────────────────────────────────────────────────────────────────────
// Global compositor state
// ─────────────────────────────────────────────────────────────────────────────
static wl_display*                     g_display         = nullptr;
static wl_compositor*                  g_compositor      = nullptr;
static wl_shm*                         g_shm             = nullptr;
static zwlr_layer_shell_v1*            g_layer_shell     = nullptr;
static wp_fractional_scale_manager_v1* g_frac_scale_mgr  = nullptr;
static wp_viewporter*                  g_viewporter       = nullptr;
static std::atomic<bool>               g_running{true};
static volatile sig_atomic_t           g_reload_requested = 0;

// ─────────────────────────────────────────────────────────────────────────────
// OutputSurface — per-monitor wallpaper state
// ─────────────────────────────────────────────────────────────────────────────
struct OutputSurface {
    uint32_t                                    wl_name     = 0;
    wl_output*                                  output      = nullptr;
    zwlr_layer_surface_v1*                      layer_surf  = nullptr;
    std::unique_ptr<wallpaper::ShmRenderTarget> buf_a;  // currently displayed
    std::unique_ptr<wallpaper::ShmRenderTarget> buf_b;  // cross-fade target
    wp_fractional_scale_v1*                   frac_scale  = nullptr;
    wp_viewport*                              viewport    = nullptr;

    uint32_t logical_w  = 0;
    uint32_t logical_h  = 0;
    uint32_t phys_w     = 0;
    uint32_t phys_h     = 0;
    double   scale      = 1.0;
    bool     configured = false;

    // Cross-fade state
    int fade_frame = 0;    // 0 = not fading
    int fade_total = 0;
    std::vector<uint32_t> current_pixels;
    std::vector<uint32_t> fade_prev;
    std::vector<uint32_t> fade_next;
    std::vector<uint32_t> fade_blend;

    // Active wallpaper state
    std::string            connector_name;
    std::string            active_path;
    wallpaper::FitMode     fit_mode    = wallpaper::FitMode::Fill;
    std::string            pending_path;
};

static std::unordered_map<wl_output*, OutputSurface> g_outputs;

static wallpaper::ImageProvider   g_provider;
static wallpaper::DynamicSchedule g_schedule;
static wallpaper::DynamicTimer    g_solar_timer;
static int                        g_fade_timer_fd = -1;
static int                        g_zoom_timer_fd = -1;
static double                     g_zoom_scale    = 1.0;
static double                     g_zoom_target   = 1.0;
static double                     g_zoom_vel      = 0.0;
static constexpr double           kLauncherZoomScale = 1.025;

// ─────────────────────────────────────────────────────────────────────────────
// Signal handler
// ─────────────────────────────────────────────────────────────────────────────
static void signal_handler(int sig) {
    if (sig == SIGUSR1) g_reload_requested = 1;
    else                g_running = false;
}

// ─────────────────────────────────────────────────────────────────────────────
// On-demand 60fps timerfd helpers — disarmed when idle (0% CPU at rest)
// ─────────────────────────────────────────────────────────────────────────────
static void set_timerfd_60fps(int fd, bool active) {
    if (fd < 0) return;
    struct itimerspec ts{};
    if (active) {
        ts.it_value.tv_nsec    = 16'666'666;
        ts.it_interval.tv_nsec = 16'666'666;
    }
    ::timerfd_settime(fd, 0, &ts, nullptr);
}

static bool any_output_fading() {
    for (const auto& [_, o] : g_outputs)
        if (o.fade_frame > 0 && o.fade_frame <= o.fade_total) return true;
    return false;
}

static void apply_output_viewport_zoom(OutputSurface& out, double zoom) {
    if (!out.viewport || !out.configured || out.phys_w == 0 || out.phys_h == 0 ||
        out.logical_w == 0 || out.logical_h == 0) {
        return;
    }

    const double z = std::clamp(zoom, 1.0, 1.08);
    if (z <= 1.0001) {
        if (out.phys_w == out.logical_w && out.phys_h == out.logical_h) {
            wp_viewport_set_source(out.viewport,
                wl_fixed_from_int(-1), wl_fixed_from_int(-1),
                wl_fixed_from_int(-1), wl_fixed_from_int(-1));
            wp_viewport_set_destination(out.viewport, -1, -1);
        } else {
            wp_viewport_set_source(out.viewport, 0, 0,
                wl_fixed_from_int(static_cast<int32_t>(out.phys_w)),
                wl_fixed_from_int(static_cast<int32_t>(out.phys_h)));
            wp_viewport_set_destination(out.viewport,
                static_cast<int32_t>(out.logical_w),
                static_cast<int32_t>(out.logical_h));
        }
        return;
    }

    const double bw = static_cast<double>(out.phys_w);
    const double bh = static_cast<double>(out.phys_h);
    const double sw = std::clamp(bw / z, 1.0, bw);
    const double sh = std::clamp(bh / z, 1.0, bh);
    const double sx = std::max(0.0, 0.5 * (bw - sw));
    const double sy = std::max(0.0, 0.5 * (bh - sh));

    const wl_fixed_t fx = wl_fixed_from_double(sx);
    const wl_fixed_t fy = wl_fixed_from_double(sy);
    const wl_fixed_t fw = std::max<wl_fixed_t>(wl_fixed_from_int(1),
        std::min(wl_fixed_from_double(sw), wl_fixed_from_int(static_cast<int32_t>(out.phys_w)) - fx));
    const wl_fixed_t fh = std::max<wl_fixed_t>(wl_fixed_from_int(1),
        std::min(wl_fixed_from_double(sh), wl_fixed_from_int(static_cast<int32_t>(out.phys_h)) - fy));

    wp_viewport_set_source(out.viewport, fx, fy, fw, fh);
    wp_viewport_set_destination(out.viewport,
        static_cast<int32_t>(out.logical_w),
        static_cast<int32_t>(out.logical_h));
}

// ─────────────────────────────────────────────────────────────────────────────
// Physical size from logical + scale
// ─────────────────────────────────────────────────────────────────────────────
static std::pair<uint32_t, uint32_t> phys_size(uint32_t lw, uint32_t lh, double scale) {
    return {
        static_cast<uint32_t>(std::ceil(lw * scale)),
        static_cast<uint32_t>(std::ceil(lh * scale))
    };
}

// ─────────────────────────────────────────────────────────────────────────────
// Forward declarations needed by layer_surface_configure
// ─────────────────────────────────────────────────────────────────────────────
static void render_and_commit(OutputSurface& out, const std::string& path);
[[nodiscard]] static std::string resolve_wallpaper_path_from_settings();

// ─────────────────────────────────────────────────────────────────────────────
// wp_fractional_scale_v1 listener
// preferred_scale encoding: 120 = 1.0×, 150 = 1.25×, 180 = 1.5×, 240 = 2.0×
// ─────────────────────────────────────────────────────────────────────────────
static void frac_scale_preferred(void* data, struct wp_fractional_scale_v1*,
                                  uint32_t preferred_scale) {
    auto* out   = static_cast<OutputSurface*>(data);
    const double scale = static_cast<double>(preferred_scale) / 120.0;
    if (std::abs(scale - out->scale) < 0.001) return;

    out->scale = scale;
    if (out->logical_w > 0 && out->logical_h > 0) {
        auto [pw, ph] = phys_size(out->logical_w, out->logical_h, scale);
        if (pw != out->phys_w || ph != out->phys_h) {
            out->phys_w = pw; out->phys_h = ph;
            out->fade_frame = 0;
            out->fade_total = 0;
            if (out->buf_b) out->buf_b->resize(pw, ph);
            if (out->configured && pw > 0 && ph > 0) {
                std::string path = !out->active_path.empty() ? out->active_path : resolve_wallpaper_path_from_settings();
                render_and_commit(*out, path);
                if (g_display) wl_display_flush(g_display);
            } else if (out->buf_a) {
                out->buf_a->resize(pw, ph);
            }
            log::info("[wallpaper] Fractional scale → {:.3f}, phys={}x{}", scale, pw, ph);
        }
    }
}

static const struct wp_fractional_scale_v1_listener frac_scale_listener = {
    .preferred_scale = frac_scale_preferred,
};

// ─────────────────────────────────────────────────────────────────────────────
// zwlr_layer_surface_v1 listener
// ─────────────────────────────────────────────────────────────────────────────
static void layer_surface_configure(void* data, struct zwlr_layer_surface_v1* surf,
                                     uint32_t serial, uint32_t w, uint32_t h) {
    auto* out = static_cast<OutputSurface*>(data);
    zwlr_layer_surface_v1_ack_configure(surf, serial);
    const uint32_t prev_pw = out->phys_w;
    const uint32_t prev_ph = out->phys_h;
    const bool was_configured = out->configured;
    if (w > 0 && h > 0) {
        out->logical_w = w; out->logical_h = h;
        auto [pw, ph] = phys_size(w, h, out->scale);
        out->phys_w = pw; out->phys_h = ph;
    }
    out->configured = true;
    const bool size_changed = !was_configured || prev_pw != out->phys_w || prev_ph != out->phys_h;
    if (!size_changed && !out->active_path.empty()) {
        return;
    }
    log::info("[wallpaper] Output configured: logical={}x{} phys={}x{} scale={:.3f}",
              out->logical_w, out->logical_h, out->phys_w, out->phys_h, out->scale);

    // Attach and commit a valid buffer upon configure per Wayland Layer-Shell protocol
    if (out->phys_w > 0 && out->phys_h > 0) {
        std::string path = !out->active_path.empty() ? out->active_path : resolve_wallpaper_path_from_settings();
        if (!path.empty()) {
            render_and_commit(*out, path);
        }
    }
    if (g_display) wl_display_flush(g_display);
}

static void layer_surface_closed(void* data, struct zwlr_layer_surface_v1*) {
    static_cast<OutputSurface*>(data)->configured = false;
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed    = layer_surface_closed,
};

// ─────────────────────────────────────────────────────────────────────────────
// wl_output listener — mode and scale
// ─────────────────────────────────────────────────────────────────────────────
static void output_geometry(void*, struct wl_output*, int32_t, int32_t,
                             int32_t, int32_t, int32_t, const char*, const char*, int32_t) {}

static void output_mode(void* data, struct wl_output*, uint32_t flags,
                         int32_t w, int32_t h, int32_t) {
    if (!(flags & WL_OUTPUT_MODE_CURRENT)) return;
    auto* out = static_cast<OutputSurface*>(data);
    out->logical_w = static_cast<uint32_t>(w);
    out->logical_h = static_cast<uint32_t>(h);
    auto [pw, ph] = phys_size(out->logical_w, out->logical_h, out->scale);
    out->phys_w = pw; out->phys_h = ph;
}

static void output_scale(void* data, struct wl_output*, int32_t factor) {
    // Only apply integer scale if fractional scale protocol is not available
    if (g_frac_scale_mgr != nullptr) return;
    auto* out     = static_cast<OutputSurface*>(data);
    const double scale = static_cast<double>(std::max(1, factor));
    if (std::abs(scale - out->scale) < 0.001) return;
    out->scale    = scale;
    if (out->logical_w > 0 && out->logical_h > 0) {
        auto [pw, ph] = phys_size(out->logical_w, out->logical_h, out->scale);
        if (pw != out->phys_w || ph != out->phys_h) {
            out->phys_w = pw; out->phys_h = ph;
            out->fade_frame = 0;
            out->fade_total = 0;
            if (out->buf_b) out->buf_b->resize(pw, ph);
            if (out->configured && pw > 0 && ph > 0) {
                std::string path = !out->active_path.empty() ? out->active_path : resolve_wallpaper_path_from_settings();
                render_and_commit(*out, path);
                if (g_display) wl_display_flush(g_display);
            } else if (out->buf_a) {
                out->buf_a->resize(pw, ph);
            }
        }
    }
}

static void create_output_surface(wl_output* output);
static void destroy_output_surface(OutputSurface& out);
static void sync_mirrored_output_surfaces();

static void output_done(void* data, struct wl_output* output) {
    auto* out = static_cast<OutputSurface*>(data);
    if (!out || !g_layer_shell || !g_compositor || !g_shm) return;
    if (!out->layer_surf) {
        if (!out->connector_name.empty()) {
            const auto mirrored = tinexus::common::read_mirrored_outputs();
            if (mirrored.contains(out->connector_name)) {
                log::info("[wallpaper] Skipping layer surface for mirrored output '{}'", out->connector_name);
                return;
            }
        }
        create_output_surface(output);
    }
}
static void output_name(void* data, struct wl_output*, const char* name) {
    auto* out = static_cast<OutputSurface*>(data);
    if (out && name) {
        out->connector_name = name;
    }
}
static void output_description(void*, struct wl_output*, const char*) {}

static const struct wl_output_listener output_listener = {
    .geometry    = output_geometry,
    .mode        = output_mode,
    .done        = output_done,
    .scale       = output_scale,
    .name        = output_name,
    .description = output_description,
};

// ─────────────────────────────────────────────────────────────────────────────
// Registry listeners
// ─────────────────────────────────────────────────────────────────────────────
static void registry_handle_global(void*, struct wl_registry* reg,
                                    uint32_t name, const char* interface, uint32_t version) {
    using sv = std::string_view;

    if (sv(interface) == wl_compositor_interface.name) {
        g_compositor = static_cast<wl_compositor*>(
            wl_registry_bind(reg, name, &wl_compositor_interface, version >= 4 ? 4 : version));
        log::info("[wallpaper] Bound wl_compositor");

    } else if (sv(interface) == wl_shm_interface.name) {
        g_shm = static_cast<wl_shm*>(
            wl_registry_bind(reg, name, &wl_shm_interface, 1));
        log::info("[wallpaper] Bound wl_shm");

    } else if (sv(interface) == zwlr_layer_shell_v1_interface.name) {
        g_layer_shell = static_cast<zwlr_layer_shell_v1*>(
            wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, version >= 4 ? 4 : version));
        log::info("[wallpaper] Bound zwlr_layer_shell_v1");

    } else if (sv(interface) == wp_fractional_scale_manager_v1_interface.name) {
        g_frac_scale_mgr = static_cast<wp_fractional_scale_manager_v1*>(
            wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
        log::info("[wallpaper] Bound wp_fractional_scale_manager_v1");

    } else if (sv(interface) == wp_viewporter_interface.name) {
        g_viewporter = static_cast<wp_viewporter*>(
            wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
        log::info("[wallpaper] Bound wp_viewporter");

    } else if (sv(interface) == wl_output_interface.name) {
        wl_output* output = static_cast<wl_output*>(
            wl_registry_bind(reg, name, &wl_output_interface, version >= 4 ? 4 : version));

        g_outputs.emplace(output, OutputSurface{});
        auto& out   = g_outputs.at(output);
        out.wl_name = name;
        out.output  = output;

        wl_output_add_listener(output, &output_listener, &out);
        log::info("[wallpaper] wl_output announced (name={})", name);
    }
}

static void registry_handle_global_remove(void*, struct wl_registry*, uint32_t name) {
    for (auto it = g_outputs.begin(); it != g_outputs.end(); ) {
        auto& out = it->second;
        if (out.wl_name == name) {
            if (out.layer_surf) zwlr_layer_surface_v1_destroy(out.layer_surf);
            if (out.frac_scale) wp_fractional_scale_v1_destroy(out.frac_scale);
            if (out.viewport)   wp_viewport_destroy(out.viewport);
            wl_output_destroy(out.output);
            it = g_outputs.erase(it);
        } else {
            ++it;
        }
    }
}

static const struct wl_registry_listener registry_listener = {
    .global        = registry_handle_global,
    .global_remove = registry_handle_global_remove,
};

// ─────────────────────────────────────────────────────────────────────────────
// Path resolution — pure XDG, zero hardcoded paths or UIDs
// ─────────────────────────────────────────────────────────────────────────────

[[nodiscard]] static std::string resolve_wallpaper_path_from_settings() {
    std::error_code ec;
    const auto app_st = tinexus::common::load_appearance_settings();

    // 1. Prefer dynamic or explicitly configured path resolved for active Dark/Light theme
    if (!app_st.wallpaper_path.empty() && fs::exists(app_st.wallpaper_path, ec) && !ec) {
        tinexus::common::write_current_wallpaper_runtime(app_st.wallpaper_path);
        return app_st.wallpaper_path;
    }

    // 2. Fallback to UID-owned runtime wallpaper override file if settings.toml wasn't written yet
    tinexus::common::RuntimePaths::ensure_runtime_dir();
    const std::string rf = tinexus::common::RuntimePaths::get_runtime_dir() + "/current_wallpaper";
    {
        struct stat st {};
        if (::lstat(rf.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid()) {
            std::ifstream rff(rf);
            std::string path;
            if (std::getline(rff, path)) {
                auto first = path.find_first_not_of(" \t\"'");
                auto last = path.find_last_not_of(" \t\"'\r\n");
                if (first != std::string::npos && last != std::string::npos && last >= first) {
                    path = path.substr(first, last - first + 1);
                } else {
                    path.clear();
                }
                if (!path.empty() && fs::exists(path, ec) && !ec) {
                    return path;
                }
            }
        }
    }

    // 3. Guaranteed fallback candidates on clean boot (Tinexus Lake paired default)
    const std::string def_path = tinexus::common::resolve_default_wallpaper_path(app_st.dark_mode);
    if (!def_path.empty() && fs::exists(def_path, ec) && !ec) {
        return def_path;
    }

    const char* candidates[] = {
        "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png",
        "/usr/share/tinexus/wallpapers/tinexus-glass-light.png",
        "/usr/share/tinexus/wallpapers/tinexus-lake-dark.png",
        "/usr/share/tinexus/wallpapers/tinexus-lake-light.png",
        "/usr/share/backgrounds/tinexus-glass-dark.png",
        "assets/wallpaper/tinexus-glass-dark.png",
        "assets/wallpaper/tinexus-lake-dark.png"
    };
    for (const char* cand : candidates) {
        if (fs::exists(cand, ec) && !ec) {
            return cand;
        }
    }

    return "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png";
}



// ─────────────────────────────────────────────────────────────────────────────
// create_output_surface — allocates two SHM buffers and a layer surface
// ─────────────────────────────────────────────────────────────────────────────
static void destroy_output_surface(OutputSurface& out) {
    if (out.layer_surf) { zwlr_layer_surface_v1_destroy(out.layer_surf); out.layer_surf = nullptr; }
    if (out.frac_scale) { wp_fractional_scale_v1_destroy(out.frac_scale); out.frac_scale = nullptr; }
    if (out.viewport)   { wp_viewport_destroy(out.viewport); out.viewport = nullptr; }
    out.buf_a.reset();
    out.buf_b.reset();
    out.current_pixels.clear();
    out.fade_prev.clear();
    out.fade_next.clear();
    out.fade_blend.clear();
    out.fade_frame = 0;
    out.fade_total = 0;
    out.configured = false;
}

static void create_output_surface(wl_output* output) {
    auto it = g_outputs.find(output);
    if (it == g_outputs.end() || !g_shm || !g_compositor || !g_layer_shell) return;
    OutputSurface& out = it->second;
    if (out.layer_surf) return; // Already created
    if (!out.connector_name.empty()) {
        const auto mirrored = tinexus::common::read_mirrored_outputs();
        if (mirrored.contains(out.connector_name)) {
            log::info("[wallpaper] Skipping layer surface for mirrored output '{}'", out.connector_name);
            return;
        }
    }

    out.buf_a = wallpaper::ShmRenderTarget::create(g_shm, g_compositor, 1, 1);
    out.buf_b = wallpaper::ShmRenderTarget::create(g_shm, g_compositor, 1, 1);
    if (!out.buf_a || !out.buf_b) { log::error("[wallpaper] Failed to create render targets"); return; }

    wl_surface* surf_a = out.buf_a->surface();

    if (g_frac_scale_mgr) {
        out.frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(g_frac_scale_mgr, surf_a);
        wp_fractional_scale_v1_add_listener(out.frac_scale, &frac_scale_listener, &out);
    }
    if (g_viewporter)
        out.viewport = wp_viewporter_get_viewport(g_viewporter, surf_a);

    out.layer_surf = zwlr_layer_shell_v1_get_layer_surface(
        g_layer_shell, surf_a, output,
        ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "tinexus-wallpaper");

    zwlr_layer_surface_v1_add_listener(out.layer_surf, &layer_surface_listener, &out);
    zwlr_layer_surface_v1_set_size(out.layer_surf, 0, 0);
    zwlr_layer_surface_v1_set_anchor(out.layer_surf,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP    | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT   | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(out.layer_surf, -1);
    wl_surface_commit(surf_a);
    log::info("[wallpaper] Layer surface created for output");
}

static void sync_mirrored_output_surfaces() {
    const auto mirrored = tinexus::common::read_mirrored_outputs();
    for (auto& [output, out] : g_outputs) {
        if (out.connector_name.empty()) continue;
        if (mirrored.contains(out.connector_name)) {
            if (out.layer_surf) {
                log::info("[wallpaper] Destroying layer surface for mirrored output '{}'", out.connector_name);
                destroy_output_surface(out);
            }
        } else if (!out.layer_surf) {
            log::info("[wallpaper] Recreating layer surface for un-mirrored output '{}'", out.connector_name);
            create_output_surface(output);
        }
    }
    if (g_display) wl_display_flush(g_display);
}

// ─────────────────────────────────────────────────────────────────────────────
// render_and_commit — renders directly into buf_a and commits
// ─────────────────────────────────────────────────────────────────────────────
static void render_and_commit(OutputSurface& out, const std::string& path) {
    if (!out.configured || out.phys_w == 0 || !out.buf_a) return;
    if (out.buf_a->width() != out.phys_w || out.buf_a->height() != out.phys_h)
        out.buf_a->resize(out.phys_w, out.phys_h);

    std::string actual_path = path;
    if (actual_path.empty()) actual_path = resolve_wallpaper_path_from_settings();

    bool loaded = false;
    if (!actual_path.empty()) {
        loaded = g_provider.load(actual_path);
    }
    if (!loaded) {
        const char* fallbacks[] = {
            "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png",
            "/usr/share/tinexus/wallpapers/tinexus-glass-light.png",
            "/usr/share/tinexus/wallpapers/tinexus-lake-dark.png",
            "/usr/share/tinexus/wallpapers/tinexus-lake-light.png",
            "assets/wallpaper/tinexus-glass-dark.png",
            "assets/wallpaper/tinexus-lake-dark.png"
        };
        for (const char* fb : fallbacks) {
            if (g_provider.load(fb)) {
                actual_path = fb;
                loaded = true;
                break;
            }
        }
    }

    auto buf = g_provider.render_buffer(out.phys_w, out.phys_h, out.fit_mode);
    if (out.buf_a->data() && !buf.pixels.empty()) {
        std::copy(buf.pixels.begin(), buf.pixels.end(), out.buf_a->data());
        apply_output_viewport_zoom(out, g_zoom_scale);
        out.buf_a->present();
        out.current_pixels = std::move(buf.pixels);
        out.active_path = actual_path;
        log::info("[wallpaper] Committed '{}' ({}x{}, mode={})",
                  actual_path, out.phys_w, out.phys_h, static_cast<int>(out.fit_mode));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Async decode/scale worker + transition deduplication state
// ─────────────────────────────────────────────────────────────────────────────
struct AsyncOutputTask {
    wl_output*                 output = nullptr;
    uint32_t                   phys_w = 0;
    uint32_t                   phys_h = 0;
    wallpaper::FitMode         fit_mode = wallpaper::FitMode::Fill;
    wallpaper::WallpaperBuffer buffer;
};

struct AsyncWallpaperJob {
    uint64_t                     generation = 0;
    std::string                  path;
    uint8_t                      mode = 0;
    bool                         dynamic = false;
    uint16_t                     fade_ms = 250;
    std::vector<AsyncOutputTask> outputs;
};

static int                               g_worker_eventfd = -1;
static std::mutex                        g_worker_mutex;
static std::condition_variable           g_worker_cv;
static std::optional<AsyncWallpaperJob>  g_pending_worker_job;
static std::optional<AsyncWallpaperJob>  g_ready_worker_job;
static uint64_t                          g_worker_generation = 0;
static std::string                       g_last_requested_path;
static wallpaper::FitMode                g_last_requested_mode = wallpaper::FitMode::Fill;
static bool                              g_has_requested_state = false;
static bool                              g_worker_busy = false;

static void start_crossfade_with_buffer(OutputSurface& out, const std::string& new_path,
                                        uint16_t fade_ms, const wallpaper::WallpaperBuffer& new_buf) {
    if (!out.configured || out.phys_w == 0 || new_buf.pixels.empty() || !out.buf_a) return;
    const size_t px = static_cast<size_t>(out.phys_w) * out.phys_h;
    if (fade_ms == 0 || out.current_pixels.size() != px || new_buf.pixels.size() != px) {
        if (out.buf_a->width() != out.phys_w || out.buf_a->height() != out.phys_h)
            out.buf_a->resize(out.phys_w, out.phys_h);
        if (out.buf_a->data()) {
            std::copy(new_buf.pixels.begin(), new_buf.pixels.end(), out.buf_a->data());
            apply_output_viewport_zoom(out, g_zoom_scale);
            out.buf_a->present();
            out.current_pixels = new_buf.pixels;
            out.active_path = new_path;
            out.fade_frame = 0;
            out.fade_total = 0;
            out.fade_prev.clear();
            out.fade_next.clear();
            out.fade_blend.clear();
        }
        return;
    }

    // Snapshot previous pixels (either current resting image or mid-fade blend)
    if (out.fade_frame > 0 && out.fade_blend.size() == px) {
        out.fade_prev = out.fade_blend;
    } else {
        out.fade_prev = out.current_pixels;
    }
    out.fade_next = new_buf.pixels;
    out.fade_total = std::max(1, static_cast<int>(static_cast<uint32_t>(fade_ms) * 60 / 1000));
    out.fade_frame = 1;
    out.fade_blend.resize(px);
    out.pending_path = new_path;
    log::info("[wallpaper] Cubic cross-fade started '{}' → '{}' ({}ms / {} frames)",
              out.active_path, new_path, fade_ms, out.fade_total);
}

static bool queue_async_transition(const std::string& path, wallpaper::FitMode mode,
                                   bool dynamic, uint16_t fade_ms, bool force = false) {
    if (!force && g_has_requested_state &&
        path == g_last_requested_path && mode == g_last_requested_mode) {
        bool inflight_or_ready = false;
        {
            std::lock_guard<std::mutex> lock(g_worker_mutex);
            if ((g_pending_worker_job && g_pending_worker_job->path == path) ||
                (g_ready_worker_job && g_ready_worker_job->path == path) ||
                g_worker_busy) {
                inflight_or_ready = true;
            }
        }
        bool already_matches = true;
        for (const auto& [_, out] : g_outputs) {
            if (!out.configured || out.phys_w == 0) continue;
            const std::string& eff = (out.fade_frame > 0) ? out.pending_path : out.active_path;
            if (eff != path) {
                already_matches = false;
                break;
            }
        }
        if (already_matches || inflight_or_ready) {
            log::debug("[wallpaper] Deduplicated redundant transition to '{}'", path);
            return false;
        }
    }

    g_has_requested_state = true;
    g_last_requested_path = path;
    g_last_requested_mode = mode;

    AsyncWallpaperJob job;
    job.path = path;
    job.mode = static_cast<uint8_t>(mode);
    job.dynamic = dynamic;
    job.fade_ms = fade_ms;
    for (auto& [key, out] : g_outputs) {
        out.fit_mode = mode;
        if (!out.configured || out.phys_w == 0) continue;
        job.outputs.push_back(AsyncOutputTask{
            .output = key,
            .phys_w = out.phys_w,
            .phys_h = out.phys_h,
            .fit_mode = mode,
            .buffer = {}
        });
    }

    if (job.outputs.empty()) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_worker_mutex);
        job.generation = ++g_worker_generation;
        g_pending_worker_job = std::move(job);
    }
    g_worker_cv.notify_one();
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// advance_fade_frame — called each time g_fade_timer_fd fires
// ─────────────────────────────────────────────────────────────────────────────
static void advance_fade_frame() {
    bool still_fading = false;
    for (auto& [_, out] : g_outputs) {
        if (out.fade_frame <= 0 || out.fade_frame > out.fade_total) continue;
        const size_t px = static_cast<size_t>(out.phys_w) * out.phys_h;
        if (!out.buf_a || !out.buf_a->data() ||
            out.fade_prev.size() != px || out.fade_next.size() != px) {
            out.fade_frame = 0;
            continue;
        }
        if (out.buf_a->width() != out.phys_w || out.buf_a->height() != out.phys_h) {
            out.buf_a->resize(out.phys_w, out.phys_h);
        }
        if (!out.buf_a->data()) continue;

        const float raw_t = std::clamp(
            static_cast<float>(out.fade_frame) / static_cast<float>(out.fade_total),
            0.0f, 1.0f);
        // Smooth cubic Hermite ease-in-out
        const float cubic_t = raw_t * raw_t * (3.0f - 2.0f * raw_t);

        if (out.fade_frame >= out.fade_total) {
            std::copy(out.fade_next.begin(), out.fade_next.end(), out.buf_a->data());
            apply_output_viewport_zoom(out, g_zoom_scale);
            out.buf_a->present();
            out.current_pixels = std::move(out.fade_next);
            out.active_path = out.pending_path;
            out.fade_frame = 0;
            out.fade_total = 0;
            out.fade_prev.clear();
            out.fade_next.clear();
            out.fade_blend.clear();
            log::info("[wallpaper] Cubic cross-fade complete → '{}'", out.active_path);
        } else {
            out.fade_blend.resize(px);
            wallpaper::ImageProvider::crossfade_lerp(
                out.fade_prev.data(), out.fade_next.data(), out.fade_blend.data(), px, cubic_t);
            std::copy(out.fade_blend.begin(), out.fade_blend.end(), out.buf_a->data());
            apply_output_viewport_zoom(out, g_zoom_scale);
            out.buf_a->present();
            ++out.fade_frame;
            still_fading = true;
        }
    }
    if (g_display) wl_display_flush(g_display);
    if (!still_fading) set_timerfd_60fps(g_fade_timer_fd, false);
}

// ─────────────────────────────────────────────────────────────────────────────
// advance_zoom_frame — damped spring reaction to Launcher open/close
// ─────────────────────────────────────────────────────────────────────────────
static void advance_zoom_frame() {
    constexpr double dt        = 1.0 / 60.0;
    constexpr double stiffness = 320.0;
    constexpr double damping   = 28.0;

    const double disp  = g_zoom_target - g_zoom_scale;
    const double accel = stiffness * disp - damping * g_zoom_vel;
    g_zoom_vel   += accel * dt;
    g_zoom_scale += g_zoom_vel * dt;

    bool settled = false;
    if (std::abs(g_zoom_target - g_zoom_scale) < 0.0002 && std::abs(g_zoom_vel) < 0.001) {
        g_zoom_scale = g_zoom_target;
        g_zoom_vel   = 0.0;
        settled      = true;
    }

    for (auto& [_, out] : g_outputs) {
        if (!out.viewport || !out.configured || !out.buf_a || !out.buf_a->surface()) continue;
        apply_output_viewport_zoom(out, g_zoom_scale);
        wl_surface_commit(out.buf_a->surface());
    }
    if (g_display) wl_display_flush(g_display);
    if (settled) set_timerfd_60fps(g_zoom_timer_fd, false);
}

// ─────────────────────────────────────────────────────────────────────────────
// main
// ─────────────────────────────────────────────────────────────────────────────
int main() {
    struct sigaction sa{};
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT,  &sa, nullptr);
    sigaction(SIGUSR1, &sa, nullptr);

    log::set_component_name("wallpaper");
    log::info("[wallpaper] tinexus-wallpaper starting (D-Bus {})...", tinexus::common::dbus::service::Wallpaper);

    // ── Cross-fade & spring zoom timerfds (60fps, disarmed at rest) ──
    g_fade_timer_fd = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (g_fade_timer_fd < 0)
        log::warn("[wallpaper] timerfd_create(MONOTONIC) failed: {} (fades disabled)",
                  std::strerror(errno));
    g_zoom_timer_fd = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (g_zoom_timer_fd < 0)
        log::warn("[wallpaper] zoom timerfd_create(MONOTONIC) failed: {}",
                  std::strerror(errno));

    // ── Wayland connection ──
    g_display = wl_display_connect(nullptr);
    if (!g_display) {
        log::error("[wallpaper] Failed to connect to Wayland display!");
        return 1;
    }

    wl_registry* reg = wl_display_get_registry(g_display);
    wl_registry_add_listener(reg, &registry_listener, nullptr);
    wl_display_roundtrip(g_display); // binds globals + announces outputs

    if (!g_layer_shell) {
        log::error("[wallpaper] zwlr_layer_shell_v1 not advertised by compositor!");
        return 1;
    }
    if (!g_compositor || !g_shm) {
        log::error("[wallpaper] wl_compositor or wl_shm not advertised by compositor!");
        return 1;
    }
    if (g_outputs.empty()) {
        log::error("[wallpaper] No wl_output globals announced!");
        return 1;
    }

    // Create surfaces for any outputs announced before layer_shell was bound
    for (auto& [output, _] : g_outputs)
        create_output_surface(output);

    wl_display_roundtrip(g_display); // receive configure events

    // Wait up to 1 second for all non-mirrored outputs to configure
    for (int tries = 100; tries > 0; --tries) {
        bool all_ok = true;
        for (const auto& [_, o] : g_outputs) {
            if (o.layer_surf && !o.configured) { all_ok = false; break; }
        }
        if (all_ok) break;
        if (wl_display_dispatch(g_display) < 0) {
            log::error("[wallpaper] Wayland connection lost during initial configure (errno={}: {})",
                       errno, std::strerror(errno));
            return 1;
        }
        ::usleep(10'000);
    }

    // ── Dynamic schedule discovery ──
    auto manifests = wallpaper::find_twallpaper_manifests();
    if (!manifests.empty()) {
        static_cast<void>(g_schedule.load(manifests.front()));
    }

    // ── Initial wallpaper & fit mode from settings ──
    const auto init_app = tinexus::common::load_appearance_settings();
    auto current_mode = static_cast<wallpaper::FitMode>(
        tinexus::common::wallpaper_mode_index(init_app.wallpaper_mode));
    const std::string init_path = [&]() -> std::string {
        if (g_schedule.is_loaded()) {
            auto f = g_schedule.resolve_frame(static_cast<int64_t>(::time(nullptr)));
            if (f) return f->path;
        }
        return resolve_wallpaper_path_from_settings();
    }();

    for (auto& [_, out] : g_outputs) {
        out.fit_mode = current_mode;
        render_and_commit(out, init_path);
    }
    wl_display_flush(g_display);

    // Arm solar timer
    if (g_schedule.is_loaded() && g_solar_timer.is_valid()) {
        const uint32_t secs = g_schedule.seconds_until_next_transition(
            static_cast<int64_t>(::time(nullptr)));
        g_solar_timer.arm(secs);
        log::info("[wallpaper] Solar timer armed: next frame in {} seconds", secs);
    }

    std::string current_path    = init_path;
    uint16_t    current_fade_ms = 250;
    g_has_requested_state = !init_path.empty();
    g_last_requested_path = init_path;
    g_last_requested_mode = current_mode;

    g_worker_eventfd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    std::thread worker_thread([&]() {
        wallpaper::ImageProvider worker_provider;
        while (g_running.load(std::memory_order_acquire)) {
            std::optional<AsyncWallpaperJob> job;
            {
                std::unique_lock<std::mutex> lock(g_worker_mutex);
                g_worker_cv.wait(lock, [&]() {
                    return !g_running.load(std::memory_order_acquire) || g_pending_worker_job.has_value();
                });
                if (!g_running.load(std::memory_order_acquire)) break;
                job = std::move(g_pending_worker_job);
                g_pending_worker_job.reset();
                g_worker_busy = true;
            }
            if (!job) continue;

            std::string resolved = job->path;
            bool loaded = !resolved.empty() && worker_provider.load(resolved);
            if (!loaded) {
                const char* fallbacks[] = {
                    "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png",
                    "/usr/share/tinexus/wallpapers/tinexus-glass-light.png",
                    "/usr/share/tinexus/wallpapers/tinexus-lake-dark.png",
                    "/usr/share/tinexus/wallpapers/tinexus-lake-light.png",
                    "assets/wallpaper/tinexus-glass-dark.png",
                    "assets/wallpaper/tinexus-lake-dark.png"
                };
                for (const char* fb : fallbacks) {
                    if (worker_provider.load(fb)) {
                        resolved = fb;
                        loaded = true;
                        break;
                    }
                }
            }
            if (loaded) {
                job->path = resolved;
                for (auto& task : job->outputs) {
                    task.buffer = worker_provider.render_buffer(task.phys_w, task.phys_h, task.fit_mode);
                }
            }
            {
                std::lock_guard<std::mutex> lock(g_worker_mutex);
                g_worker_busy = false;
                if (!g_pending_worker_job.has_value()) {
                    g_ready_worker_job = std::move(job);
                    if (g_worker_eventfd >= 0) {
                        uint64_t one = 1;
                        if (::write(g_worker_eventfd, &one, sizeof(one)) < 0) {}
                    }
                }
            }
        }
    });

    // ── Initialize D-Bus service (io.tinexus.shell.Wallpaper) ──
    wallpaper::WallpaperDBus::instance().init(
        // on_set (SetWallpaper method call)
        [&](const std::string& path, uint8_t mode, bool dynamic, uint16_t fade_ms) {
            current_mode    = static_cast<wallpaper::FitMode>(std::min<uint8_t>(mode, 4));
            current_fade_ms = fade_ms;

            const std::string target = dynamic && g_schedule.is_loaded()
                ? ([&]() -> std::string {
                       auto f = g_schedule.resolve_frame(static_cast<int64_t>(::time(nullptr)));
                       return f ? f->path : path;
                   }())
                : path;

            current_path = target;
            if (!target.empty()) {
                tinexus::common::write_current_wallpaper_runtime(target);
            }
            queue_async_transition(target, current_mode, dynamic, fade_ms);
        },
        // on_status (GetStatus method call)
        [&]() -> wallpaper::WallpaperStatus {
            wallpaper::WallpaperStatus st{};
            for (const auto& [_, out] : g_outputs) {
                if (out.configured && !out.active_path.empty()) {
                    st.path = out.active_path;
                    st.mode = static_cast<uint8_t>(out.fit_mode);
                    break;
                }
            }
            if (st.path.empty()) st.path = current_path;
            if (g_schedule.is_loaded()) {
                st.is_dynamic = true;
                const int64_t now = static_cast<int64_t>(::time(nullptr));
                auto frame = g_schedule.resolve_frame(now);
                st.current_frame_index = frame ? frame->index : 0;
                st.total_frames        = g_schedule.frame_count();
                st.next_change_secs    = g_schedule.seconds_until_next_transition(now);
            } else {
                st.total_frames = 1;
            }
            return st;
        },
        // on_advance (AdvanceFrame method call)
        [&]() {
            if (!g_schedule.is_loaded()) return;
            const int64_t now = static_cast<int64_t>(::time(nullptr));
            auto frame = g_schedule.resolve_frame(now);
            if (frame) {
                current_path = frame->path;
                queue_async_transition(frame->path, current_mode, true, 1000);
            }
        },
        // on_reload (io.tinexus.shell.Settings ThemeChanged/ConfigChanged signal)
        [&]() {
            const auto app_st = tinexus::common::load_appearance_settings();
            const std::string resolved = resolve_wallpaper_path_from_settings();
            const auto next_mode = static_cast<wallpaper::FitMode>(
                tinexus::common::wallpaper_mode_index(app_st.wallpaper_mode));
            const bool mode_changed = (next_mode != current_mode);
            current_path = resolved;
            current_mode = next_mode;
            if (queue_async_transition(resolved, current_mode, false, current_fade_ms, mode_changed)) {
                log::info("[wallpaper] Settings signal received -> async crossfade to '{}' (mode={})",
                          resolved, static_cast<int>(current_mode));
            }
        },
        // on_launcher_visibility (io.tinexus.shell.Launcher LauncherVisibilityChanged signal)
        [](bool visible) {
            const double next_target = visible ? kLauncherZoomScale : 1.0;
            if (std::abs(g_zoom_target - next_target) < 0.0001 &&
                std::abs(g_zoom_scale - next_target) < 0.0001) {
                return;
            }
            g_zoom_target = next_target;
            set_timerfd_60fps(g_zoom_timer_fd, true);
            log::debug("[wallpaper] Launcher visible={} -> zoom target {:.3f}", visible, g_zoom_target);
        }
    );

    // Initial state announcement
    wallpaper::WallpaperDBus::instance().emit_wallpaper_changed(
        init_path, static_cast<uint8_t>(current_mode), g_schedule.is_loaded());

    const int wayland_fd = wl_display_get_fd(g_display);

    // ─────────────────────────────────────────────────────────────────────────
    // Main event loop — up to 4 fds:
    //   [0] Wayland display fd
    //   [1] D-Bus session bus fd (via sd-bus)
    //   [2] cross-fade timerfd (armed only during active fades)
    //   [3] solar schedule timerfd (CLOCK_REALTIME)
    // ─────────────────────────────────────────────────────────────────────────
    // Watch compositor outputs telemetry so Mirror <-> Extend toggles drop/restore surfaces live.
    const std::string runtime_dir = tinexus::common::RuntimePaths::get_runtime_dir();
    const int outputs_inotify_fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    int outputs_wd = -1;
    if (outputs_inotify_fd >= 0) {
        outputs_wd = ::inotify_add_watch(
            outputs_inotify_fd, runtime_dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE);
    }

    while (g_running) {
        if (g_reload_requested) {
            g_reload_requested = 0;
            const auto app_st = tinexus::common::load_appearance_settings();
            current_path = resolve_wallpaper_path_from_settings();
            const auto next_mode = static_cast<wallpaper::FitMode>(
                tinexus::common::wallpaper_mode_index(app_st.wallpaper_mode));
            const bool mode_changed = (next_mode != current_mode);
            current_mode = next_mode;
            if (queue_async_transition(current_path, current_mode, false, current_fade_ms, mode_changed)) {
                log::info("[wallpaper] SIGUSR1 reload → async crossfade '{}' (mode={})",
                          current_path, static_cast<int>(current_mode));
            }
        }

        while (wl_display_prepare_read(g_display) != 0)
            wl_display_dispatch_pending(g_display);
        if (wl_display_flush(g_display) < 0 &&
            errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            wl_display_cancel_read(g_display);
            log::error("[wallpaper] wl_display_flush failed (errno={}: {}); exiting.",
                       errno, std::strerror(errno));
            break;
        }

        const int bus_fd = wallpaper::WallpaperDBus::instance().fd();

        struct pollfd fds[7];
        int nfds = 0;
        fds[nfds++] = { .fd = wayland_fd, .events = POLLIN, .revents = 0 };
        if (bus_fd >= 0) {
            short b_ev = static_cast<short>(wallpaper::WallpaperDBus::instance().events() | POLLIN);
            fds[nfds++] = { .fd = bus_fd, .events = b_ev, .revents = 0 };
        }
        if (g_fade_timer_fd >= 0)
            fds[nfds++] = { .fd = g_fade_timer_fd, .events = POLLIN, .revents = 0 };
        if (g_zoom_timer_fd >= 0)
            fds[nfds++] = { .fd = g_zoom_timer_fd, .events = POLLIN, .revents = 0 };
        if (g_solar_timer.is_valid())
            fds[nfds++] = { .fd = g_solar_timer.fd(), .events = POLLIN, .revents = 0 };
        if (g_worker_eventfd >= 0)
            fds[nfds++] = { .fd = g_worker_eventfd, .events = POLLIN, .revents = 0 };
        if (outputs_inotify_fd >= 0 && outputs_wd >= 0)
            fds[nfds++] = { .fd = outputs_inotify_fd, .events = POLLIN, .revents = 0 };

        int ret = ::poll(fds, static_cast<nfds_t>(nfds), -1);

        if (ret < 0) {
            wl_display_cancel_read(g_display);
            if (errno == EINTR) continue;
            log::error("[wallpaper] poll() error: {}", std::strerror(errno));
            break;
        }

        // Wayland
        if (fds[0].revents & (POLLERR | POLLHUP)) {
            wl_display_cancel_read(g_display);
            log::warn("[wallpaper] Wayland display disconnected (POLLERR/POLLHUP); exiting.");
            break;
        }
        if (fds[0].revents & POLLIN) {
            if (wl_display_read_events(g_display) < 0) {
                log::error("[wallpaper] wl_display_read_events failed (errno={}: {}); exiting.",
                           errno, std::strerror(errno));
                break;
            }
            if (wl_display_dispatch_pending(g_display) < 0) {
                log::error("[wallpaper] wl_display_dispatch_pending failed (errno={}: {}); exiting.",
                           errno, std::strerror(errno));
                break;
            }
        } else {
            wl_display_cancel_read(g_display);
        }

        // D-Bus
        if (bus_fd >= 0) {
            for (int i = 1; i < nfds; ++i) {
                if (fds[i].fd == bus_fd && (fds[i].revents & (POLLIN | POLLERR | POLLHUP))) {
                    wallpaper::WallpaperDBus::instance().process();
                    break;
                }
            }
        }

        // Cross-fade timer
        for (int i = 0; i < nfds; ++i) {
            if (fds[i].fd == g_fade_timer_fd && (fds[i].revents & POLLIN)) {
                uint64_t count = 0;
                if (::read(g_fade_timer_fd, &count, sizeof(count)) < 0) {}
                advance_fade_frame();
                break;
            }
        }

        // Spring zoom timer
        for (int i = 0; i < nfds; ++i) {
            if (fds[i].fd == g_zoom_timer_fd && (fds[i].revents & POLLIN)) {
                uint64_t count = 0;
                if (::read(g_zoom_timer_fd, &count, sizeof(count)) < 0) {}
                advance_zoom_frame();
                break;
            }
        }

        // Solar schedule timer
        if (g_solar_timer.is_valid()) {
            for (int i = 0; i < nfds; ++i) {
                if (fds[i].fd == g_solar_timer.fd() && (fds[i].revents & POLLIN)) {
                    g_solar_timer.consume_expiry();
                    const int64_t now = static_cast<int64_t>(::time(nullptr));
                    auto frame = g_schedule.resolve_frame(now);
                    if (frame && frame->path != current_path) {
                        log::info("[wallpaper] Solar frame advance → '{}'", frame->path);
                        current_path = frame->path;
                        queue_async_transition(frame->path, current_mode, true, 2000);
                    }
                    const uint32_t secs = g_schedule.seconds_until_next_transition(now);
                    g_solar_timer.arm(secs);
                    log::info("[wallpaper] Solar timer re-armed: {} seconds", secs);
                    break;
                }
            }
        }

        // Async worker completion (commit pre-decoded buffers & arm crossfade)
        if (g_worker_eventfd >= 0) {
            for (int i = 0; i < nfds; ++i) {
                if (fds[i].fd == g_worker_eventfd && (fds[i].revents & POLLIN)) {
                    uint64_t count = 0;
                    if (::read(g_worker_eventfd, &count, sizeof(count)) < 0) {}
                    std::optional<AsyncWallpaperJob> job;
                    uint64_t latest_gen = 0;
                    {
                        std::lock_guard<std::mutex> lock(g_worker_mutex);
                        latest_gen = g_worker_generation;
                        if (g_ready_worker_job.has_value()) {
                            job = std::move(g_ready_worker_job);
                            g_ready_worker_job.reset();
                        }
                    }
                    if (job && job->generation == latest_gen) {
                        for (const auto& task : job->outputs) {
                            auto it = g_outputs.find(task.output);
                            if (it == g_outputs.end()) continue;
                            auto& out = it->second;
                            if (!out.configured || out.phys_w != task.phys_w || out.phys_h != task.phys_h)
                                continue;
                            start_crossfade_with_buffer(out, job->path, job->fade_ms, task.buffer);
                        }
                        if (any_output_fading()) set_timerfd_60fps(g_fade_timer_fd, true);
                        wallpaper::WallpaperDBus::instance().emit_wallpaper_changed(
                            job->path, job->mode, job->dynamic);
                    }
                    break;
                }
            }
        }
        // Outputs telemetry change (Mirror <-> Extend live toggle)
        if (outputs_inotify_fd >= 0 && outputs_wd >= 0) {
            for (int i = 0; i < nfds; ++i) {
                if (fds[i].fd == outputs_inotify_fd && (fds[i].revents & POLLIN)) {
                    alignas(struct inotify_event) char ibuf[4096];
                    bool saw_outputs = false;
                    while (true) {
                        const ssize_t n = ::read(outputs_inotify_fd, ibuf, sizeof(ibuf));
                        if (n <= 0) break;
                        for (ssize_t off = 0; off < n; ) {
                            const auto* ev = reinterpret_cast<const struct inotify_event*>(ibuf + off);
                            if (ev->len > 0 && std::strcmp(ev->name, "outputs") == 0) {
                                saw_outputs = true;
                            }
                            off += static_cast<ssize_t>(sizeof(struct inotify_event) + ev->len);
                        }
                    }
                    if (saw_outputs) {
                        sync_mirrored_output_surfaces();
                    }
                    break;
                }
            }
        }
    }

    // ── Clean shutdown ──
    log::info("[wallpaper] Shutting down...");
    if (outputs_inotify_fd >= 0) ::close(outputs_inotify_fd);
    g_running.store(false, std::memory_order_release);
    g_worker_cv.notify_all();
    if (worker_thread.joinable()) worker_thread.join();
    if (g_worker_eventfd >= 0) {
        ::close(g_worker_eventfd);
        g_worker_eventfd = -1;
    }
    for (auto& [_, out] : g_outputs) {
        if (out.layer_surf)  zwlr_layer_surface_v1_destroy(out.layer_surf);
        if (out.frac_scale)  wp_fractional_scale_v1_destroy(out.frac_scale);
        if (out.viewport)    wp_viewport_destroy(out.viewport);
        if (out.output)      wl_output_destroy(out.output);
    }
    g_outputs.clear();
    if (g_fade_timer_fd >= 0) ::close(g_fade_timer_fd);
    if (g_zoom_timer_fd >= 0) ::close(g_zoom_timer_fd);
    wallpaper::WallpaperDBus::instance().shutdown();
    wallpaper::ImageProvider::cache().clear();
    if (g_display) wl_display_disconnect(g_display);
    log::info("[wallpaper] tinexus-wallpaper exited cleanly.");
    return 0;
}
