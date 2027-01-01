// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP
#define TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP

#include <cmath>
#include <cstdint>

extern "C" {
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
}

namespace tinexus::comp {

// Build output state for a normal per-frame flip (composite or mirror).
// Never sets WLR_OUTPUT_STATE_ENABLED on an already-enabled output: wlroots
// treats a committed ENABLED flag as a modeset trigger, causing a full modeset
// on every frame on both atomic and legacy DRM backends.
inline void prepare_frame_flip_state(const struct wlr_output* output,
                                     struct wlr_output_state* state,
                                     struct wlr_buffer* buffer) noexcept {
    if (!state) {
        return;
    }
    if (output && !output->enabled) {
        wlr_output_state_set_enabled(state, true);
    }
    if (buffer) {
        wlr_output_state_set_buffer(state, buffer);
    }
}

// Compute the minimal subset of config flags that actually differ from the
// output's current state so identical mode/scale/transform/VRR updates become
// true no-ops (avoiding redundant modesets on both atomic and legacy DRM).
// Bit layout matches DisplayApplyPayload::flags:
//   bit 0: mode, bit 1: scale, bit 2: VRR, bit 3: night light/gamma, bit 4: transform.
inline uint8_t output_config_diff_flags(const struct wlr_output* output,
                                        uint8_t requested_flags,
                                        int32_t target_w,
                                        int32_t target_h,
                                        int32_t target_refresh_mhz,
                                        float target_scale,
                                        bool target_vrr,
                                        uint8_t target_transform,
                                        bool* out_needs_enable = nullptr) noexcept {
    if (!output) {
        if (out_needs_enable) *out_needs_enable = false;
        return 0;
    }
    const bool needs_enable = !output->enabled;
    if (out_needs_enable) {
        *out_needs_enable = needs_enable;
    }

    uint8_t diff = 0;

    if ((requested_flags & (1u << 0)) != 0 && target_w > 0 && target_h > 0) {
        const int32_t cur_w = output->current_mode ? output->current_mode->width : output->width;
        const int32_t cur_h = output->current_mode ? output->current_mode->height : output->height;
        const int32_t cur_mhz = output->current_mode ? output->current_mode->refresh : output->refresh;
        const int32_t eff_target_mhz = target_refresh_mhz > 0 ? target_refresh_mhz : cur_mhz;
        if (cur_w != target_w || cur_h != target_h ||
            (eff_target_mhz > 0 && cur_mhz != eff_target_mhz)) {
            diff |= (1u << 0);
        }
    }

    if ((requested_flags & (1u << 1)) != 0 && target_scale >= 0.5f && target_scale <= 4.0f) {
        if (std::fabs(output->scale - target_scale) > 1e-4f) {
            diff |= (1u << 1);
        }
    }

    if ((requested_flags & (1u << 2)) != 0 && output->adaptive_sync_supported) {
        const bool cur_vrr = (output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
        if (cur_vrr != target_vrr) {
            diff |= (1u << 2);
        }
    }

    if ((requested_flags & (1u << 3)) != 0) {
        diff |= (1u << 3);
    }

    if ((requested_flags & (1u << 4)) != 0) {
        const uint8_t cur_tr = static_cast<uint8_t>(output->transform % 8);
        const uint8_t req_tr = static_cast<uint8_t>(target_transform % 8);
        if (cur_tr != req_tr) {
            diff |= (1u << 4);
        }
    }

    return diff;
}

// Returns true when `output` is not yet attached to `layout`, is still
// auto-configured (so wlroots would reflow it when another output is placed
// manually), or its layout coordinates differ from `(x, y)`.
inline bool output_layout_needs_move(struct wlr_output_layout* layout,
                                     struct wlr_output* output,
                                     int32_t x,
                                     int32_t y) noexcept {
    if (!layout || !output) {
        return false;
    }
    struct wlr_output_layout_output* lo = wlr_output_layout_get(layout, output);
    if (!lo || lo->auto_configured) {
        return true;
    }
    return lo->x != x || lo->y != y;
}

struct OutputTelemetryMode {
    int32_t width{0};
    int32_t height{0};
    int32_t refresh_mhz{60000};
};

// Resolve mode metadata to publish in display telemetry.
// Active outputs always report current_mode; disabled outputs (which may have
// width=0, height=0, current_mode=nullptr on real DRM hardware) fall back to
// saved profile mode, then preferred mode, then the first advertised mode.
inline OutputTelemetryMode resolve_output_telemetry_mode(const struct wlr_output* output,
                                                       int32_t saved_w,
                                                       int32_t saved_h,
                                                       int32_t saved_mhz) noexcept {
    OutputTelemetryMode res{};
    if (!output) {
        return res;
    }

    if (output->enabled && output->current_mode) {
        res.width = output->current_mode->width;
        res.height = output->current_mode->height;
        res.refresh_mhz = output->current_mode->refresh > 0
            ? output->current_mode->refresh
            : (output->refresh > 0 ? output->refresh : 60000);
        return res;
    }

    int32_t w = output->current_mode ? output->current_mode->width : output->width;
    int32_t h = output->current_mode ? output->current_mode->height : output->height;
    int32_t mhz = output->current_mode ? output->current_mode->refresh : output->refresh;

    if (saved_w > 0 && saved_h > 0 && (!output->enabled || w <= 0 || h <= 0)) {
        res.width = saved_w;
        res.height = saved_h;
        res.refresh_mhz = saved_mhz > 0 ? saved_mhz : (mhz > 0 ? mhz : 60000);
        return res;
    }

    if (w <= 0 || h <= 0) {
        if (struct wlr_output_mode* pref =
                wlr_output_preferred_mode(const_cast<struct wlr_output*>(output))) {
            w = pref->width;
            h = pref->height;
            if (pref->refresh > 0) mhz = pref->refresh;
        }
    }
    if ((w <= 0 || h <= 0) && !wl_list_empty(&output->modes)) {
        struct wlr_output_mode* first = wl_container_of(output->modes.next, first, link);
        if (first && first->width > 0 && first->height > 0) {
            w = first->width;
            h = first->height;
            if (first->refresh > 0) mhz = first->refresh;
        }
    }

    res.width = w;
    res.height = h;
    res.refresh_mhz = mhz > 0 ? mhz : 60000;
    return res;
}

} // namespace tinexus::comp

#endif // TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP
