// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/window/decoration_assets.hpp"
#include "comp/window/decoration_manager.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

extern "C" {
#include <drm_fourcc.h>
#include <wlr/interfaces/wlr_buffer.h>
}

namespace tinexus::comp {

namespace {

struct PixelBuffer {
    struct wlr_buffer base{};
    std::vector<uint32_t> pixels;
    size_t stride{0};
};

void pixel_buffer_destroy(struct wlr_buffer* wlr_buf) {
    PixelBuffer* pb = wl_container_of(wlr_buf, pb, base);
    wlr_buffer_finish(&pb->base);
    std::unique_ptr<PixelBuffer> owner(pb);
}

bool pixel_buffer_begin_data_ptr_access(struct wlr_buffer* wlr_buf, uint32_t flags,
                                        void** data, uint32_t* format, size_t* stride) {
    if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE) {
        return false;
    }
    PixelBuffer* pb = wl_container_of(wlr_buf, pb, base);
    *data = pb->pixels.data();
    *format = DRM_FORMAT_ARGB8888;
    *stride = pb->stride;
    return true;
}

void pixel_buffer_end_data_ptr_access(struct wlr_buffer* /*wlr_buf*/) {}

const struct wlr_buffer_impl kPixelBufferImpl = {
    .destroy = pixel_buffer_destroy,
    .get_dmabuf = nullptr,
    .get_shm = nullptr,
    .begin_data_ptr_access = pixel_buffer_begin_data_ptr_access,
    .end_data_ptr_access = pixel_buffer_end_data_ptr_access,
};

struct wlr_buffer* make_pixel_buffer(int32_t width, int32_t height, std::vector<uint32_t>&& pixels) {
    auto pb = std::make_unique<PixelBuffer>();
    pb->stride = static_cast<size_t>(width) * sizeof(uint32_t);
    pb->pixels = std::move(pixels);
    wlr_buffer_init(&pb->base, &kPixelBufferImpl, width, height);
    return &pb.release()->base;
}

inline void drop_buffer(struct wlr_buffer*& buf) {
    if (buf) {
        wlr_buffer_drop(buf);
        buf = nullptr;
    }
}

inline uint32_t pack_premul_argb(double r, double g, double b, double a) noexcept {
    a = std::clamp(a, 0.0, 1.0);
    r = std::clamp(r, 0.0, 1.0) * a;
    g = std::clamp(g, 0.0, 1.0) * a;
    b = std::clamp(b, 0.0, 1.0) * a;
    auto ia = static_cast<uint32_t>(std::lround(a * 255.0));
    auto ir = static_cast<uint32_t>(std::lround(r * 255.0));
    auto ig = static_cast<uint32_t>(std::lround(g * 255.0));
    auto ib = static_cast<uint32_t>(std::lround(b * 255.0));
    return (ia << 24) | (ir << 16) | (ig << 8) | ib;
}

inline double smoothstep(double edge0, double edge1, double x) noexcept {
    double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Closed-form 1D Gaussian box integral over [a, b] evaluated at coordinate x
inline double gaussian_box_1d(double x, double a, double b, double sigma) noexcept {
    const double inv_s = 1.0 / (sigma * 1.4142135623730951);
    return 0.5 * (std::erf((x - a) * inv_s) - std::erf((x - b) * inv_s));
}

// Signed distance outside a rounded-top box [0, W] x [0, H]
// Negative inside, positive outside. Bottom corners have small 2px bevel to match shadow softly.
inline double frame_sdf_local(double x, double y, double w, double h, double r_top, double r_bot) noexcept {
    const bool in_top = (y < h * 0.5);
    const double r = in_top ? r_top : r_bot;
    const double qx = std::abs(x - w * 0.5) - (w * 0.5 - r);
    const double qy = std::abs(y - h * 0.5) - (h * 0.5 - r);
    const double dx = std::max(qx, 0.0);
    const double dy = std::max(qy, 0.0);
    return std::hypot(dx, dy) + std::min(std::max(qx, qy), 0.0) - r;
}

struct ShadowParams {
    double sigma_contact;
    double offset_y_contact;
    double alpha_contact;
    double sigma_ambient;
    double offset_y_ambient;
    double alpha_ambient;
};

double sample_dual_shadow_alpha(double local_x, double local_y, double ref_w, double ref_h,
                                const ShadowParams& p, bool clip_inside) noexcept {
    // Layer 1: Tight contact shadow anchoring window edges
    const double c_x = gaussian_box_1d(local_x, 0.0, ref_w, p.sigma_contact);
    const double c_y = gaussian_box_1d(local_y - p.offset_y_contact, 0.0, ref_h, p.sigma_contact);
    const double a_contact = p.alpha_contact * c_x * c_y;

    // Layer 2: Wide ambient elevation shadow giving floating depth
    const double a_x = gaussian_box_1d(local_x, 0.0, ref_w, p.sigma_ambient);
    const double a_y = gaussian_box_1d(local_y - p.offset_y_ambient, 0.0, ref_h, p.sigma_ambient);
    const double a_ambient = p.alpha_ambient * a_x * a_y;

    // Porter-Duff "over" combination of contact + ambient layers
    double combined = a_contact + a_ambient * (1.0 - a_contact);

    if (clip_inside) {
        const double r = static_cast<double>(DecorationAssetCache::kCornerRadius);
        const double sdf = frame_sdf_local(local_x, local_y, ref_w, ref_h, r, r);
        // Zero alpha strictly inside window interior so translucent clients aren't darkened
        const double outside_mask = smoothstep(-0.25, 0.75, sdf);
        combined *= outside_mask;
    }
    return std::clamp(combined, 0.0, 1.0);
}

// Bake an arbitrary slice using reference virtual frame [0..ref_w] x [0..ref_h]
struct wlr_buffer* bake_shadow_slice(int32_t logical_w, int32_t logical_h,
                                     double origin_x, double origin_y,
                                     double ref_w, double ref_h,
                                     const ShadowParams& params,
                                     bool stretch_x, bool stretch_y) {
    const int32_t S = DecorationAssetCache::kAssetScale;
    const int32_t pw = logical_w * S;
    const int32_t ph = logical_h * S;
    std::vector<uint32_t> pixels(static_cast<size_t>(pw) * static_cast<size_t>(ph), 0);

    for (int32_t py = 0; py < ph; ++py) {
        const double ly = stretch_y ? (ref_h * 0.5)
                                    : (origin_y + (static_cast<double>(py) + 0.5) / static_cast<double>(S));
        for (int32_t px = 0; px < pw; ++px) {
            const double lx = stretch_x ? (ref_w * 0.5)
                                        : (origin_x + (static_cast<double>(px) + 0.5) / static_cast<double>(S));
            double alpha = sample_dual_shadow_alpha(lx, ly, ref_w, ref_h, params, true);

            // Subtle interleaved gradient noise dithering (+/- 0.5 LSB) to prevent 8-bit gradient banding
            if (alpha > 0.001 && !stretch_x && !stretch_y) {
                const double ign = std::fmod(52.9829189 * std::fmod(0.06711056 * px + 0.00583715 * py, 1.0), 1.0);
                alpha = std::clamp(alpha + (ign - 0.5) / 255.0, 0.0, 1.0);
            }
            pixels[static_cast<size_t>(py) * static_cast<size_t>(pw) + static_cast<size_t>(px)] = pack_premul_argb(0.0, 0.0, 0.0, alpha);
        }
    }
    return make_pixel_buffer(pw, ph, std::move(pixels));
}

DecorationAssetCache::ShadowSlices bake_shadow_set(bool active) {
    const ShadowParams params = active
        ? ShadowParams{3.2, 1.5, 0.30, 13.5, 7.0, 0.32}
        : ShadowParams{2.4, 1.0, 0.16,  8.5, 3.0, 0.16};

    constexpr int32_t M_X = DecorationAssetCache::kShadowSide;
    constexpr int32_t M_T = DecorationAssetCache::kShadowTop;
    constexpr int32_t M_B = DecorationAssetCache::kShadowBottom;
    constexpr int32_t IN  = DecorationAssetCache::kShadowInset;
    constexpr int32_t E_D = DecorationAssetCache::kShadowEdgeDepth;
    constexpr double REF_W = 240.0;
    constexpr double REF_H = 240.0;

    DecorationAssetCache::ShadowSlices s{};
    // Corner caps span [-margin .. +inset] around each frame corner
    s.tl = bake_shadow_slice(M_X + IN, M_T + IN, -M_X,         -M_T,         REF_W, REF_H, params, false, false);
    s.tr = bake_shadow_slice(M_X + IN, M_T + IN, REF_W - IN,   -M_T,         REF_W, REF_H, params, false, false);
    s.bl = bake_shadow_slice(M_X + IN, M_B + IN, -M_X,         REF_H - IN,   REF_W, REF_H, params, false, false);
    s.br = bake_shadow_slice(M_X + IN, M_B + IN, REF_W - IN,   REF_H - IN,   REF_W, REF_H, params, false, false);

    // 1D edge strips stretched bilinearly; 1 logical px along stretched axis avoids edge sampling drift
    s.t  = bake_shadow_slice(1,        M_T + E_D, 0.0,         -M_T,         REF_W, REF_H, params, true,  false);
    s.b  = bake_shadow_slice(1,        M_B + E_D, 0.0,         REF_H - E_D,  REF_W, REF_H, params, true,  false);
    s.l  = bake_shadow_slice(M_X + E_D, 1,        -M_X,        0.0,          REF_W, REF_H, params, false, true);
    s.r  = bake_shadow_slice(M_X + E_D, 1,        REF_W - E_D, 0.0,          REF_W, REF_H, params, false, true);
    return s;
}

struct wlr_buffer* bake_rounded_corner(const float bg[4], const float border[4], bool is_right, bool is_bottom) {
    constexpr int32_t R = DecorationAssetCache::kCornerRadius;
    constexpr int32_t S = DecorationAssetCache::kAssetScale;
    constexpr int32_t PS = R * S;
    constexpr int32_t kSub = 4;

    std::vector<uint32_t> pixels(static_cast<size_t>(PS) * static_cast<size_t>(PS), 0);

    // Circle center in logical [0..R]x[0..R] box:
    // Top-Left: (R, R), Top-Right: (0, R), Bottom-Left: (R, 0), Bottom-Right: (0, 0)
    const double cx = is_right ? 0.0 : static_cast<double>(R);
    const double cy = is_bottom ? 0.0 : static_cast<double>(R);

    for (int32_t py = 0; py < PS; ++py) {
        for (int32_t px = 0; px < PS; ++px) {
            double accum_r = 0.0, accum_g = 0.0, accum_b = 0.0, accum_a = 0.0;
            for (int sy = 0; sy < kSub; ++sy) {
                for (int sx = 0; sx < kSub; ++sx) {
                    const double lx = (static_cast<double>(px) + (sx + 0.5) / kSub) / static_cast<double>(S);
                    const double ly = (static_cast<double>(py) + (sy + 0.5) / kSub) / static_cast<double>(S);
                    const double dist = std::hypot(lx - cx, ly - cy);

                    if (!is_bottom && dist <= static_cast<double>(R) - 1.0) {
                        accum_r += static_cast<double>(bg[0]);
                        accum_g += static_cast<double>(bg[1]);
                        accum_b += static_cast<double>(bg[2]);
                        accum_a += static_cast<double>(bg[3]);
                    } else if (dist >= static_cast<double>(R) - 1.0 && dist <= static_cast<double>(R)) {
                        accum_r += static_cast<double>(border[0]);
                        accum_g += static_cast<double>(border[1]);
                        accum_b += static_cast<double>(border[2]);
                        accum_a += static_cast<double>(border[3]);
                    }
                }
            }
            constexpr double inv = 1.0 / (kSub * kSub);
            const double a = accum_a * inv;
            if (a > 1e-6) {
                pixels[static_cast<size_t>(py) * static_cast<size_t>(PS) + static_cast<size_t>(px)] = pack_premul_argb(
                    accum_r / accum_a, accum_g / accum_a, accum_b / accum_a, a);
            }
        }
    }
    return make_pixel_buffer(PS, PS, std::move(pixels));
}

// Segment distance for crisp 1.5px geometric window control strokes
inline double dist_to_segment(double px, double py, double x1, double y1, double x2, double y2) noexcept {
    const double vx = x2 - x1;
    const double vy = y2 - y1;
    const double wx = px - x1;
    const double wy = py - y1;
    const double c1 = vx * wx + vy * wy;
    if (c1 <= 0.0) return std::hypot(px - x1, py - y1);
    const double c2 = vx * vx + vy * vy;
    if (c2 <= c1) return std::hypot(px - x2, py - y2);
    const double t = c1 / c2;
    return std::hypot(px - (x1 + t * vx), py - (y1 + t * vy));
}

// Signed distance to rounded box centered at (cx, cy) with half-extents (hx, hy) and radius r
inline double rounded_box_sdf(double px, double py, double cx, double cy,
                              double hx, double hy, double r) noexcept {
    const double qx = std::abs(px - cx) - (hx - r);
    const double qy = std::abs(py - cy) - (hy - r);
    return std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - r;
}

inline double point_in_triangle_sdf(double px, double py,
                                    double x0, double y0,
                                    double x1, double y1,
                                    double x2, double y2) noexcept {
    // Signed distance-like metric for filled downward triangle (negative inside, positive outside)
    auto edge = [](double ax, double ay, double bx, double by, double qx, double qy) noexcept {
        return (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
    };
    const double e0 = edge(x0, y0, x1, y1, px, py);
    const double e1 = edge(x1, y1, x2, y2, px, py);
    const double e2 = edge(x2, y2, x0, y0, px, py);
    const bool inside = (e0 >= 0.0 && e1 >= 0.0 && e2 >= 0.0) || (e0 <= 0.0 && e1 <= 0.0 && e2 <= 0.0);
    const double d0 = dist_to_segment(px, py, x0, y0, x1, y1);
    const double d1 = dist_to_segment(px, py, x1, y1, x2, y2);
    const double d2 = dist_to_segment(px, py, x2, y2, x0, y0);
    const double d_min = std::min({d0, d1, d2});
    return inside ? -d_min : d_min;
}

struct wlr_buffer* bake_window_control(DecorationAssetCache::ButtonKind kind,
                                       const float /*idle_stroke*/[4],
                                       const float fill_color[4],
                                       bool active, bool hovered) {
    constexpr int32_t LOGICAL_W = DecorationAssetCache::kControlWidth;  // 24
    constexpr int32_t LOGICAL_H = DecorationAssetCache::kControlHeight; // 20
    constexpr int32_t S = DecorationAssetCache::kAssetScale;            // 2 -> 48x40
    constexpr int32_t PW = LOGICAL_W * S;
    constexpr int32_t PH = LOGICAL_H * S;
    constexpr int32_t kSub = 4;

    const double cx = LOGICAL_W * 0.5;
    const double cy = LOGICAL_H * 0.5;
    const double base_alpha = active ? static_cast<double>(fill_color[3]) : 0.48;

    std::vector<uint32_t> pixels(static_cast<size_t>(PW) * static_cast<size_t>(PH), 0);

    for (int32_t py = 0; py < PH; ++py) {
        for (int32_t px = 0; px < PW; ++px) {
            double accum_r = 0.0, accum_g = 0.0, accum_b = 0.0, accum_a = 0.0;

            for (int sy = 0; sy < kSub; ++sy) {
                for (int sx = 0; sx < kSub; ++sx) {
                    const double lx = (static_cast<double>(px) + (sx + 0.5) / kSub) / static_cast<double>(S);
                    const double ly = (static_cast<double>(py) + (sy + 0.5) / kSub) / static_cast<double>(S);

                    double shape_sdf = 99.0;

                    if (kind == DecorationAssetCache::ButtonKind::Maximize) {
                        if (hovered) {
                            // Crisp hollow Warm Yellow square (□, 12x12 outer, 1.8px stroke)
                            const double outer_sdf = rounded_box_sdf(lx, ly, cx, cy, 6.0, 6.0, 2.2);
                            const double inner_sdf = rounded_box_sdf(lx, ly, cx, cy, 4.2, 4.2, 0.8);
                            shape_sdf = std::max(outer_sdf, -inner_sdf);
                        } else {
                            // Solid Warm Yellow horizontal rect (▭, 14x8.5, r=2)
                            shape_sdf = rounded_box_sdf(lx, ly, cx, cy, 7.0, 4.25, 2.0);
                        }
                    } else if (kind == DecorationAssetCache::ButtonKind::Minimize) {
                        if (hovered) {
                            // Crisp Warm Green horizontal minus bar (−, 13 x 2.4)
                            shape_sdf = rounded_box_sdf(lx, ly, cx, cy, 6.5, 1.2, 1.2);
                        } else {
                            // Clearly visible solid Warm Green downward triangle (▽)
                            shape_sdf = point_in_triangle_sdf(lx, ly,
                                                              cx - 6.5, cy - 4.2,
                                                              cx + 6.5, cy - 4.2,
                                                              cx,       cy + 5.0);
                        }
                    } else {
                        if (hovered) {
                            // Crisp Warm Red Cross (×, 1.8px stroke -> half-stroke 0.9px)
                            const double d1 = dist_to_segment(lx, ly, cx - 4.4, cy - 4.4, cx + 4.4, cy + 4.4);
                            const double d2 = dist_to_segment(lx, ly, cx - 4.4, cy + 4.4, cx + 4.4, cy - 4.4);
                            shape_sdf = std::min(d1, d2) - 0.9;
                        } else {
                            // Clean solid Warm Red circle (13x13, r=6.5) with NO inner cross
                            shape_sdf = std::hypot(lx - cx, ly - cy) - 6.5;
                        }
                    }

                    if (shape_sdf > 0.35) {
                        continue;
                    }
                    const double shape_cov = (shape_sdf <= -0.35) ? 1.0 : smoothstep(0.35, -0.35, shape_sdf);
                    const double sa = base_alpha * shape_cov;
                    if (sa <= 1e-6) {
                        continue;
                    }

                    accum_r += static_cast<double>(fill_color[0]) * sa;
                    accum_g += static_cast<double>(fill_color[1]) * sa;
                    accum_b += static_cast<double>(fill_color[2]) * sa;
                    accum_a += sa;
                }
            }

            constexpr double inv = 1.0 / (kSub * kSub);
            const double a = accum_a * inv;
            if (a > 1e-6) {
                pixels[static_cast<size_t>(py) * static_cast<size_t>(PW) + static_cast<size_t>(px)] = pack_premul_argb(
                    accum_r / accum_a, accum_g / accum_a, accum_b / accum_a, a);
            }
        }
    }

    return make_pixel_buffer(PW, PH, std::move(pixels));
}

} // namespace

DecorationAssetCache::~DecorationAssetCache() {
    release();
}

void DecorationAssetCache::release() {
    drop_buffer(m_shadow_active.tl);
    drop_buffer(m_shadow_active.t);
    drop_buffer(m_shadow_active.tr);
    drop_buffer(m_shadow_active.l);
    drop_buffer(m_shadow_active.r);
    drop_buffer(m_shadow_active.bl);
    drop_buffer(m_shadow_active.b);
    drop_buffer(m_shadow_active.br);

    drop_buffer(m_shadow_inactive.tl);
    drop_buffer(m_shadow_inactive.t);
    drop_buffer(m_shadow_inactive.tr);
    drop_buffer(m_shadow_inactive.l);
    drop_buffer(m_shadow_inactive.r);
    drop_buffer(m_shadow_inactive.bl);
    drop_buffer(m_shadow_inactive.b);
    drop_buffer(m_shadow_inactive.br);

    drop_buffer(m_corner_tl_active);
    drop_buffer(m_corner_tr_active);
    drop_buffer(m_corner_bl_active);
    drop_buffer(m_corner_br_active);
    drop_buffer(m_corner_tl_inactive);
    drop_buffer(m_corner_tr_inactive);
    drop_buffer(m_corner_bl_inactive);
    drop_buffer(m_corner_br_inactive);

    drop_buffer(m_close_active);
    drop_buffer(m_close_hover);
    drop_buffer(m_close_inactive);
    drop_buffer(m_min_active);
    drop_buffer(m_min_hover);
    drop_buffer(m_min_inactive);
    drop_buffer(m_max_active);
    drop_buffer(m_max_hover);
    drop_buffer(m_max_inactive);

    m_ready = false;
}

void DecorationAssetCache::rebuild(const DecorationTheme& theme) {
    release();

    m_shadow_active = bake_shadow_set(true);
    m_shadow_inactive = bake_shadow_set(false);

    m_corner_tl_active   = bake_rounded_corner(theme.title_bg_active,   theme.border_active,   false, false);
    m_corner_tr_active   = bake_rounded_corner(theme.title_bg_active,   theme.border_active,   true,  false);
    m_corner_bl_active   = bake_rounded_corner(theme.title_bg_active,   theme.border_active,   false, true);
    m_corner_br_active   = bake_rounded_corner(theme.title_bg_active,   theme.border_active,   true,  true);
    m_corner_tl_inactive = bake_rounded_corner(theme.title_bg_inactive, theme.border_inactive, false, false);
    m_corner_tr_inactive = bake_rounded_corner(theme.title_bg_inactive, theme.border_inactive, true,  false);
    m_corner_bl_inactive = bake_rounded_corner(theme.title_bg_inactive, theme.border_inactive, false, true);
    m_corner_br_inactive = bake_rounded_corner(theme.title_bg_inactive, theme.border_inactive, true,  true);

    m_close_active   = bake_window_control(ButtonKind::Close,    theme.control_stroke,  theme.close_fill, true,  false);
    m_close_hover    = bake_window_control(ButtonKind::Close,    theme.control_stroke,  theme.close_fill, true,  true);
    m_close_inactive = bake_window_control(ButtonKind::Close,    theme.inactive_fill,   theme.close_fill, false, false);
    m_min_active     = bake_window_control(ButtonKind::Minimize, theme.control_stroke,  theme.min_fill,   true,  false);
    m_min_hover      = bake_window_control(ButtonKind::Minimize, theme.control_stroke,  theme.min_fill,   true,  true);
    m_min_inactive   = bake_window_control(ButtonKind::Minimize, theme.inactive_fill,   theme.min_fill,   false, false);
    m_max_active     = bake_window_control(ButtonKind::Maximize, theme.control_stroke,  theme.max_fill,   true,  false);
    m_max_hover      = bake_window_control(ButtonKind::Maximize, theme.control_stroke,  theme.max_fill,   true,  true);
    m_max_inactive   = bake_window_control(ButtonKind::Maximize, theme.inactive_fill,   theme.max_fill,   false, false);

    m_ready = true;
}

struct wlr_buffer* DecorationAssetCache::control_button(ButtonKind kind, bool active, bool hovered) const noexcept {
    switch (kind) {
        case ButtonKind::Close:
            if (!active) return m_close_inactive;
            return hovered ? m_close_hover : m_close_active;
        case ButtonKind::Minimize:
            if (!active) return m_min_inactive;
            return hovered ? m_min_hover : m_min_active;
        case ButtonKind::Maximize:
            if (!active) return m_max_inactive;
            return hovered ? m_max_hover : m_max_active;
    }
    return m_close_active;
}

struct wlr_buffer* create_argb_buffer(int32_t width, int32_t height, std::vector<uint32_t>&& pixels) {
    if (width <= 0 || height <= 0) {
        return nullptr;
    }
    const size_t required = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (pixels.size() < required) {
        return nullptr;
    }
    return make_pixel_buffer(width, height, std::move(pixels));
}

} // namespace tinexus::comp
