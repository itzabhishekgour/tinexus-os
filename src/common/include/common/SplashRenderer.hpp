// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <vector>

namespace tinexus::common::splash {

// Canonical Tinexus boot/shutdown/login visual constants.
// Kept in exact lockstep with tools/generate_boot_spinner.py and
// data/plymouth/themes/tinexus/tinexus.script.
inline constexpr uint8_t kBgR = 25;   // #191816
inline constexpr uint8_t kBgG = 24;
inline constexpr uint8_t kBgB = 22;
inline constexpr uint32_t kBgRgb = 0x191816u;
inline constexpr uint32_t kBgArgb = 0xFF191816u;

inline constexpr float kBgRf = 0.09803922f;
inline constexpr float kBgGf = 0.09411765f;
inline constexpr float kBgBf = 0.08627451f;

inline constexpr uint8_t kArcR = 244; // #F4F2ED
inline constexpr uint8_t kArcG = 242;
inline constexpr uint8_t kArcB = 237;
inline constexpr float kTrackAlpha = 0.14f;

inline constexpr int kSpinnerFrameCount = 60;
inline constexpr uint64_t kSpinnerPeriodMs = 1200u; // 1.2 s per full turn (50 fps)
inline constexpr float kSpinnerArcDegrees = 100.0f;
inline constexpr float kSpinnerStrokeRatio = 3.0f / 32.0f;   // 3 px on a 32 px ring
inline constexpr float kSpinnerRadiusRatio = 13.5f / 32.0f;  // 1 px AA headroom on 32 px ring

inline constexpr float kFadeInSeconds = 0.26f;  // ~260 ms cubic ease-out
inline constexpr float kFadeOutSeconds = 0.18f; // ~180 ms soft crossfade out

inline constexpr double kPi = 3.14159265358979323846;

/**
 * @brief Shared per-output geometry in physical framebuffer pixels.
 *
 * Works identically on 1366x768, 1080p, 1200p, 1440p, 4K, ultrawide, portrait,
 * and mismatched multi-monitor setups because every output calls this with its
 * own dimensions — never the combined layout box.
 */
struct SplashMetrics {
    float scale{1.0f};
    int logo_size{84};
    int spinner_size{32};
    int gap{38};
    int offset_up{16};
    int logo_x{0};
    int logo_y{0};
    int spinner_x{0};
    int spinner_y{0};
};

inline SplashMetrics compute_splash_metrics(int pixel_w, int pixel_h) noexcept {
    SplashMetrics m;
    const int safe_w = std::max(1, pixel_w);
    const int safe_h = std::max(1, pixel_h);
    const int short_side = std::min(safe_w, safe_h);
    m.scale = std::clamp(static_cast<float>(short_side) / 1080.0f, 0.72f, 2.0f);

    m.logo_size = std::max(16, static_cast<int>(std::lround(84.0f * m.scale)));
    m.spinner_size = std::max(12, static_cast<int>(std::lround(32.0f * m.scale)));
    m.gap = std::max(8, static_cast<int>(std::lround(38.0f * m.scale)));
    m.offset_up = static_cast<int>(std::lround(16.0f * m.scale));

    m.logo_x = (safe_w - m.logo_size) / 2;
    m.logo_y = (safe_h - m.logo_size) / 2 - m.offset_up;
    m.spinner_x = (safe_w - m.spinner_size) / 2;
    m.spinner_y = m.logo_y + m.logo_size + m.gap;
    return m;
}

inline float ease_out_cubic(float t) noexcept {
    const float c = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - c;
    return 1.0f - inv * inv * inv;
}

inline float fade_in_alpha(float elapsed_seconds) noexcept {
    if (kFadeInSeconds <= 0.0f) return 1.0f;
    return ease_out_cubic(elapsed_seconds / kFadeInSeconds);
}

inline uint64_t monotonic_ms() noexcept {
    struct timespec ts {};
    if (::clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return static_cast<uint64_t>(ts.tv_sec) * 1000u +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000u;
}

inline int spinner_frame_index_from_mono_ms(uint64_t mono_ms) noexcept {
    const uint64_t phase_ms = mono_ms % kSpinnerPeriodMs;
    const int idx = static_cast<int>((phase_ms * static_cast<uint64_t>(kSpinnerFrameCount)) / kSpinnerPeriodMs);
    return std::clamp(idx, 0, kSpinnerFrameCount - 1);
}

inline int current_spinner_frame_index() noexcept {
    return spinner_frame_index_from_mono_ms(monotonic_ms());
}

namespace detail {

inline float clamp01(float v) noexcept {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

inline double wrap_pi(double a) noexcept {
    while (a > kPi) a -= 2.0 * kPi;
    while (a < -kPi) a += 2.0 * kPi;
    return a;
}

struct SpinnerSample {
    float pr{0.0f}; // premultiplied R in [0, 255]
    float pg{0.0f}; // premultiplied G in [0, 255]
    float pb{0.0f}; // premultiplied B in [0, 255]
    float a{0.0f};  // alpha in [0, 1]
};

inline SpinnerSample sample_spinner_pixel(
    int x, int y, int size, double a0, double sweep, double ha, double am,
    double e0x, double e0y, double e1x, double e1y,
    double r, double hw) noexcept {
    const double cx = static_cast<double>(size) * 0.5;
    const double cy = static_cast<double>(size) * 0.5;
    const double px = static_cast<double>(x) + 0.5;
    const double py = static_cast<double>(y) + 0.5;
    const double dx = px - cx;
    const double dy = py - cy;
    const double dist_c = std::hypot(dx, dy);

    const double d_track = std::fabs(dist_c - r) - hw;
    const float cov_track = clamp01(static_cast<float>(0.5 - d_track)) * kTrackAlpha;

    const double ang = std::atan2(dy, dx);
    double d_arc = d_track;
    if (std::fabs(wrap_pi(ang - am)) > ha) {
        const double d0 = std::hypot(px - e0x, py - e0y);
        const double d1 = std::hypot(px - e1x, py - e1y);
        d_arc = std::min(d0, d1) - hw;
    }
    const float cov_arc = clamp01(static_cast<float>(0.5 - d_arc));

    (void)a0;
    (void)sweep;

    const float inv_arc = 1.0f - cov_arc;
    SpinnerSample s;
    s.a = cov_arc + cov_track * inv_arc;
    s.pr = static_cast<float>(kArcR) * cov_arc + 255.0f * cov_track * inv_arc;
    s.pg = static_cast<float>(kArcG) * cov_arc + 255.0f * cov_track * inv_arc;
    s.pb = static_cast<float>(kArcB) * cov_arc + 255.0f * cov_track * inv_arc;
    return s;
}

} // namespace detail

/**
 * @brief Renders one spinner frame as premultiplied ARGB8888 (for wlr_scene_buffer).
 */
inline std::vector<uint32_t> render_spinner_frame_argb(int size, int frame_idx) {
    const int safe_size = std::max(1, size);
    const int wrapped = ((frame_idx % kSpinnerFrameCount) + kSpinnerFrameCount) % kSpinnerFrameCount;
    std::vector<uint32_t> out(static_cast<size_t>(safe_size) * static_cast<size_t>(safe_size), 0u);

    const double cx = static_cast<double>(safe_size) * 0.5;
    const double cy = static_cast<double>(safe_size) * 0.5;
    const double stroke = static_cast<double>(safe_size) * static_cast<double>(kSpinnerStrokeRatio);
    const double hw = stroke * 0.5;
    const double r = static_cast<double>(safe_size) * static_cast<double>(kSpinnerRadiusRatio);

    const double sweep = static_cast<double>(kSpinnerArcDegrees) * kPi / 180.0;
    const double ha = sweep * 0.5;
    const double a0 = -kPi * 0.5 + 2.0 * kPi * (static_cast<double>(wrapped) / static_cast<double>(kSpinnerFrameCount));
    const double a1 = a0 + sweep;
    const double am = a0 + ha;

    const double e0x = cx + r * std::cos(a0);
    const double e0y = cy + r * std::sin(a0);
    const double e1x = cx + r * std::cos(a1);
    const double e1y = cy + r * std::sin(a1);

    for (int y = 0; y < safe_size; ++y) {
        for (int x = 0; x < safe_size; ++x) {
            const auto s = detail::sample_spinner_pixel(
                x, y, safe_size, a0, sweep, ha, am, e0x, e0y, e1x, e1y, r, hw);
            if (s.a <= 1e-4f) continue;
            const uint32_t ia = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(s.a * 255.0f)), 0, 255));
            const uint32_t ir = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(s.pr)), 0, static_cast<int>(ia)));
            const uint32_t ig = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(s.pg)), 0, static_cast<int>(ia)));
            const uint32_t ib = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(s.pb)), 0, static_cast<int>(ia)));
            out[static_cast<size_t>(y) * static_cast<size_t>(safe_size) + static_cast<size_t>(x)] =
                (ia << 24) | (ir << 16) | (ig << 8) | ib;
        }
    }
    return out;
}

