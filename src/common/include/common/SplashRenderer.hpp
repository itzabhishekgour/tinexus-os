// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace tinexus::common::splash {

struct BgrtImage {
    bool valid{false};
    int xoffset{0};
    int yoffset{0};
    int width{0};
    int height{0};
    std::vector<uint8_t> rgba;
};

namespace detail {

inline bool read_sysfs_int(const char* path, int& out_val) {
    std::ifstream f(path);
    if (!f.is_open()) return false;
    return static_cast<bool>(f >> out_val);
}

inline std::vector<uint8_t> read_binary_sequential(const char* path, size_t max_bytes = 16u * 1024u * 1024u) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    std::vector<uint8_t> out;
    char buf[8192];
    while (f.read(buf, sizeof(buf)) || f.gcount() > 0) {
        const size_t n = static_cast<size_t>(f.gcount());
        if (out.size() + n > max_bytes) {
            return {};
        }
        out.insert(out.end(), reinterpret_cast<const uint8_t*>(buf), reinterpret_cast<const uint8_t*>(buf) + n);
        if (!f) break;
    }
    return out;
}

inline uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t read_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline int32_t read_le32s(const uint8_t* p) {
    return static_cast<int32_t>(read_le32(p));
}

inline int trailing_zeros(uint32_t mask) {
    if (mask == 0) return 0;
    int tz = 0;
    while ((mask & 1u) == 0u) {
        mask >>= 1u;
        ++tz;
    }
    return tz;
}

inline uint8_t extract_channel(uint32_t px, uint32_t mask) {
    if (mask == 0) return 0;
    const int shift = trailing_zeros(mask);
    const uint32_t max_val = mask >> shift;
    const uint32_t val = (px & mask) >> shift;
    if (max_val == 255u) return static_cast<uint8_t>(val);
    return static_cast<uint8_t>((val * 255u) / std::max(1u, max_val));
}

} // namespace detail

/**
 * @brief Loads the UEFI ACPI BGRT OEM boot bitmap from /sys/firmware/acpi/bgrt/.
 *
 * Reads /sys/firmware/acpi/bgrt/image sequentially (safe on sysfs virtual files),
 * accepts valid type == 0 BMPs even if firmware/GRUB cleared status bit 0, and
 * decodes 8bpp paletted, 24bpp BGR, and 32bpp BGRA/BGRX/bitfield BMPs.
 */
