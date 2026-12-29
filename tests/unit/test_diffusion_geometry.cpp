// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/animation/diffusion_geometry.hpp"
#include "comp/animation/launch_id.hpp"
#include "comp/animation/animation_manager.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

using namespace tinexus::comp;

namespace {

constexpr double kEps = 1e-6;

bool near(double a, double b, double eps = kEps) noexcept {
    return std::abs(a - b) <= eps;
}

void test_t_zero_zero_height_all_disabled() {
    const DiffusionRect win{120.0, 96.0, 800.0, 600.0};
    const DiffusionPadding pad{32.0, 22.0, 32.0, 42.0};
    const DiffusionFrame f = compute_diffusion_frame(win, pad, 960.0, 16.0, 0.0, 40);

    assert(near(f.shape, 1.0));
    assert(near(f.slide, 1.0));
    assert(near(f.win_top, 16.0));
    assert(near(f.win_bottom, 16.0));
    assert(near(f.padded_top, 16.0));
    assert(near(f.padded_bottom, 16.0));
    assert(f.strips.size() == 40);
    assert(f.visible_strip_count == 0);
    for (const auto& s : f.strips) {
        assert(!s.enabled);
        assert(s.dst_h == 0);
    }
    std::cout << "[PASS] test_t_zero_zero_height_all_disabled" << std::endl;
}

void test_t_one_equals_padded_rect_and_source_boxes() {
    const DiffusionRect win{120.0, 96.0, 800.0, 600.0};
    const DiffusionPadding pad{32.0, 22.0, 32.0, 42.0};
    const double expect_x = win.x - pad.left;
    const double expect_y = win.y - pad.top;
    const double expect_w = win.w + pad.left + pad.right;
    const double expect_h = win.h + pad.top + pad.bottom;

    const DiffusionFrame f = compute_diffusion_frame(win, pad, 960.0, 16.0, 1.0, 40);
    assert(near(f.shape, 0.0));
    assert(near(f.slide, 0.0));
    assert(near(f.padded_top, expect_y));
    assert(near(f.padded_bottom, expect_y + expect_h));
    assert(near(f.snap_w, expect_w));
    assert(near(f.snap_h, expect_h));
    assert(f.visible_strip_count == 40);

    int32_t prev_dst_end = static_cast<int32_t>(std::lround(expect_y));
    double prev_src_end = 0.0;
    for (size_t i = 0; i < f.strips.size(); ++i) {
        const auto& s = f.strips[i];
        assert(s.enabled);
        assert(s.dst_x == static_cast<int32_t>(std::lround(expect_x)));
        assert(s.dst_w == static_cast<int32_t>(std::lround(expect_w)));
        assert(s.dst_y == prev_dst_end);
        assert(s.dst_h > 0);
        prev_dst_end = s.dst_y + s.dst_h;

        assert(near(s.src_x, 0.0));
        assert(near(s.src_w, expect_w));
        assert(near(s.src_y, prev_src_end));
        assert(s.src_h > 0.0);
        prev_src_end = s.src_y + s.src_h;
    }
    assert(prev_dst_end == static_cast<int32_t>(std::lround(expect_y + expect_h)));
    assert(near(prev_src_end, expect_h));
    std::cout << "[PASS] test_t_one_equals_padded_rect_and_source_boxes" << std::endl;
}

void test_t_one_without_shadow_matches_window_rect() {
    const DiffusionRect win{24.0, 52.0, 1024.0, 720.0};
    const DiffusionPadding pad{};
    const DiffusionFrame f = compute_diffusion_frame(win, pad, 640.0, 16.0, 1.0, 40);

    assert(f.visible_strip_count == 40);
    assert(f.strips.front().dst_y == 52);
    assert(f.strips.back().dst_y + f.strips.back().dst_h == 772);
    for (const auto& s : f.strips) {
        assert(s.dst_x == 24);
        assert(s.dst_w == 1024);
        assert(near(s.src_w, 1024.0));
    }
    std::cout << "[PASS] test_t_one_without_shadow_matches_window_rect" << std::endl;
}

void test_no_gaps_and_shadow_pad_scaling_mid_animation() {
    const DiffusionRect win{100.0, 200.0, 800.0, 600.0};
    const DiffusionPadding pad{32.0, 22.0, 32.0, 42.0};
    const double logo_x = 960.0;
    const double logo_y = 16.0;

    for (double t : {0.05, 0.15, 0.25, 0.40, 0.50, 0.65, 0.75, 0.90}) {
        const DiffusionFrame f = compute_diffusion_frame(win, pad, logo_x, logo_y, t, 40);
        int32_t last_enabled_end = 0;
        bool saw_enabled = false;
        for (const auto& s : f.strips) {
            if (!s.enabled) {
                assert(s.dst_h == 0);
                continue;
            }
            assert(s.dst_h > 0);
            assert(s.dst_w >= 1);
            if (saw_enabled) {
                assert(s.dst_y == last_enabled_end);
            }
            last_enabled_end = s.dst_y + s.dst_h;
            saw_enabled = true;
        }
        if (t > 0.25) {
            assert(saw_enabled);
        }
        const double sy = (f.win_bottom - f.win_top) / win.h;
        assert(near(f.win_top - f.padded_top, pad.top * sy));
        assert(near(f.padded_bottom - f.win_bottom, pad.bottom * sy));
    }

    // Verify funnel narrows at top near logo compared to bottom at t=0.5
    const DiffusionFrame mid = compute_diffusion_frame(win, pad, logo_x, logo_y, 0.5, 40);
    assert(mid.visible_strip_count > 10);
    const auto* first_vis = &mid.strips.front();
    for (const auto& s : mid.strips) {
        if (s.enabled) {
            first_vis = &s;
            break;
        }
    }
    const auto* last_vis = &mid.strips.back();
    for (auto it = mid.strips.rbegin(); it != mid.strips.rend(); ++it) {
        if (it->enabled) {
            last_vis = &(*it);
            break;
        }
    }
    assert(first_vis->dst_w < last_vis->dst_w);
    std::cout << "[PASS] test_no_gaps_and_shadow_pad_scaling_mid_animation" << std::endl;
}

void test_edge_cases_and_strip_parsing() {
    // Window above logo.y must not divide by zero or produce NaN
    const DiffusionRect above{100.0, -50.0, 200.0, 40.0};
    const DiffusionFrame fa = compute_diffusion_frame(above, {}, 960.0, 16.0, 0.5, 40);
    for (const auto& s : fa.strips) {
        assert(std::isfinite(s.src_y));
        assert(std::isfinite(s.src_h));
    }

    // Very tiny height disables zero-height strips cleanly
    const DiffusionRect tiny{100.0, 100.0, 100.0, 4.0};
    const DiffusionFrame ft = compute_diffusion_frame(tiny, {}, 960.0, 16.0, 0.8, 40);
    assert(ft.visible_strip_count <= 40);
    assert(ft.visible_strip_count > 0);
    for (const auto& s : ft.strips) {
        if (!s.enabled) assert(s.dst_h == 0);
    }

    // Strip count env parsing & clamping
    assert(parse_diffusion_strip_count(nullptr) == 40);
    assert(parse_diffusion_strip_count("") == 40);
    assert(parse_diffusion_strip_count("abc") == 40);
    assert(parse_diffusion_strip_count("0") == 40);
    assert(parse_diffusion_strip_count("2") == kMinDiffusionStripCount);
    assert(parse_diffusion_strip_count("500") == kMaxDiffusionStripCount);
    assert(parse_diffusion_strip_count("24") == 24);
    std::cout << "[PASS] test_edge_cases_and_strip_parsing" << std::endl;
}

void test_animation_manager_on_cancel_and_replace() {
    auto& mgr = AnimationManager::instance();
    mgr.cancel_all();
    mgr.set_frame_scheduler(nullptr);

    int cancel_count = 0;
    WindowAnimation a1;
    a1.window_id = 777;
    a1.type = WindowAnimationType::OpenDiffusion;
    a1.duration_sec = 0.600;
    a1.use_monotonic_clock = true;
    a1.on_cancel = [&cancel_count](const WindowAnimation& a) {
        assert(a.window_id == 777);
        ++cancel_count;
    };
    mgr.start_animation(a1);
    assert(mgr.has_active_animations());

    // First tick with huge dt after idle must NOT skip animation when use_monotonic_clock=true
    mgr.tick(2.5);
    assert(mgr.has_active_animations());
    const auto* cur = mgr.get_animation(777);
    assert(cur != nullptr);
    assert(cur->elapsed_sec < 0.05);

    // Replacing same window_id must invoke previous on_cancel
    int cancel_count_2 = 0;
    WindowAnimation a2;
    a2.window_id = 777;
    a2.type = WindowAnimationType::Maximize;
    a2.duration_sec = 0.250;
    a2.on_cancel = [&cancel_count_2](const WindowAnimation&) {
        ++cancel_count_2;
    };
    mgr.start_animation(a2);
    assert(cancel_count == 1);
    assert(cancel_count_2 == 0);

    // Explicit cancel invokes new animation's on_cancel
    mgr.cancel_animation(777);
    assert(cancel_count_2 == 1);
    assert(!mgr.has_active_animations());

    // cancel_all invokes on_cancel as well
    int cancel_count_3 = 0;
    WindowAnimation a3;
    a3.window_id = 888;
    a3.type = WindowAnimationType::OpenDiffusion;
    a3.duration_sec = 0.600;
    a3.on_cancel = [&cancel_count_3](const WindowAnimation&) {
        ++cancel_count_3;
    };
    mgr.start_animation(a3);
    mgr.cancel_all();
    assert(cancel_count_3 == 1);
    assert(!mgr.has_active_animations());

    std::cout << "[PASS] test_animation_manager_on_cancel_and_replace" << std::endl;
}

void test_monotonic_clock_completes_after_duration() {
    auto& mgr = AnimationManager::instance();
    mgr.cancel_all();
    mgr.set_frame_scheduler(nullptr);

    bool completed = false;
    WindowAnimation a;
    a.window_id = 999;
    a.type = WindowAnimationType::OpenDiffusion;
    a.duration_sec = 0.030;
    a.use_monotonic_clock = true;
    a.on_complete = [&completed](const WindowAnimation&) {
        completed = true;
    };
    mgr.start_animation(a);
    mgr.tick(0.5); // huge first dt — must anchor at now, not skip
    assert(!completed);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    mgr.tick(0.001);
    assert(completed);
    assert(!mgr.has_active_animations());
    std::cout << "[PASS] test_monotonic_clock_completes_after_duration" << std::endl;
}

void test_diffusion_mesh_bounds_and_shared_rows() {
    const DiffusionRect win{24.0, 52.0, 1040.0, 700.0};
    const DiffusionPadding pad{32.0, 22.0, 32.0, 42.0};
    const DiffusionRect canvas = compute_diffusion_canvas_bounds(win, pad, 960.0, 16.0);
    assert(canvas.x <= win.x - pad.left);
    assert(canvas.y <= 16.0 - pad.top);
    assert(canvas.x + canvas.w >= win.x + win.w + pad.right);
    assert(canvas.y + canvas.h >= win.y + win.h + pad.bottom);

    const DiffusionMeshParams m0 = compute_diffusion_mesh(win, pad, canvas, 960.0, 16.0, 0.0, 64);
    assert(!m0.visible);
    assert(m0.vertices.empty());

    const DiffusionMeshParams m_mid = compute_diffusion_mesh(win, pad, canvas, 960.0, 16.0, 0.5, 64);
    assert(m_mid.visible);
    assert(m_mid.vertices.size() == 65 * 2);
    for (const auto& v : m_mid.vertices) {
        assert(std::isfinite(v.x) && std::isfinite(v.y));
        assert(v.x >= -0.5f && v.x <= static_cast<float>(canvas.w) + 0.5f);
        assert(v.y >= -0.5f && v.y <= static_cast<float>(canvas.h) + 0.5f);
    }
    // Top row must be narrower than bottom row at t=0.5
    const float top_w = m_mid.vertices[1].x - m_mid.vertices[0].x;
    const float bot_w = m_mid.vertices.back().x - m_mid.vertices[m_mid.vertices.size() - 2].x;
    assert(top_w < bot_w);

    const DiffusionMeshParams m1 = compute_diffusion_mesh(win, pad, canvas, 960.0, 16.0, 1.0, 64);
    assert(m1.visible);
    assert(near(m1.shape, 0.0));
    assert(near(m1.padded_top, win.y - pad.top));
    assert(near(m1.padded_bottom, win.y + win.h + pad.bottom));
    std::cout << "[PASS] test_diffusion_mesh_bounds_and_shared_rows" << std::endl;
}

void test_launch_id_quotes_and_startup_wm_class_aliases() {
    assert(strip_exec_quotes("\"/opt/folio/folio\"") == "/opt/folio/folio");
    assert(strip_exec_quotes("'/usr/bin/app'") == "/usr/bin/app");
    assert(extract_canonical_launch_id("\"/opt/folio/folio\" %u") == "folio");
    assert(extract_canonical_launch_id("env MOZ_ENABLE_WAYLAND=1 firefox %u") == "firefox");
    assert(extract_canonical_launch_id("/usr/bin/google-chrome-stable %U") == "google-chrome-stable");
    assert(extract_canonical_launch_id("'/opt/My App/my-app' --flag") == "my-app");

    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / "tinexus-test-launch-aliases";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    {
        std::ofstream f(tmp / "google-chrome.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Google Chrome\n"
             "Exec=/usr/bin/google-chrome-stable %U\n"
             "StartupWMClass=google-chrome\n";
    }
    {
        std::ofstream f(tmp / "folio.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Folio\n"
             "Exec=\"/opt/folio/folio\" %u\n"
             "StartupWMClass=folio\n";
    }
    {
        std::ofstream f(tmp / "hidden.desktop");
        f << "[Desktop Entry]\nType=Application\nHidden=true\n"
             "Exec=/usr/bin/google-chrome-stable\n"
             "StartupWMClass=should-not-appear\n";
    }
    const auto chrome_aliases = resolve_desktop_startup_wm_classes(
        "google-chrome-stable", {tmp.string()});
    assert(chrome_aliases.size() == 1);
    assert(chrome_aliases[0] == "google-chrome");

    // Same Exec and StartupWMClass produces zero redundant aliases
    const auto folio_aliases = resolve_desktop_startup_wm_classes(
        "folio", {tmp.string()});
    assert(folio_aliases.empty());

    fs::remove_all(tmp, ec);
    std::cout << "[PASS] test_launch_id_quotes_and_startup_wm_class_aliases" << std::endl;
}

void test_diagonal_sweep_blend_and_edge_parity() {
    const double out_w = 1920.0;
    const double logo_x = 960.0;
    const double logo_y = 16.0;

    // Small window (<= 60% of output width): exponents stay exactly 1.0 (unchanged)
    const DiffusionEdgeExponents small_exps = compute_diffusion_edge_exponents(800.0, out_w);
    assert(near(small_exps.left, 1.0));
    assert(near(small_exps.right, 1.0));
    const DiffusionRect small_win{24.0, 52.0, 800.0, 600.0};
    const DiffusionFrame f_small_default = compute_diffusion_frame(small_win, {}, logo_x, logo_y, 0.5, 40);
    const DiffusionFrame f_small_with_out = compute_diffusion_frame(small_win, {}, logo_x, logo_y, 0.5, 40, kDefaultDiffusionNeckHalfWidth, out_w);
    for (size_t i = 0; i < f_small_default.strips.size(); ++i) {
        assert(f_small_default.strips[i].dst_x == f_small_with_out.strips[i].dst_x);
        assert(f_small_default.strips[i].dst_w == f_small_with_out.strips[i].dst_w);
    }

    // Large window (>= 90% of output width, e.g. maximized): full diagonal sweep exponents
    const DiffusionEdgeExponents max_exps = compute_diffusion_edge_exponents(1920.0, out_w);
    assert(near(max_exps.left, kDefaultDiffusionLeftEdgeExponent));
    assert(near(max_exps.right, kDefaultDiffusionRightEdgeExponent));

    // Mid-blend (75% of output width): w = smoothstep(0.5) = 0.5
    const DiffusionEdgeExponents mid_exps = compute_diffusion_edge_exponents(0.75 * out_w, out_w);
    assert(near(mid_exps.left, 0.5 * (1.0 + kDefaultDiffusionLeftEdgeExponent)));
    assert(near(mid_exps.right, 0.5 * (1.0 + kDefaultDiffusionRightEdgeExponent)));

    // Right side opens faster than left side on maximized window at t=0.5, and stays in bounds
    const DiffusionRect max_win{0.0, 32.0, 1920.0, 1048.0};
    const DiffusionRect canvas = compute_diffusion_canvas_bounds(max_win, {}, logo_x, logo_y);
    const DiffusionMeshParams mesh_mid = compute_diffusion_mesh(max_win, {}, canvas, logo_x, logo_y, 0.5, 64, kDefaultDiffusionNeckHalfWidth, out_w);
    assert(near(mesh_mid.left_exp, kDefaultDiffusionLeftEdgeExponent));
    assert(near(mesh_mid.right_exp, kDefaultDiffusionRightEdgeExponent));
    const DiffusionFrame f_max_mid = compute_diffusion_frame(max_win, {}, logo_x, logo_y, 0.5, 40, kDefaultDiffusionNeckHalfWidth, out_w);
    const DiffusionFrame f_max_sym = compute_diffusion_frame(max_win, {}, logo_x, logo_y, 0.5, 40);
    // Pick a middle visible strip where 0 < k < 1
    bool checked_asym = false;
    for (size_t i = 0; i < f_max_mid.strips.size(); ++i) {
        const auto& sm = f_max_mid.strips[i];
        const auto& ss = f_max_sym.strips[i];
        if (!sm.enabled || !ss.enabled) continue;
        assert(sm.dst_x >= 0);
        assert(sm.dst_x + sm.dst_w <= 1920);
        const int32_t right_m = sm.dst_x + sm.dst_w;
        const int32_t right_s = ss.dst_x + ss.dst_w;
        if (right_m > right_s && sm.dst_x > ss.dst_x) {
            checked_asym = true;
        }
    }
    assert(checked_asym);

    // t=0 and t=1 remain exact
    const DiffusionFrame f0 = compute_diffusion_frame(max_win, {}, logo_x, logo_y, 0.0, 40, kDefaultDiffusionNeckHalfWidth, out_w);
    assert(f0.visible_strip_count == 0);
    const DiffusionFrame f1 = compute_diffusion_frame(max_win, {}, logo_x, logo_y, 1.0, 40, kDefaultDiffusionNeckHalfWidth, out_w);
    assert(f1.visible_strip_count == 40);
    assert(f1.strips.front().dst_x == 0 && f1.strips.front().dst_w == 1920);
    assert(f1.strips.front().dst_y == 32 && f1.strips.back().dst_y + f1.strips.back().dst_h == 1080);

    // Mesh and strip share exact row edge bounds (within 1.5px AA skirt + rounding)
    for (const auto& s : f_max_mid.strips) {
        if (!s.enabled) continue;
        const double ym = 0.5 * (static_cast<double>(s.dst_y) + static_cast<double>(s.dst_y + s.dst_h));
        const DiffusionRowEdges re = compute_diffusion_row_edges(
            max_win, {}, logo_x, kDefaultDiffusionNeckHalfWidth, ym, 1080.0, 1080.0 - 16.0, mesh_mid.shape, max_exps);
        assert(re.win_left >= 0.0 && re.win_right <= 1920.0 && re.win_left < re.win_right);
        assert(std::abs(s.dst_x - static_cast<int32_t>(std::lround(re.padded_left))) == 0);
    }
    std::cout << "[PASS] test_diagonal_sweep_blend_and_edge_parity" << std::endl;
}

void test_launch_id_case_insensitive_exact_match() {
    const std::vector<std::string> aliases{"Google-chrome"};
    assert(pending_launch_matches_exact("chatgpt", {}, "Chatgpt"));
    assert(pending_launch_matches_exact("chatgpt", {}, "ChatGPT"));
    assert(pending_launch_matches_exact("chatgpt", {}, "chatgpt"));
    assert(!pending_launch_matches_exact("chatgpt", {}, "chatgpt-helper"));
    assert(!pending_launch_matches_exact("chatgpt", {}, "chat"));
    assert(!pending_launch_matches_exact("chatgpt", {}, ""));
    assert(pending_launch_matches_exact("google-chrome-stable", aliases, "google-chrome"));
    assert(!pending_launch_matches_exact("google-chrome-stable", aliases, "google-chrome-beta"));
    std::cout << "[PASS] test_launch_id_case_insensitive_exact_match" << std::endl;
}

void test_close_diffusion_reverse_symmetry() {
    const DiffusionRect small_win{100.0, 120.0, 600.0, 480.0};
    const DiffusionRect max_win{0.0, 32.0, 1920.0, 1048.0};
    const DiffusionPadding pad{24.0, 16.0, 24.0, 32.0};
    const double out_w = 1920.0;
    const double logo_x = 960.0;
    const double logo_y = 16.0;
    const DiffusionRect max_canvas = compute_diffusion_canvas_bounds(max_win, {}, logo_x, logo_y);
    const DiffusionRect small_canvas = compute_diffusion_canvas_bounds(small_win, pad, logo_x, logo_y);

    // Reverse close diffusion drives t = start_t * (1 - progress); must match open exactly.
    for (double progress : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const double t_close = 1.0 - progress;
        const DiffusionMeshParams open_max = compute_diffusion_mesh(max_win, {}, max_canvas, logo_x, logo_y, t_close, 64, kDefaultDiffusionNeckHalfWidth, out_w);
        const DiffusionMeshParams open_small = compute_diffusion_mesh(small_win, pad, small_canvas, logo_x, logo_y, t_close, 64, kDefaultDiffusionNeckHalfWidth, out_w);
        const DiffusionFrame f_max = compute_diffusion_frame(max_win, {}, logo_x, logo_y, t_close, 40, kDefaultDiffusionNeckHalfWidth, out_w);
        if (progress == 0.0) {
            assert(open_max.visible && open_small.visible);
            assert(f_max.visible_strip_count == 40);
            assert(f_max.strips.front().dst_x == 0 && f_max.strips.front().dst_w == 1920);
        } else if (progress == 1.0) {
            assert(!open_max.visible && !open_small.visible);
            assert(f_max.visible_strip_count == 0);
        } else {
            assert(open_max.visible && open_small.visible);
            assert(std::abs(open_max.left_exp - kDefaultDiffusionLeftEdgeExponent) < 1e-9);
            assert(std::abs(open_max.right_exp - kDefaultDiffusionRightEdgeExponent) < 1e-9);
        }
    }
    std::cout << "[PASS] test_close_diffusion_reverse_symmetry" << std::endl;
}

void test_bottom_anchor_tray_diffusion() {
    const DiffusionRect float_win{100.0, 120.0, 600.0, 480.0};
    const DiffusionRect max_win{0.0, 32.0, 1920.0, 1048.0};
    const DiffusionPadding pad{24.0, 16.0, 24.0, 32.0};
    const double icon_x = 960.0;
    const double icon_y = 1040.0;
    const double off_icon_x = 1120.0;
    const double neck_hw = 14.0;
    const double out_w = 1920.0;

    const DiffusionRect float_canvas = compute_diffusion_canvas_bounds(float_win, pad, icon_x, icon_y, neck_hw);
    assert(float_canvas.x <= float_win.x - pad.left);
    assert(float_canvas.y <= float_win.y - pad.top);
    assert(float_canvas.x + float_canvas.w >= float_win.x + float_win.w + pad.right);
    assert(float_canvas.y + float_canvas.h >= icon_y);

    // t = 0: collapsed inside the RestInTray icon
    const DiffusionMeshParams m0 = compute_diffusion_mesh(float_win, pad, float_canvas, icon_x, icon_y, 0.0, 64, neck_hw);
    assert(m0.anchor_below);
    assert(!m0.visible);
    const DiffusionFrame f0 = compute_diffusion_frame(float_win, pad, icon_x, icon_y, 0.0, 40, neck_hw);
    assert(f0.visible_strip_count == 0);
    assert(near(f0.win_top, icon_y));
    assert(near(f0.win_bottom, icon_y));

    // t = 1: exact padded window rect
    const DiffusionMeshParams m1 = compute_diffusion_mesh(float_win, pad, float_canvas, icon_x, icon_y, 1.0, 64, neck_hw);
    assert(m1.anchor_below);
    assert(m1.visible);
    assert(near(m1.padded_top, float_win.y - pad.top));
    assert(near(m1.padded_bottom, float_win.y + float_win.h + pad.bottom));
    const DiffusionFrame f1 = compute_diffusion_frame(float_win, pad, icon_x, icon_y, 1.0, 40, neck_hw);
    assert(f1.visible_strip_count == 40);
    assert(f1.strips.front().dst_x == static_cast<int32_t>(std::lround(float_win.x - pad.left)));
    assert(f1.strips.front().dst_w == static_cast<int32_t>(std::lround(float_win.w + pad.left + pad.right)));

    // t = 0.5: bottom edge (closest to tray icon) must be NARROWER than top edge
    const DiffusionMeshParams m_mid = compute_diffusion_mesh(float_win, pad, float_canvas, icon_x, icon_y, 0.5, 64, neck_hw);
    assert(m_mid.anchor_below && m_mid.visible);
    const float top_w = m_mid.vertices[1].x - m_mid.vertices[0].x;
    const float bot_w = m_mid.vertices.back().x - m_mid.vertices[m_mid.vertices.size() - 2].x;
    assert(bot_w < top_w);
    const DiffusionFrame f_mid = compute_diffusion_frame(float_win, pad, icon_x, icon_y, 0.5, 40, neck_hw);
    assert(f_mid.strips.back().dst_w < f_mid.strips.front().dst_w);

    // Maximized window into an off-center tray icon must stay finite and converge toward icon_x
    const DiffusionRect max_canvas = compute_diffusion_canvas_bounds(max_win, {}, off_icon_x, icon_y, neck_hw);
    const DiffusionMeshParams mm = compute_diffusion_mesh(max_win, {}, max_canvas, off_icon_x, icon_y, 0.4, 64, neck_hw, out_w);
    assert(mm.anchor_below && mm.visible);
    for (const auto& v : mm.vertices) {
        assert(std::isfinite(v.x) && std::isfinite(v.y));
    }
    const float bot_cx = 0.5f * (mm.vertices.back().x + mm.vertices[mm.vertices.size() - 2].x) + static_cast<float>(max_canvas.x);
    assert(std::abs(bot_cx - static_cast<float>(off_icon_x)) < 120.0f);

    std::cout << "[PASS] test_bottom_anchor_tray_diffusion" << std::endl;
}

void test_reduced_motion_setting_and_play_mode() {
    assert(parse_reduced_motion_setting("") == false);
    assert(parse_reduced_motion_setting("# reduced_motion = true\n") == false);
    assert(parse_reduced_motion_setting("reduced_motion = true\n") == true);
    assert(parse_reduced_motion_setting("reduced_motion = 1\n") == true);
    assert(parse_reduced_motion_setting("reduced_motion = \"true\" # inline comment\n") == true);
    assert(parse_reduced_motion_setting("reduced_motion = true\nreduced_motion = false\n") == false);
    assert(parse_reduced_motion_setting("reduced_motion = 0\n", true) == false);
    assert(parse_reduced_motion_setting("screen_timeout_min = 5\n", true) == true);

    assert(select_diffusion_play_mode(true, 0) == DiffusionPlayMode::Fade);
    assert(select_diffusion_play_mode(true, 2) == DiffusionPlayMode::Fade);
    assert(select_diffusion_play_mode(false, 0) == DiffusionPlayMode::Warp);
    std::cout << "[PASS] test_reduced_motion_setting_and_play_mode" << std::endl;
}

void test_concurrency_cap_and_close_duration() {
    assert(kMaxConcurrentDiffusions == 4);
    assert(kDefaultDiffusionOpenDurationSec == 0.400);
    assert(kDefaultDiffusionCloseDurationSec == 0.350);
    assert(kDefaultDiffusionDurationSec == 0.600);
    assert(kDiffusionFadeDurationSec > 0.0 && kDiffusionFadeDurationSec < kDefaultDiffusionCloseDurationSec);

    // Open ease-out curve: fast start, gentle settle
    assert(AnimationManager::interpolate(0.0, AnimationCurve::EaseOutCubic) == 0.0);
    assert(AnimationManager::interpolate(0.25, AnimationCurve::EaseOutCubic) > 0.55);
    assert(AnimationManager::interpolate(0.50, AnimationCurve::EaseOutCubic) > 0.85);
    assert(AnimationManager::interpolate(1.0, AnimationCurve::EaseOutCubic) == 1.0);

    assert(select_diffusion_play_mode(false, 0) == DiffusionPlayMode::Warp);
    assert(select_diffusion_play_mode(false, 1) == DiffusionPlayMode::Warp);
    assert(select_diffusion_play_mode(false, 2) == DiffusionPlayMode::Warp);
    assert(select_diffusion_play_mode(false, 3) == DiffusionPlayMode::Warp);
    assert(select_diffusion_play_mode(false, 4) == DiffusionPlayMode::Fade);
    assert(select_diffusion_play_mode(false, 9) == DiffusionPlayMode::Fade);
    std::cout << "[PASS] test_concurrency_cap_and_close_duration" << std::endl;
}

void test_refused_close_discards_stale_snapshot() {
    PendingCloseTracker tracker;
    // Normal close consumes cached snapshot while fresh.
    tracker.record(101, 555, 1000);
    assert(tracker.size() == 1);
    assert(tracker.consume_if_fresh(101, 1150) == 555);
    assert(tracker.size() == 0);

    // Refused close (e.g. save dialog) discards cached snapshot so next unmap takes a fresh one.
    tracker.record(202, 777, 2000);
    tracker.record(303, 888, 2000); // unrelated window must stay untouched
    assert(tracker.discard(202) == true);
    assert(tracker.consume_if_fresh(202, 2300) == 0); // must capture fresh snapshot!
    assert(tracker.consume_if_fresh(303, 2300) == 888);
    assert(tracker.size() == 0);

    // Expired snapshot (> 5000 ms) is also rejected.
    tracker.record(404, 999, 1000);
    assert(tracker.consume_if_fresh(404, 6500) == 0);
    std::cout << "[PASS] test_refused_close_discards_stale_snapshot" << std::endl;
}

} // namespace

int main() {
    test_t_zero_zero_height_all_disabled();
    test_t_one_equals_padded_rect_and_source_boxes();
    test_t_one_without_shadow_matches_window_rect();
    test_no_gaps_and_shadow_pad_scaling_mid_animation();
    test_edge_cases_and_strip_parsing();
    test_animation_manager_on_cancel_and_replace();
    test_monotonic_clock_completes_after_duration();
    test_diffusion_mesh_bounds_and_shared_rows();
    test_launch_id_quotes_and_startup_wm_class_aliases();
    test_diagonal_sweep_blend_and_edge_parity();
    test_launch_id_case_insensitive_exact_match();
    test_close_diffusion_reverse_symmetry();
    test_bottom_anchor_tray_diffusion();
    test_reduced_motion_setting_and_play_mode();
    test_concurrency_cap_and_close_duration();
    test_refused_close_discards_stale_snapshot();
    std::cout << "All diffusion geometry & AnimationManager tests passed." << std::endl;
    return 0;
}
