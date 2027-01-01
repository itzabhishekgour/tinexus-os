// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/output/display_config_store.hpp"
#include "comp/output/output.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <wayland-server-core.h>

extern "C" {
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_output.h>
#define static
#include <wlr/types/wlr_scene.h>
#undef static
}

namespace {

int fail(const std::string& msg) {
    std::fprintf(stderr, "FAIL: %s\n", msg.c_str());
    return 1;
}

class MockDelegate final : public tinexus::comp::IOutputCompositeDelegate {
public:
    void query_output_composite_info(struct wlr_output*, tinexus::comp::OutputCompositeInfo& out) override {
        out = {};
    }
    bool has_active_overlay_animations() const override { return false; }
    void step_overlay_animations(double) override {}
#ifdef TINEXUS_HAS_CONFIG_APPLIED_HOOK
    void on_output_config_applied(struct wlr_output* output, uint8_t flags) override {
        ++config_applied_count;
        last_output = output;
        last_flags = flags;
    }
#endif
    int config_applied_count{0};
    struct wlr_output* last_output{nullptr};
    uint8_t last_flags{0};
};

} // namespace

int main() {
    using namespace tinexus::comp;

    const std::string base = "/tmp/tinexus-deferred-out-test-" + std::to_string(::getpid());
    const std::string cfg_home = base + "/config";
    const std::string cfg_dir = cfg_home + "/tinexus";
    const std::string run_dir = base + "/run";
    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    std::filesystem::create_directories(cfg_dir, ec);
    std::filesystem::create_directories(run_dir, ec);

    ::setenv("XDG_CONFIG_HOME", cfg_home.c_str(), 1);
    ::setenv("XDG_RUNTIME_DIR", run_dir.c_str(), 1);

    // Seed disagreeing settings.toml (scale 1.5) and displays.toml (scale 1.0).
    {
        std::ofstream out(cfg_dir + "/settings.toml");
        out << "version = 1\n"
            << "display_scale_idx = 2\n"
            << "[display]\n"
            << "scale = 1.5\n";
    }
    {
        DisplayConfigStore store;
        DisplayLayoutProfile prof{};
        prof.profile_key = DisplayConfigStore::make_profile_key({"conn:HEADLESS-1"});
        prof.projection_mode = 0;
        prof.entries = {
            {"conn:HEADLESS-1", "HEADLESS-1", true, true, 0, 0, 1280, 720, 60000, 1.0f, 0, false, ""},
        };
        store.upsert_profile(prof);
        if (!store.save_atomic(cfg_dir + "/displays.toml")) {
            return fail("failed to save displays.toml");
        }
    }

    struct wl_display* display = wl_display_create();
    struct wl_event_loop* loop = wl_display_get_event_loop(display);
    struct wlr_backend* backend = wlr_headless_backend_create(loop);
    struct wlr_renderer* renderer = wlr_pixman_renderer_create();
    struct wlr_allocator* allocator = wlr_allocator_autocreate(backend, renderer);
    struct wlr_scene* scene = wlr_scene_create();
    struct wlr_output* wlr_out = wlr_headless_add_output(backend, 1280, 720);
    if (!display || !backend || !renderer || !allocator || !scene || !wlr_out) {
        return fail("headless wlroots setup failed");
    }
    wlr_scene_output_create(scene, wlr_out);

    MockDelegate delegate;
    TinexusOutput out(wlr_out, allocator, renderer, scene);
    out.set_composite_delegate(&delegate);

    // Test 1: initialize() must use displays.toml (1.0), NOT stale settings.toml (1.5).
    if (!out.initialize()) return fail("TinexusOutput::initialize failed");
    if (std::fabs(wlr_out->scale - 1.0f) > 0.01f) {
        std::fprintf(stderr, "FAIL: initialize() applied stale scale %.2f (expected 1.00 from displays.toml)\n",
                     static_cast<double>(wlr_out->scale));
        std::filesystem::remove_all(base, ec);
        return 1;
    }

    // Test 2: "page-flip is already pending" deferred scale apply across 100/125/150/200.
    const float scales[] = {1.25f, 1.5f, 2.0f, 1.0f};
    for (float target_scale : scales) {
        bool applied_cb = false;
        bool applied_ok = false;
        const int prev_hooks = delegate.config_applied_count;

        // Simulate DRM page-flip already in flight ("a page-flip is already pending").
        wlr_out->frame_pending = true;
        const bool req_ok = out.request_display_config(
            1280, 720, 60000, target_scale, false, false, (1u << 1),
            [&](bool ok) { applied_cb = true; applied_ok = ok; });
        if (!req_ok) return fail("request_display_config returned false while frame_pending");
        if (applied_cb) return fail("on_applied fired prematurely while frame_pending=true");
        if (delegate.config_applied_count != prev_hooks) {
            return fail("post-apply hook fired prematurely while frame_pending=true");
        }

        // Next vblank: page-flip completes, frame() runs deferred m_pending_config.
        wlr_out->frame_pending = false;
        out.frame();

        if (!applied_cb || !applied_ok) {
            return fail("deferred on_applied callback did not succeed for scale " + std::to_string(target_scale));
        }
        if (std::fabs(wlr_out->scale - target_scale) > 0.01f) {
            return fail("deferred scale mismatch: got " + std::to_string(wlr_out->scale) +
                        " expected " + std::to_string(target_scale));
        }
#ifdef TINEXUS_HAS_CONFIG_APPLIED_HOOK
        if (delegate.config_applied_count != prev_hooks + 1 ||
            delegate.last_output != wlr_out ||
            (delegate.last_flags & (1u << 1)) == 0) {
            return fail("on_output_config_applied hook did not fire for deferred scale " +
                        std::to_string(target_scale));
        }
#endif
    }

    // Test 3: pure night-light deferred update must NOT trigger layout hook.
#ifdef TINEXUS_HAS_CONFIG_APPLIED_HOOK
    const int hooks_before_nl = delegate.config_applied_count;
    wlr_out->frame_pending = true;
    out.request_display_config(1280, 720, 60000, 1.0f, false, true, (1u << 3), {}, 4200);
    wlr_out->frame_pending = false;
    out.frame();
    if (delegate.config_applied_count != hooks_before_nl) {
        return fail("pure night-light deferred commit unexpectedly fired layout post-apply hook");
    }
#endif

    // Test 4: identical mode/scale/vrr/transform request must be a true no-op (zero wlr_output commits).
    {
        struct CommitCounter {
            struct wl_listener listener{};
            int count{0};
            static void handle(struct wl_listener* l, void*) {
                CommitCounter* self = wl_container_of(l, self, listener);
                ++self->count;
            }
        } cc{};
        cc.listener.notify = CommitCounter::handle;
        wl_signal_add(&wlr_out->events.commit, &cc.listener);

        const int32_t cur_w = wlr_out->current_mode ? wlr_out->current_mode->width : wlr_out->width;
        const int32_t cur_h = wlr_out->current_mode ? wlr_out->current_mode->height : wlr_out->height;
        const int32_t cur_mhz = wlr_out->current_mode ? wlr_out->current_mode->refresh : wlr_out->refresh;
        const bool cur_vrr = (wlr_out->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
        const uint8_t cur_tr = static_cast<uint8_t>(wlr_out->transform % 8);
        bool cb_ok = false;
        out.request_display_config(
            cur_w, cur_h, cur_mhz, wlr_out->scale, cur_vrr, false,
            (1u << 0) | (1u << 1) | (1u << 2) | (1u << 4),
            [&](bool ok) { cb_ok = ok; }, 4000, cur_tr);
        wl_list_remove(&cc.listener.link);
        if (!cb_ok) {
            return fail("identical request_display_config callback returned false");
        }
        if (cc.count != 0) {
            return fail("identical request_display_config triggered " + std::to_string(cc.count) +
                        " redundant wlr_output commit(s)");
        }
    }

    wlr_scene_node_destroy(&scene->tree.node);
    wlr_allocator_destroy(allocator);
    wlr_renderer_destroy(renderer);
    wlr_backend_destroy(backend);
    wl_display_destroy(display);
    std::filesystem::remove_all(base, ec);

    std::printf("PASS: test_deferred_output_config\n");
    return 0;
}