/**
 * @brief Renders one spinner frame composited directly over flat #191816 (0x00RRGGBB).
 */
inline void render_spinner_frame_over_bg(int size, int frame_idx, float alpha, uint32_t* dst_rgbx) {
    if (!dst_rgbx) return;
    const int safe_size = std::max(1, size);
    const int wrapped = ((frame_idx % kSpinnerFrameCount) + kSpinnerFrameCount) % kSpinnerFrameCount;
    const float clamped_alpha = std::clamp(alpha, 0.0f, 1.0f);

    const double cx = static_cast<double>(safe_size) * 0.5;
    const double cy = static_cast<double>(safe_size) * 0.5;
    const double stroke = static_cast<double>(safe_size) * static_cast<double>(kSpinnerStrokeRatio);
    const double hw = stroke * 0.5;
    const double r = static_cast<double>(safe_size) * static_cast<double>(kSpinnerRadiusRatio);

    const double sweep = static_cast<double>(kSpinnerArcDegrees) * kPi / 180.0;
    const double ha = sweep * 0.5;
    const double a0 = -kPi * 0.5 + 2.0 * kPi * (static_cast<double>(wrapped) / static_cast<double>(kSpinnerFrameCount));
    const double a1 = a0 + sweep;
    const double am = a0 + ha;

    const double e0x = cx + r * std::cos(a0);
    const double e0y = cy + r * std::sin(a0);
    const double e1x = cx + r * std::cos(a1);
    const double e1y = cy + r * std::sin(a1);

    for (int y = 0; y < safe_size; ++y) {
        for (int x = 0; x < safe_size; ++x) {
            const auto s = detail::sample_spinner_pixel(
                x, y, safe_size, a0, sweep, ha, am, e0x, e0y, e1x, e1y, r, hw);
            const float eff_a = s.a * clamped_alpha;
            const float inv = 1.0f - eff_a;
            const uint32_t ir = static_cast<uint32_t>(std::clamp(
                static_cast<int>(std::lround(s.pr * clamped_alpha + static_cast<float>(kBgR) * inv)), 0, 255));
            const uint32_t ig = static_cast<uint32_t>(std::clamp(
                static_cast<int>(std::lround(s.pg * clamped_alpha + static_cast<float>(kBgG) * inv)), 0, 255));
            const uint32_t ib = static_cast<uint32_t>(std::clamp(
                static_cast<int>(std::lround(s.pb * clamped_alpha + static_cast<float>(kBgB) * inv)), 0, 255));
            dst_rgbx[static_cast<size_t>(y) * static_cast<size_t>(safe_size) + static_cast<size_t>(x)] =
                0xFF000000u | (ir << 16) | (ig << 8) | ib;
        }
    }
}

