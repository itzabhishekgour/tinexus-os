// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/output/output_frame_state.hpp"
#include "comp/render/frame_scheduler.hpp"

#include <cstdio>
#include <cstdlib>
#include <wayland-server-core.h>

extern "C" {
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
}

namespace {

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::abort();
    }
}

void test_prepare_frame_flip_state_flags() {
    struct wlr_output out{};
    struct wlr_output_state state{};

    // Enabled output: normal flip must NOT set WLR_OUTPUT_STATE_ENABLED (no per-frame modeset).
    out.enabled = true;
    wlr_output_state_init(&state);
    tinexus::comp::prepare_frame_flip_state(&out, &state, nullptr);
    check((state.committed & WLR_OUTPUT_STATE_ENABLED) == 0,
          "enabled output normal frame must not commit WLR_OUTPUT_STATE_ENABLED");
    wlr_output_state_finish(&state);

    // Disabled output (e.g. after DPMS off): must request enable.
    out.enabled = false;
    wlr_output_state_init(&state);
    tinexus::comp::prepare_frame_flip_state(&out, &state, nullptr);
    check((state.committed & WLR_OUTPUT_STATE_ENABLED) != 0,
          "disabled output frame must commit WLR_OUTPUT_STATE_ENABLED");
    check(state.enabled,
          "disabled output frame must set state.enabled = true");
    wlr_output_state_finish(&state);
}

void test_headless_enable_dpms_and_flips() {
    struct wl_display* display = wl_display_create();
    check(display != nullptr, "wl_display_create failed");
    struct wl_event_loop* loop = wl_display_get_event_loop(display);
    struct wlr_backend* backend = wlr_headless_backend_create(loop);
    check(backend != nullptr, "wlr_headless_backend_create failed");

    struct wlr_renderer* renderer = wlr_pixman_renderer_create();
    check(renderer != nullptr, "wlr_pixman_renderer_create failed");
    struct wlr_allocator* allocator = wlr_allocator_autocreate(backend, renderer);
    check(allocator != nullptr, "wlr_allocator_autocreate failed");

    struct wlr_output* output = wlr_headless_add_output(backend, 640, 480);
    check(output != nullptr, "wlr_headless_add_output failed");
    check(wlr_output_init_render(output, allocator, renderer), "wlr_output_init_render failed");

    // 1. Explicit initial enable (hotplug / boot).
    {
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, true);
        wlr_output_state_set_custom_mode(&st, 640, 480, 60000);
        check(wlr_output_commit_state(output, &st), "initial enable commit failed");
        wlr_output_state_finish(&st);
    }
    check(output->enabled, "output should be enabled after initial commit");

    check(wlr_output_configure_primary_swapchain(output, nullptr, &output->swapchain) && output->swapchain,
          "configure primary swapchain failed");

    // 2. Normal frame flips must NOT request a modeset (WLR_OUTPUT_STATE_ENABLED == 0).
    for (int i = 0; i < 3; ++i) {
        struct wlr_buffer* buf = wlr_swapchain_acquire(output->swapchain);
        check(buf != nullptr, "swapchain acquire failed");
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        tinexus::comp::prepare_frame_flip_state(output, &st, buf);
        check((st.committed & WLR_OUTPUT_STATE_ENABLED) == 0,
              "normal headless frame must not set WLR_OUTPUT_STATE_ENABLED");
        check((st.committed & WLR_OUTPUT_STATE_BUFFER) != 0,
              "normal headless frame must set WLR_OUTPUT_STATE_BUFFER");
        check(wlr_output_commit_state(output, &st), "normal frame flip commit failed");
        wlr_output_state_finish(&st);
        wlr_buffer_unlock(buf);
    }

    // 3. DPMS off -> re-enable via prepare_frame_flip_state.
    {
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, false);
        check(wlr_output_commit_state(output, &st), "DPMS off commit failed");
        wlr_output_state_finish(&st);
    }
    check(!output->enabled, "output should be disabled after DPMS off");

    {
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        tinexus::comp::prepare_frame_flip_state(output, &st, nullptr);
        check((st.committed & WLR_OUTPUT_STATE_ENABLED) != 0 && st.enabled,
              "re-enable frame after DPMS off must set WLR_OUTPUT_STATE_ENABLED");
        check(wlr_output_configure_primary_swapchain(output, &st, &output->swapchain) && output->swapchain,
              "reconfigure primary swapchain for re-enable failed");
        struct wlr_buffer* buf = wlr_swapchain_acquire(output->swapchain);
        check(buf != nullptr, "swapchain acquire for re-enable failed");
        wlr_output_state_set_buffer(&st, buf);
        check((st.committed & WLR_OUTPUT_STATE_BUFFER) != 0,
              "re-enable frame must set WLR_OUTPUT_STATE_BUFFER");
        check(wlr_output_commit_state(output, &st), "re-enable frame commit failed");
        wlr_output_state_finish(&st);
        wlr_buffer_unlock(buf);
    }
    check(output->enabled, "output should be enabled again after DPMS resume");

    // 4. Subsequent normal frame flip must again omit WLR_OUTPUT_STATE_ENABLED.
    {
        struct wlr_buffer* buf = wlr_swapchain_acquire(output->swapchain);
        check(buf != nullptr, "swapchain acquire post-resume failed");
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        tinexus::comp::prepare_frame_flip_state(output, &st, buf);
        check((st.committed & WLR_OUTPUT_STATE_ENABLED) == 0,
              "post-resume normal frame must not set WLR_OUTPUT_STATE_ENABLED");
        check(wlr_output_commit_state(output, &st), "post-resume frame commit failed");
        wlr_output_state_finish(&st);
        wlr_buffer_unlock(buf);
    }

    wlr_output_destroy(output);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wlr_backend_destroy(backend);
    wl_display_destroy(display);
}

void test_per_output_refresh_rates() {
    auto& sched = tinexus::comp::FrameScheduler::instance();
    sched.set_output_refresh_rate("out-primary", 120);
    check(sched.target_refresh_rate() == 120, "primary 120 Hz should set target_refresh_rate to 120");
    check(sched.output_refresh_rate("out-primary") == 120, "primary output rate should be 120 Hz");

    // Connecting a slower secondary display must NOT drop the global target or primary rate.
    sched.set_output_refresh_rate("out-secondary", 60);
    check(sched.target_refresh_rate() == 120, "secondary 60 Hz must not overwrite 120 Hz target");
    check(sched.output_refresh_rate("out-primary") == 120, "primary output rate must remain 120 Hz");
    check(sched.output_refresh_rate("out-secondary") == 60, "secondary output rate should be 60 Hz");

    // Removing the faster display should drop target to the remaining 60 Hz output.
    sched.remove_output_refresh_rate("out-primary");
    check(sched.target_refresh_rate() == 60, "removing 120 Hz output should leave target at 60 Hz");
    sched.remove_output_refresh_rate("out-secondary");
}

} // namespace

int main() {
    test_prepare_frame_flip_state_flags();
    test_headless_enable_dpms_and_flips();
    test_per_output_refresh_rates();
    std::printf("PASS: test_output_frame_state\n");
    return 0;
}