inline BgrtImage load_acpi_bgrt(const std::string& bgrt_dir = "/sys/firmware/acpi/bgrt") {
    BgrtImage out;
    int type = -1;
    if (!detail::read_sysfs_int((bgrt_dir + "/type").c_str(), type) || type != 0) {
        return out;
    }
    int status = 0;
    (void)detail::read_sysfs_int((bgrt_dir + "/status").c_str(), status);
    (void)detail::read_sysfs_int((bgrt_dir + "/xoffset").c_str(), out.xoffset);
    (void)detail::read_sysfs_int((bgrt_dir + "/yoffset").c_str(), out.yoffset);
    (void)status; // GRUB graphical modeset frequently leaves status == 0 even when image is valid.

    const std::vector<uint8_t> raw = detail::read_binary_sequential((bgrt_dir + "/image").c_str());
    if (raw.size() < 54 || raw[0] != 'B' || raw[1] != 'M') {
        return out;
    }

    const uint32_t pixel_offset = detail::read_le32(raw.data() + 10);
    const uint32_t dib_size = detail::read_le32(raw.data() + 14);
    if (dib_size < 40 || pixel_offset >= raw.size()) {
        return out;
    }

    const int32_t bmp_w = detail::read_le32s(raw.data() + 18);
    const int32_t bmp_h_raw = detail::read_le32s(raw.data() + 22);
    const uint16_t planes = detail::read_le16(raw.data() + 26);
    const uint16_t bpp = detail::read_le16(raw.data() + 28);
    const uint32_t compression = detail::read_le32(raw.data() + 30);
    const uint32_t colors_used = detail::read_le32(raw.data() + 46);

    if (planes != 1 || bmp_w <= 0 || bmp_h_raw == 0) {
        return out;
    }
    const bool top_down = (bmp_h_raw < 0);
    const int abs_h = top_down ? -bmp_h_raw : bmp_h_raw;
    if (bmp_w > 4096 || abs_h > 4096) {
        return out;
    }
    if ((bpp != 8 && bpp != 24 && bpp != 32) || (compression != 0 && compression != 3)) {
        return out;
    }

    const size_t row_stride = ((static_cast<size_t>(bmp_w) * bpp + 31u) / 32u) * 4u;
    if (static_cast<size_t>(pixel_offset) + row_stride * static_cast<size_t>(abs_h) > raw.size()) {
        return out;
    }

    const size_t palette_offset = 14u + static_cast<size_t>(dib_size);
    const uint32_t palette_entries = (bpp == 8) ? (colors_used > 0 ? std::min<uint32_t>(colors_used, 256u) : 256u) : 0u;
    if (bpp == 8 && palette_offset + static_cast<size_t>(palette_entries) * 4u > raw.size()) {
        return out;
    }

    uint32_t r_mask = 0x00FF0000u;
    uint32_t g_mask = 0x0000FF00u;
    uint32_t b_mask = 0x000000FFu;
    uint32_t a_mask = 0xFF000000u;
    if (compression == 3 && raw.size() >= 14u + 40u + 12u) {
        r_mask = detail::read_le32(raw.data() + 54);
        g_mask = detail::read_le32(raw.data() + 58);
        b_mask = detail::read_le32(raw.data() + 62);
        if (dib_size >= 56 && raw.size() >= 70) {
            a_mask = detail::read_le32(raw.data() + 66);
        } else {
            a_mask = 0;
        }
    }

    out.width = bmp_w;
    out.height = abs_h;
    out.rgba.resize(static_cast<size_t>(bmp_w) * static_cast<size_t>(abs_h) * 4u);

    bool any_nonzero_alpha = false;
    for (int y = 0; y < abs_h; ++y) {
        const int src_y = top_down ? y : (abs_h - 1 - y);
        const uint8_t* src_row = raw.data() + pixel_offset + static_cast<size_t>(src_y) * row_stride;
        uint8_t* dst_row = out.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(bmp_w) * 4u;
        for (int x = 0; x < bmp_w; ++x) {
            if (bpp == 8) {
                const uint8_t idx = src_row[x];
                if (idx < palette_entries) {
                    const uint8_t* pal = raw.data() + palette_offset + static_cast<size_t>(idx) * 4u;
                    dst_row[x * 4 + 0] = pal[2];
                    dst_row[x * 4 + 1] = pal[1];
                    dst_row[x * 4 + 2] = pal[0];
                } else {
                    dst_row[x * 4 + 0] = 0;
                    dst_row[x * 4 + 1] = 0;
                    dst_row[x * 4 + 2] = 0;
                }
                dst_row[x * 4 + 3] = 255;
                any_nonzero_alpha = true;
            } else if (bpp == 24) {
                dst_row[x * 4 + 0] = src_row[x * 3 + 2];
                dst_row[x * 4 + 1] = src_row[x * 3 + 1];
                dst_row[x * 4 + 2] = src_row[x * 3 + 0];
                dst_row[x * 4 + 3] = 255;
                any_nonzero_alpha = true;
            } else {
                const uint32_t px = detail::read_le32(src_row + x * 4);
                const uint8_t r = (compression == 3) ? detail::extract_channel(px, r_mask) : static_cast<uint8_t>((px >> 16) & 0xFF);
                const uint8_t g = (compression == 3) ? detail::extract_channel(px, g_mask) : static_cast<uint8_t>((px >> 8) & 0xFF);
                const uint8_t b = (compression == 3) ? detail::extract_channel(px, b_mask) : static_cast<uint8_t>(px & 0xFF);
                const uint8_t a = (compression == 3 && a_mask == 0) ? 255 :
                                  (compression == 3) ? detail::extract_channel(px, a_mask) : static_cast<uint8_t>((px >> 24) & 0xFF);
                if (a != 0) any_nonzero_alpha = true;
                dst_row[x * 4 + 0] = r;
                dst_row[x * 4 + 1] = g;
                dst_row[x * 4 + 2] = b;
                dst_row[x * 4 + 3] = a;
            }
        }
    }

    if (!any_nonzero_alpha) {
        for (size_t i = 3; i < out.rgba.size(); i += 4) {
            out.rgba[i] = 255;
        }
    }

    out.valid = true;
    return out;
}