inline std::vector<uint8_t> resize_rgba_hq(const uint8_t* src, int src_w, int src_h, int dst_w, int dst_h) {
    std::vector<uint8_t> dst(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4u, 0);
    if (!src || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        return dst;
    }

    const float scale_x = static_cast<float>(src_w) / static_cast<float>(dst_w);
    const float scale_y = static_cast<float>(src_h) / static_cast<float>(dst_h);

    for (int dy = 0; dy < dst_h; ++dy) {
        const float sy0 = static_cast<float>(dy) * scale_y;
        const float sy1 = std::min(static_cast<float>(src_h), sy0 + std::max(1.0f, scale_y));
        const int iy0 = std::max(0, static_cast<int>(std::floor(sy0)));
        const int iy1 = std::min(src_h - 1, static_cast<int>(std::ceil(sy1)) - 1);

        for (int dx = 0; dx < dst_w; ++dx) {
            const float sx0 = static_cast<float>(dx) * scale_x;
            const float sx1 = std::min(static_cast<float>(src_w), sx0 + std::max(1.0f, scale_x));
            const int ix0 = std::max(0, static_cast<int>(std::floor(sx0)));
            const int ix1 = std::min(src_w - 1, static_cast<int>(std::ceil(sx1)) - 1);

            float sum_r = 0.0f, sum_g = 0.0f, sum_b = 0.0f, sum_a = 0.0f, sum_w = 0.0f;

            for (int sy = iy0; sy <= iy1; ++sy) {
                const float wy = std::min(sy1, static_cast<float>(sy + 1)) - std::max(sy0, static_cast<float>(sy));
                if (wy <= 0.0f) continue;

                for (int sx = ix0; sx <= ix1; ++sx) {
                    const float wx = std::min(sx1, static_cast<float>(sx + 1)) - std::max(sx0, static_cast<float>(sx));
                    if (wx <= 0.0f) continue;

                    const float w = wx * wy;
                    const size_t idx = (static_cast<size_t>(sy) * static_cast<size_t>(src_w) + static_cast<size_t>(sx)) * 4u;
                    const float a = static_cast<float>(src[idx + 3]) / 255.0f;
                    sum_r += static_cast<float>(src[idx + 0]) * a * w;
                    sum_g += static_cast<float>(src[idx + 1]) * a * w;
                    sum_b += static_cast<float>(src[idx + 2]) * a * w;
                    sum_a += static_cast<float>(src[idx + 3]) * w;
                    sum_w += w;
                }
            }

            if (sum_w > 0.0f) {
                const float alpha_norm = sum_a / sum_w;
                const size_t out_idx = (static_cast<size_t>(dy) * static_cast<size_t>(dst_w) + static_cast<size_t>(dx)) * 4u;
                if (alpha_norm > 0.5f) {
                    const float inv_a = 255.0f / sum_a;
                    dst[out_idx + 0] = static_cast<uint8_t>(std::clamp(sum_r * inv_a, 0.0f, 255.0f));
                    dst[out_idx + 1] = static_cast<uint8_t>(std::clamp(sum_g * inv_a, 0.0f, 255.0f));
                    dst[out_idx + 2] = static_cast<uint8_t>(std::clamp(sum_b * inv_a, 0.0f, 255.0f));
                    dst[out_idx + 3] = static_cast<uint8_t>(std::clamp(alpha_norm, 0.0f, 255.0f));
                }
            }
        }
    }
    return dst;
}

