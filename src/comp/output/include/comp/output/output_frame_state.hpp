// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP
#define TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP

extern "C" {
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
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

} // namespace tinexus::comp

#endif // TINEXUS_COMP_OUTPUT_FRAME_STATE_HPP