inline std::vector<uint8_t> resize_rgba_hq(const uint8_t* src, int src_w, int src_h, int dst_w, int dst_h) {
    std::vector<uint8_t> dst(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4, 0);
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
                    const size_t idx = (static_cast<size_t>(sy) * static_cast<size_t>(src_w) + static_cast<size_t>(sx)) * 4;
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
                const size_t out_idx = (static_cast<size_t>(dy) * static_cast<size_t>(dst_w) + static_cast<size_t>(dx)) * 4;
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

struct SplashLayout {
    int logo_w{0};
    int logo_h{0};
    std::vector<uint8_t> logo_pixels;
    int logo_x{0};
    int logo_y{0};
    float logo_cx{0.0f};
    float logo_cy{0.0f};
    int halo_r{0};

    int bar_w{180};
    int bar_h{4};
    int bar_x{0};
    int bar_y{0};
    float bar_cx{0.0f};
    float bar_cy{0.0f};
    float bar_half_w{90.0f};
    float bar_half_h{2.0f};

    bool show_tinexus_logo{true};
    bool has_bgrt{false};
    int bgrt_x{0};
    int bgrt_y{0};
    int bgrt_w{0};
    int bgrt_h{0};

    int rect_x0{0};
    int rect_y0{0};
    int rect_x1{0};
    int rect_y1{0};
    int rect_w{1};
    int rect_h{1};
    std::vector<uint32_t> backbuf;
};

inline SplashLayout build_splash_layout(int fb_w, int fb_h,
                                        const uint8_t* raw_logo, int raw_w, int raw_h,
                                        const BgrtImage& bgrt) {
    SplashLayout l;
    l.has_bgrt = bgrt.valid && bgrt.width > 0 && bgrt.height > 0 &&
                 bgrt.width <= fb_w && bgrt.height <= fb_h;

    if (l.has_bgrt) {
        l.bgrt_x = std::clamp(bgrt.xoffset, 0, std::max(0, fb_w - bgrt.width));
        l.bgrt_y = std::clamp(bgrt.yoffset, 0, std::max(0, fb_h - bgrt.height));
        l.bgrt_w = bgrt.width;
        l.bgrt_h = bgrt.height;
    }

    const int target_logo_px = l.has_bgrt
        ? std::clamp(static_cast<int>(std::lround(static_cast<double>(fb_h) * 0.068)), 64, 96)
        : std::clamp(static_cast<int>(std::lround(static_cast<double>(fb_h) * 0.098)), 96, 144);

    if (raw_logo && raw_w > 0 && raw_h > 0) {
        const float aspect = static_cast<float>(raw_w) / static_cast<float>(raw_h);
        if (aspect >= 1.0f) {
            l.logo_w = target_logo_px;
            l.logo_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(target_logo_px) / aspect)));
        } else {
            l.logo_h = target_logo_px;
            l.logo_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(target_logo_px) * aspect)));
        }
        l.logo_pixels = resize_rgba_hq(raw_logo, raw_w, raw_h, l.logo_w, l.logo_h);
    }

    const float ui_scale = static_cast<float>(
        std::clamp(static_cast<int>(std::lround(static_cast<double>(fb_h) * 0.098)), 96, 144)) / 104.0f;
    l.bar_w = std::clamp(static_cast<int>(std::lround(180.0f * ui_scale)), 160, 260);
    l.bar_h = std::clamp(static_cast<int>(std::lround(4.0f * ui_scale)), 4, 6);
    const int gap = std::clamp(static_cast<int>(std::lround(26.0f * ui_scale)), 18, 40);

    l.show_tinexus_logo = !l.logo_pixels.empty();
    const int eff_logo_h = l.show_tinexus_logo ? l.logo_h : 0;

    if (l.has_bgrt) {
        const int bgrt_bottom = l.bgrt_y + l.bgrt_h;
        const int min_top = bgrt_bottom + std::clamp(fb_h / 32, 16, 40);
        const int desired_top = std::max(min_top, static_cast<int>(std::lround(fb_h * 0.68)));
        const int total_sub_h = eff_logo_h + (eff_logo_h > 0 ? gap : 0) + l.bar_h;

        if (desired_top + total_sub_h <= fb_h - 32) {
            l.logo_y = desired_top;
            l.bar_y = l.logo_y + eff_logo_h + gap;
        } else if (min_top + l.bar_h <= fb_h - 24) {
            l.show_tinexus_logo = false;
            l.bar_y = std::min(fb_h - 48, min_top);
            l.logo_y = l.bar_y;
        } else {
            l.show_tinexus_logo = false;
            l.bar_y = fb_h - 40;
            l.logo_y = l.bar_y;
        }
    } else {
        const int group_h = (eff_logo_h > 0 ? eff_logo_h : target_logo_px) + gap + l.bar_h;
        l.logo_y = (fb_h - group_h) / 2;
        l.bar_y = l.logo_y + (eff_logo_h > 0 ? eff_logo_h : target_logo_px) + gap;
    }

    l.logo_x = (fb_w - l.logo_w) / 2;
    l.logo_cx = static_cast<float>(fb_w) * 0.5f;
    l.logo_cy = static_cast<float>(l.logo_y) + static_cast<float>(eff_logo_h > 0 ? eff_logo_h : target_logo_px) * 0.5f;

    l.bar_x = (fb_w - l.bar_w) / 2;
    l.bar_cx = static_cast<float>(l.bar_x) + static_cast<float>(l.bar_w) * 0.5f;
    l.bar_cy = static_cast<float>(l.bar_y) + static_cast<float>(l.bar_h) * 0.5f;
    l.bar_half_w = static_cast<float>(l.bar_w) * 0.5f;
    l.bar_half_h = static_cast<float>(l.bar_h) * 0.5f;

    l.halo_r = l.show_tinexus_logo
        ? static_cast<int>(std::lround(static_cast<float>(target_logo_px) * 1.15f))
        : 24;

    l.rect_x0 = std::min(static_cast<int>(l.logo_cx) - l.halo_r, l.bar_x - 4);
    l.rect_y0 = l.show_tinexus_logo ? (static_cast<int>(l.logo_cy) - l.halo_r) : (l.bar_y - 4);
    l.rect_x1 = std::max(static_cast<int>(l.logo_cx) + l.halo_r, l.bar_x + l.bar_w + 4);
    l.rect_y1 = std::max(l.show_tinexus_logo ? (static_cast<int>(l.logo_cy) + l.halo_r) : (l.bar_y + l.bar_h + 4),
                         l.bar_y + l.bar_h + 4);

    l.rect_x0 = std::max(0, l.rect_x0);
    l.rect_y0 = std::max(0, l.rect_y0);
    l.rect_x1 = std::min(fb_w, l.rect_x1);
    l.rect_y1 = std::min(fb_h, l.rect_y1);
    l.rect_w = std::max(1, l.rect_x1 - l.rect_x0);
    l.rect_h = std::max(1, l.rect_y1 - l.rect_y0);

    l.backbuf.assign(static_cast<size_t>(l.rect_w) * static_cast<size_t>(l.rect_h), 0);
    return l;
}