/**
 * @brief Resizes an unpremultiplied RGBA logo into a square premultiplied ARGB8888 buffer.
 */
inline std::vector<uint32_t> render_logo_premultiplied_argb(
    const uint8_t* raw_logo, int raw_w, int raw_h, int target_size) {
    const int safe_size = std::max(1, target_size);
    std::vector<uint32_t> out(static_cast<size_t>(safe_size) * static_cast<size_t>(safe_size), 0u);
    if (!raw_logo || raw_w <= 0 || raw_h <= 0) {
        return out;
    }

    const float aspect = static_cast<float>(raw_w) / static_cast<float>(raw_h);
    int dst_w = safe_size;
    int dst_h = safe_size;
    if (aspect >= 1.0f) {
        dst_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(safe_size) / aspect)));
    } else {
        dst_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(safe_size) * aspect)));
    }
    const std::vector<uint8_t> resized = resize_rgba_hq(raw_logo, raw_w, raw_h, dst_w, dst_h);
    const int ox = (safe_size - dst_w) / 2;
    const int oy = (safe_size - dst_h) / 2;

    for (int y = 0; y < dst_h; ++y) {
        for (int x = 0; x < dst_w; ++x) {
            const size_t sidx = (static_cast<size_t>(y) * static_cast<size_t>(dst_w) + static_cast<size_t>(x)) * 4u;
            const uint32_t a = resized[sidx + 3];
            if (a == 0u) continue;
            const uint32_t pr = (static_cast<uint32_t>(resized[sidx + 0]) * a + 127u) / 255u;
            const uint32_t pg = (static_cast<uint32_t>(resized[sidx + 1]) * a + 127u) / 255u;
            const uint32_t pb = (static_cast<uint32_t>(resized[sidx + 2]) * a + 127u) / 255u;
            out[static_cast<size_t>(oy + y) * static_cast<size_t>(safe_size) + static_cast<size_t>(ox + x)] =
                (a << 24) | (pr << 16) | (pg << 8) | pb;
        }
    }
    return out;
}

