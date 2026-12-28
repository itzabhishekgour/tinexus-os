// SPDX-License-Identifier: Apache-2.0
#include "common/SplashRenderer.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace tinexus::common::splash;

namespace {

void test_constants() {
    assert(kBgRgb == 0x191816u);
    assert(kBgArgb == 0xFF191816u);
    assert(kSpinnerFrameCount == 60);
    assert(kSpinnerPeriodMs == 1200u);
    assert(std::fabs(kSpinnerArcDegrees - 100.0f) < 1e-4f);
    assert(std::fabs(kSpinnerStrokeRatio - (3.0f / 32.0f)) < 1e-5f);
    assert(std::fabs(kTrackAlpha - 0.14f) < 1e-4f);
}

void test_sizing_rule() {
    struct Case {
        int w, h;
        int logo, spin, gap;
    };
    const Case cases[] = {
        {1366, 768, 60, 23, 27},
        {1920, 1080, 84, 32, 38},
        {1920, 1200, 93, 36, 42},
        {2560, 1440, 112, 43, 51},
        {3840, 2160, 168, 64, 76},
        {2560, 1080, 84, 32, 38},
        {1080, 1920, 84, 32, 38},
    };
    for (const auto& c : cases) {
        const SplashMetrics m = compute_splash_metrics(c.w, c.h);
        assert(m.logo_size == c.logo);
        assert(m.spinner_size == c.spin);
        assert(m.gap == c.gap);
        assert(std::abs((m.logo_x + m.logo_size / 2) - c.w / 2) <= 1);
        assert(std::abs((m.spinner_x + m.spinner_size / 2) - c.w / 2) <= 1);
        assert(m.spinner_y == m.logo_y + m.logo_size + m.gap);
        assert(m.logo_y >= 0 && m.spinner_y + m.spinner_size <= c.h);
    }
}

void test_phase_lock_and_fade() {
    assert(spinner_frame_index_from_mono_ms(0) == 0);
    assert(spinner_frame_index_from_mono_ms(20) == 1);
    assert(spinner_frame_index_from_mono_ms(600) == 30);
    assert(spinner_frame_index_from_mono_ms(1180) == 59);
    assert(spinner_frame_index_from_mono_ms(1200) == 0);
    assert(spinner_frame_index_from_mono_ms(2400 + 300) == 15);

    assert(fade_in_alpha(0.0f) == 0.0f);
    assert(fade_in_alpha(0.13f) > 0.8f && fade_in_alpha(0.13f) < 1.0f);
    assert(fade_in_alpha(kFadeInSeconds) == 1.0f);
    assert(fade_in_alpha(1.0f) == 1.0f);
}

void test_spinner_pixels() {
    const int size = 32;
    const auto f0 = render_spinner_frame_argb(size, 0);
    const auto f30 = render_spinner_frame_argb(size, 30);
    assert(f0.size() == static_cast<size_t>(size * size));
    assert(f0 != f30);

    int bright_arc_px = 0;
    int faint_track_px = 0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const uint32_t px = f0[static_cast<size_t>(y * size + x)];
            const uint32_t a = (px >> 24) & 0xFFu;
            const uint32_t r = (px >> 16) & 0xFFu;
            const uint32_t g = (px >> 8) & 0xFFu;
            const uint32_t b = px & 0xFFu;
            // Premultiplied invariant
            assert(r <= a && g <= a && b <= a);
            if (a >= 200u) ++bright_arc_px;
            else if (a >= 20u && a <= 60u) ++faint_track_px;
        }
    }
    assert(bright_arc_px > 25);
    assert(faint_track_px > 100);
    // Corners must stay empty (no clipping box)
    assert(f0[0] == 0u);
    assert(f0[size - 1] == 0u);
    assert(f0[(size - 1) * size] == 0u);
    assert(f0[size * size - 1] == 0u);

    // At frame 0, top of ring must be bright arc and bottom must be faint track.
    const uint32_t top_px = f0[2 * size + 16];
    const uint32_t bot_px = f0[29 * size + 16];
    assert(((top_px >> 24) & 0xFFu) > 200u);
    assert(((bot_px >> 24) & 0xFFu) > 0u && ((bot_px >> 24) & 0xFFu) < 80u);

    // Fade-in alpha=0 must produce exact flat #191816.
    std::vector<uint32_t> bg_buf(static_cast<size_t>(size * size), 0u);
    render_spinner_frame_over_bg(size, 0, 0.0f, bg_buf.data());
    for (uint32_t px : bg_buf) {
        assert(px == kBgArgb);
    }
}

void test_fullscreen_has_no_halo_or_bar() {
    const int w = 640, h = 480;
    const auto fb = render_fullscreen_splash_argb(w, h, nullptr, 0, 0, 0, 1.0f);
    assert(fb.size() == static_cast<size_t>(w * h));
    assert(fb[0] == kBgArgb);
    assert(fb[static_cast<size_t>((h / 2) * w + (w / 2))] == kBgArgb);
    // Far left/right around spinner row must stay flat #191816 (no pill bar).
    const SplashMetrics m = compute_splash_metrics(w, h);
    const int sy = m.spinner_y + m.spinner_size / 2;
    assert(fb[static_cast<size_t>(sy * w + 10)] == kBgArgb);
    assert(fb[static_cast<size_t>(sy * w + (w - 10))] == kBgArgb);
}

} // namespace

int main() {
    test_constants();
    test_sizing_rule();
    test_phase_lock_and_fade();
    test_spinner_pixels();
    test_fullscreen_has_no_halo_or_bar();
    std::puts("unit_test_splash_renderer: PASS");
    return 0;
}
