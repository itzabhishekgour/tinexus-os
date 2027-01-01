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

void test_config_diff_and_layout_noop() {
    struct wlr_output out{};
    out.enabled = true;
    out.width = 1920;
    out.height = 1080;
    out.refresh = 120000;
    out.scale = 1.0f;
    out.transform = WL_OUTPUT_TRANSFORM_NORMAL;
    out.adaptive_sync_supported = true;
    out.adaptive_sync_status = WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;

    bool needs_enable = true;
    const uint8_t all_flags = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 4);
    check(tinexus::comp::output_config_diff_flags(
              &out, all_flags, 1920, 1080, 120000, 1.0f, false, 0, &needs_enable) == 0 &&
              !needs_enable,
          "identical output config must return zero diff flags and needs_enable=false");

    // Changing only scale sets only bit 1 (no mode/enabled/vrr/transform).
    check(tinexus::comp::output_config_diff_flags(
              &out, all_flags, 1920, 1080, 120000, 1.5f, false, 0, &needs_enable) == (1u << 1) &&
              !needs_enable,
          "scale-only change must set only bit 1");

    // Changing only refresh sets only bit 0.
    check(tinexus::comp::output_config_diff_flags(
              &out, all_flags, 1920, 1080, 60000, 1.0f, false, 0, &needs_enable) == (1u << 0),
          "refresh-only change must set only bit 0");

    // Changing only VRR sets only bit 2.
    check(tinexus::comp::output_config_diff_flags(
              &out, all_flags, 1920, 1080, 120000, 1.0f, true, 0, &needs_enable) == (1u << 2),
          "vrr-only change must set only bit 2");

    // Changing only transform sets only bit 4.
    check(tinexus::comp::output_config_diff_flags(
              &out, all_flags, 1920, 1080, 120000, 1.0f, false, 1, &needs_enable) == (1u << 4),
          "transform-only change must set only bit 4");

    // Layout position no-op check on a real wlr_output_layout.
    struct wl_display* display = wl_display_create();
    struct wl_event_loop* loop = wl_display_get_event_loop(display);
    struct wlr_backend* backend = wlr_headless_backend_create(loop);
    struct wlr_output* h_out = wlr_headless_add_output(backend, 1920, 1080);
    struct wlr_output* h_ext = wlr_headless_add_output(backend, 1366, 768);
    {
        struct wlr_output_state st{};
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, true);
        wlr_output_state_set_custom_mode(&st, 1920, 1080, 60000);
        check(wlr_output_commit_state(h_out, &st), "enable h_out failed");
        wlr_output_state_finish(&st);

        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, true);
        wlr_output_state_set_custom_mode(&st, 1366, 768, 60000);
        check(wlr_output_commit_state(h_ext, &st), "enable h_ext failed");
        wlr_output_state_finish(&st);
    }
    struct wlr_output_layout* layout = wlr_output_layout_create(display);
    check(tinexus::comp::output_layout_needs_move(layout, h_out, 0, 0),
          "unattached output must need layout attach");

    // add_auto places h_out at (0, 0) with auto_configured=true.
    // output_layout_needs_move() MUST still return true so pinning it at (0, 0)
    // converts it to manual placement; otherwise manually adding h_ext at (1920, 0)
    // causes wlroots to reflow h_out to (3286, 0).
    struct wlr_output_layout_output* lo_primary = wlr_output_layout_add_auto(layout, h_out);
    check(lo_primary != nullptr && lo_primary->auto_configured,
          "add_auto should mark output auto_configured=true");
    check(tinexus::comp::output_layout_needs_move(layout, h_out, 0, 0),
          "auto_configured output at (0, 0) must still require manual pin");
    if (tinexus::comp::output_layout_needs_move(layout, h_out, 0, 0)) {
        wlr_output_layout_add(layout, h_out, 0, 0);
    }
    check(!tinexus::comp::output_layout_needs_move(layout, h_out, 0, 0),
          "manually pinned output at (0, 0) must be a layout no-op");
    wlr_output_layout_add(layout, h_ext, 1920, 0);
    struct wlr_box box_a{};
    struct wlr_box box_b{};
    wlr_output_layout_get_box(layout, h_out, &box_a);
    wlr_output_layout_get_box(layout, h_ext, &box_b);
    check(box_a.x == 0 && box_a.y == 0,
          "primary output must remain at (0, 0) after manual placement of secondary");
    check(box_b.x == 1920 && box_b.y == 0,
          "secondary output must sit at (1920, 0)");

    wlr_output_layout_add(layout, h_out, 100, 50);
    check(!tinexus::comp::output_layout_needs_move(layout, h_out, 100, 50),
          "output already manually placed at (100, 50) must be a layout no-op");
    check(tinexus::comp::output_layout_needs_move(layout, h_out, 200, 50),
          "output moved to (200, 50) must need move");
    wlr_output_layout_destroy(layout);
    wlr_output_destroy(h_ext);
    wlr_output_destroy(h_out);
    wlr_backend_destroy(backend);
    wl_display_destroy(display);
}

void test_disabled_output_telemetry_fallback() {
    struct wlr_output out{};
    wl_list_init(&out.modes);
    out.enabled = false;
    out.width = 0;
    out.height = 0;
    out.refresh = 0;
    out.current_mode = nullptr;

    struct wlr_output_mode m_first{};
    m_first.width = 1280;
    m_first.height = 720;
    m_first.refresh = 60000;
    m_first.preferred = false;
    wl_list_insert(out.modes.prev, &m_first.link);

    struct wlr_output_mode m_pref{};
    m_pref.width = 1366;
    m_pref.height = 768;
    m_pref.refresh = 59964;
    m_pref.preferred = true;
    wl_list_insert(out.modes.prev, &m_pref.link);

    // 1. Saved profile mode wins for disabled output with 0x0 current geometry.
    auto r_saved = tinexus::comp::resolve_output_telemetry_mode(&out, 1600, 900, 75000);
    check(r_saved.width == 1600 && r_saved.height == 900 && r_saved.refresh_mhz == 75000,
          "disabled 0x0 output must prefer saved mode");

    // 2. Without saved mode, fall back to preferred mode (never 0x0).
    auto r_pref = tinexus::comp::resolve_output_telemetry_mode(&out, 0, 0, 0);
    check(r_pref.width == 1366 && r_pref.height == 768 && r_pref.refresh_mhz == 59964,
          "disabled 0x0 output without saved mode must fall back to preferred mode");

    // 3. Without saved or preferred mode, fall back to first advertised mode.
    m_pref.preferred = false;
    auto r_first = tinexus::comp::resolve_output_telemetry_mode(&out, 0, 0, 0);
    check(r_first.width == 1280 && r_first.height == 720 && r_first.refresh_mhz == 60000,
          "disabled 0x0 output without preferred mode must fall back to first mode");

    // 4. Enabled output with current_mode always reports current_mode verbatim.
    out.enabled = true;
    out.current_mode = &m_first;
    auto r_cur = tinexus::comp::resolve_output_telemetry_mode(&out, 1600, 900, 75000);
    check(r_cur.width == 1280 && r_cur.height == 720 && r_cur.refresh_mhz == 60000,
          "enabled output with current_mode must report current_mode");
}

} // namespace

int main() {
    test_prepare_frame_flip_state_flags();
    test_headless_enable_dpms_and_flips();
    test_per_output_refresh_rates();
    test_config_diff_and_layout_noop();
    test_disabled_output_telemetry_fallback();
    std::printf("PASS: test_output_frame_state\n");
    return 0;
}