/**
 * @brief Renders a full single-output splash frame (flat #191816, centered logo, spinner).
 */
inline std::vector<uint32_t> render_fullscreen_splash_argb(
    int w, int h, const uint8_t* raw_logo, int raw_w, int raw_h,
    int frame_idx, float spinner_alpha = 1.0f) {
    const int safe_w = std::max(1, w);
    const int safe_h = std::max(1, h);
    std::vector<uint32_t> fb(static_cast<size_t>(safe_w) * static_cast<size_t>(safe_h), kBgArgb);
    const SplashMetrics m = compute_splash_metrics(safe_w, safe_h);

    if (raw_logo && raw_w > 0 && raw_h > 0) {
        const auto logo = render_logo_premultiplied_argb(raw_logo, raw_w, raw_h, m.logo_size);
        for (int y = 0; y < m.logo_size; ++y) {
            const int dy = m.logo_y + y;
            if (dy < 0 || dy >= safe_h) continue;
            for (int x = 0; x < m.logo_size; ++x) {
                const int dx = m.logo_x + x;
                if (dx < 0 || dx >= safe_w) continue;
                const uint32_t px = logo[static_cast<size_t>(y) * static_cast<size_t>(m.logo_size) + static_cast<size_t>(x)];
                const float a = static_cast<float>((px >> 24) & 0xFFu) / 255.0f;
                if (a <= 0.002f) continue;
                const float inv = 1.0f - a;
                const uint32_t ir = static_cast<uint32_t>(std::clamp(
                    static_cast<int>(std::lround(static_cast<float>((px >> 16) & 0xFFu) + static_cast<float>(kBgR) * inv)), 0, 255));
                const uint32_t ig = static_cast<uint32_t>(std::clamp(
                    static_cast<int>(std::lround(static_cast<float>((px >> 8) & 0xFFu) + static_cast<float>(kBgG) * inv)), 0, 255));
                const uint32_t ib = static_cast<uint32_t>(std::clamp(
                    static_cast<int>(std::lround(static_cast<float>(px & 0xFFu) + static_cast<float>(kBgB) * inv)), 0, 255));
                fb[static_cast<size_t>(dy) * static_cast<size_t>(safe_w) + static_cast<size_t>(dx)] =
                    0xFF000000u | (ir << 16) | (ig << 8) | ib;
            }
        }
    }

    std::vector<uint32_t> spin(static_cast<size_t>(m.spinner_size) * static_cast<size_t>(m.spinner_size), kBgArgb);
    render_spinner_frame_over_bg(m.spinner_size, frame_idx, spinner_alpha, spin.data());
    for (int y = 0; y < m.spinner_size; ++y) {
        const int dy = m.spinner_y + y;
        if (dy < 0 || dy >= safe_h) continue;
        for (int x = 0; x < m.spinner_size; ++x) {
            const int dx = m.spinner_x + x;
            if (dx < 0 || dx >= safe_w) continue;
            fb[static_cast<size_t>(dy) * static_cast<size_t>(safe_w) + static_cast<size_t>(dx)] =
                spin[static_cast<size_t>(y) * static_cast<size_t>(m.spinner_size) + static_cast<size_t>(x)];
        }
    }

    return fb;
}

} // namespace tinexus::common::splash