inline float splash_smoothstep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float splash_sdf_pill(float px, float py, float cx, float cy, float half_w, float half_h) {
    const float r = half_h;
    const float inner_half_w = std::max(0.0f, half_w - r);
    const float dx = std::max(0.0f, std::fabs(px - cx) - inner_half_w);
    const float dy = py - cy;
    return std::sqrt(dx * dx + dy * dy) - r;
}

/**
 * @brief Renders the full-screen opaque ARGB8888 splash curtain buffer for compositor KMS scanout.
 */
inline std::vector<uint32_t> render_fullscreen_splash_argb(
    int fb_w, int fb_h, const uint8_t* raw_logo, int raw_w, int raw_h, const BgrtImage& bgrt) {
    std::vector<uint32_t> fb(static_cast<size_t>(fb_w) * static_cast<size_t>(fb_h), 0xFF000000u);
    const SplashLayout l = build_splash_layout(fb_w, fb_h, raw_logo, raw_w, raw_h, bgrt);

    if (l.has_bgrt && bgrt.valid) {
        for (int y = 0; y < l.bgrt_h; ++y) {
            const int dy = l.bgrt_y + y;
            if (dy < 0 || dy >= fb_h) continue;
            for (int x = 0; x < l.bgrt_w; ++x) {
                const int dx = l.bgrt_x + x;
                if (dx < 0 || dx >= fb_w) continue;
                const size_t sidx = (static_cast<size_t>(y) * static_cast<size_t>(l.bgrt_w) + static_cast<size_t>(x)) * 4u;
                const float a = static_cast<float>(bgrt.rgba[sidx + 3]) / 255.0f;
                const uint32_t ir = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[sidx + 0] * a + 0.5f), 0, 255));
                const uint32_t ig = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[sidx + 1] * a + 0.5f), 0, 255));
                const uint32_t ib = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[sidx + 2] * a + 0.5f), 0, 255));
                fb[static_cast<size_t>(dy) * static_cast<size_t>(fb_w) + static_cast<size_t>(dx)] =
                    0xFF000000u | (ir << 16) | (ig << 8) | ib;
            }
        }
    }

    const float inv_halo_r2 = 1.0f / static_cast<float>(std::max(1, l.halo_r * l.halo_r));
    for (int py = l.rect_y0; py < l.rect_y1; ++py) {
        const float dy_c = static_cast<float>(py) + 0.5f - l.logo_cy;
        const float dy_c2 = dy_c * dy_c;
        const bool in_logo_y = l.show_tinexus_logo && py >= l.logo_y && py < l.logo_y + l.logo_h;
        const bool in_bar_y = py >= l.bar_y - 2 && py < l.bar_y + l.bar_h + 2;

        for (int px = l.rect_x0; px < l.rect_x1; ++px) {
            float r = 0.0f, g = 0.0f, b = 0.0f;

            if (l.show_tinexus_logo) {
                const float dx_c = static_cast<float>(px) + 0.5f - l.logo_cx;
                const float norm_r2 = (dx_c * dx_c + dy_c2) * inv_halo_r2;
                if (norm_r2 < 1.0f) {
                    const float falloff = 1.0f - norm_r2;
                    const float glow = falloff * falloff * 0.10f;
                    r += 56.0f * glow;
                    g += 189.0f * glow;
                    b += 248.0f * glow;
                }
            }

            if (in_logo_y && px >= l.logo_x && px < l.logo_x + l.logo_w) {
                const size_t lidx = (static_cast<size_t>(py - l.logo_y) * static_cast<size_t>(l.logo_w) +
                                     static_cast<size_t>(px - l.logo_x)) * 4u;
                const float la = static_cast<float>(l.logo_pixels[lidx + 3]) / 255.0f;
                if (la > 0.002f) {
                    const float inv_la = 1.0f - la;
                    r = static_cast<float>(l.logo_pixels[lidx + 0]) * la + r * inv_la;
                    g = static_cast<float>(l.logo_pixels[lidx + 1]) * la + g * inv_la;
                    b = static_cast<float>(l.logo_pixels[lidx + 2]) * la + b * inv_la;
                }
            }

            if (in_bar_y && px >= l.bar_x - 2 && px < l.bar_x + l.bar_w + 2) {
                const float dist = splash_sdf_pill(static_cast<float>(px) + 0.5f,
                                                   static_cast<float>(py) + 0.5f,
                                                   l.bar_cx, l.bar_cy, l.bar_half_w, l.bar_half_h);
                const float cov = splash_smoothstep(0.75f, -0.75f, dist);
                if (cov > 0.002f) {
                    const float inv_cov = 1.0f - cov;
                    r = 226.0f * cov + r * inv_cov;
                    g = 235.0f * cov + g * inv_cov;
                    b = 248.0f * cov + b * inv_cov;
                }
            }

            const uint32_t ir = static_cast<uint32_t>(std::clamp(static_cast<int>(r + 0.5f), 0, 255));
            const uint32_t ig = static_cast<uint32_t>(std::clamp(static_cast<int>(g + 0.5f), 0, 255));
            const uint32_t ib = static_cast<uint32_t>(std::clamp(static_cast<int>(b + 0.5f), 0, 255));
            fb[static_cast<size_t>(py) * static_cast<size_t>(fb_w) + static_cast<size_t>(px)] =
                0xFF000000u | (ir << 16) | (ig << 8) | ib;
        }
    }

    return fb;
}

} // namespace tinexus::common::splash
