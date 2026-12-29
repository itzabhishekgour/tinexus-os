// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_DIFFUSION_GEOMETRY_HPP
#define TINEXUS_COMP_DIFFUSION_GEOMETRY_HPP

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tinexus::comp {

constexpr double kDefaultDiffusionDurationSec = 0.600;       // Minimize & restore (unchanged)
constexpr double kDefaultDiffusionOpenDurationSec = 0.400;   // Open only (single constant)
constexpr double kDefaultDiffusionCloseDurationSec = 0.350;  // Close only (unchanged)
constexpr double kDiffusionFadeDurationSec = 0.140;          // Reduced motion / concurrency cap fade
constexpr size_t kMaxConcurrentDiffusions = 4;               // Max simultaneous warp diffusions
constexpr double kDefaultDiffusionNeckHalfWidth = 18.0;
constexpr double kDefaultDiffusionLeftEdgeExponent = 0.55;
constexpr double kDefaultDiffusionRightEdgeExponent = 1.8;
constexpr size_t kDefaultDiffusionStripCount = 40;
constexpr size_t kDefaultDiffusionMeshRows = 64;
constexpr size_t kMinDiffusionStripCount = 4;
constexpr size_t kMaxDiffusionStripCount = 128;

enum class DiffusionPlayMode {
    Warp,
    Fade
};

// Selects full Fluid Diffusion warp vs short opacity fade when reduced motion is active
// or when simultaneous warp diffusions have reached the concurrency cap.
[[nodiscard]] inline DiffusionPlayMode select_diffusion_play_mode(
    bool reduced_motion,
    size_t active_warp_count,
    size_t max_concurrent_warps = kMaxConcurrentDiffusions) noexcept {
    if (reduced_motion || active_warp_count >= max_concurrent_warps) {
        return DiffusionPlayMode::Fade;
    }
    return DiffusionPlayMode::Warp;
}

// Parses `reduced_motion` boolean key from settings.toml content (ignores comments/quotes).
[[nodiscard]] inline bool parse_reduced_motion_setting(
    std::string_view toml_text,
    bool default_value = false) noexcept {
    bool result = default_value;
    size_t pos = 0;
    while (pos < toml_text.size()) {
        size_t nl = toml_text.find('\n', pos);
        if (nl == std::string_view::npos) nl = toml_text.size();
        std::string_view line = toml_text.substr(pos, nl - pos);
        pos = nl + 1;

        const size_t hash = line.find('#');
        if (hash != std::string_view::npos) line = line.substr(0, hash);
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;

        auto trim = [](std::string_view s) noexcept {
            const size_t a = s.find_first_not_of(" \t\r\n\"'");
            if (a == std::string_view::npos) return std::string_view{};
            const size_t b = s.find_last_not_of(" \t\r\n\"'");
            return s.substr(a, b - a + 1);
        };
        const std::string_view key = trim(line.substr(0, eq));
        if (key != "reduced_motion") continue;
        const std::string_view val = trim(line.substr(eq + 1));
        if (val == "true" || val == "1") {
            result = true;
        } else if (val == "false" || val == "0") {
            result = false;
        }
    }
    return result;
}

// Minimal pure tracker modeling pending close snapshot cache lifetime across refused closes.
struct PendingCloseState {
    uint64_t snapshot_token{0};
    int64_t captured_ms{0};
};

class PendingCloseTracker {
public:
    void record(uint64_t window_id, uint64_t snapshot_token, int64_t now_ms) {
        m_entries[window_id] = PendingCloseState{snapshot_token, now_ms};
    }

    // Called when a client declines close (e.g. save dialog) so next unmap takes a fresh snapshot.
    bool discard(uint64_t window_id) noexcept {
        return m_entries.erase(window_id) > 0;
    }

    // Returns cached token (and erases it) if present and within max_age_ms; otherwise 0.
    uint64_t consume_if_fresh(uint64_t window_id, int64_t now_ms, int64_t max_age_ms = 5000) noexcept {
        auto it = m_entries.find(window_id);
        if (it == m_entries.end()) return 0;
        const PendingCloseState st = it->second;
        m_entries.erase(it);
        if (st.snapshot_token == 0 || (now_ms - st.captured_ms) > max_age_ms) return 0;
        return st.snapshot_token;
    }

    [[nodiscard]] size_t size() const noexcept { return m_entries.size(); }

private:
    std::unordered_map<uint64_t, PendingCloseState> m_entries;
};

struct DiffusionRect {
    double x{0.0};
    double y{0.0};
    double w{0.0};
    double h{0.0};
};

struct DiffusionPadding {
    double left{0.0};
    double top{0.0};
    double right{0.0};
    double bottom{0.0};
};

struct DiffusionStrip {
    bool enabled{false};
    int32_t dst_x{0};
    int32_t dst_y{0};
    int32_t dst_w{0};
    int32_t dst_h{0};
    double src_x{0.0};
    double src_y{0.0};
    double src_w{0.0};
    double src_h{0.0};
};

struct DiffusionFrame {
    double t{0.0};
    double shape{0.0};
    double slide{0.0};
    double win_top{0.0};
    double win_bottom{0.0};
    double padded_top{0.0};
    double padded_bottom{0.0};
    double snap_w{0.0};
    double snap_h{0.0};
    size_t visible_strip_count{0};
    std::vector<DiffusionStrip> strips;
};

struct DiffusionMeshVertex {
    float x{0.0f};
    float y{0.0f};
    float u{0.0f};
    float v{0.0f};
};

struct DiffusionMeshParams {
    double canvas_x{0.0};
    double canvas_y{0.0};
    double canvas_w{0.0};
    double canvas_h{0.0};
    double win_x{0.0};
    double win_y{0.0};
    double win_w{0.0};
    double win_h{0.0};
    double pad_l{0.0};
    double pad_t{0.0};
    double pad_r{0.0};
    double pad_b{0.0};
    double logo_x{0.0};
    double logo_y{0.0};
    double neck_half_w{kDefaultDiffusionNeckHalfWidth};
    double shape{0.0};
    double slide{0.0};
    double padded_top{0.0};
    double padded_bottom{0.0};
    double win_bottom_final{0.0};
    double denom{1.0};
    double left_exp{1.0};
    double right_exp{1.0};
    bool anchor_below{false};
    bool visible{false};
    std::vector<DiffusionMeshVertex> vertices; // GL_TRIANGLE_STRIP, shared rows
};

[[nodiscard]] inline double diffusion_smoothstep(double v) noexcept {
    const double c = std::clamp(v, 0.0, 1.0);
    return c * c * (3.0 - 2.0 * c);
}

[[nodiscard]] inline double diffusion_lerp(double a, double b, double t) noexcept {
    return a + (b - a) * t;
}

struct DiffusionEdgeExponents {
    double left{1.0};
    double right{1.0};
};

// Blends the diagonal sweep exponents in as window width grows from 60% to 90% of output width.
[[nodiscard]] inline DiffusionEdgeExponents compute_diffusion_edge_exponents(
    double win_w,
    double output_w,
    double left_exp_target = kDefaultDiffusionLeftEdgeExponent,
    double right_exp_target = kDefaultDiffusionRightEdgeExponent) noexcept {
    if (output_w <= 0.0) {
        return DiffusionEdgeExponents{1.0, 1.0};
    }
    const double w = diffusion_smoothstep(((win_w / output_w) - 0.6) / 0.3);
    return DiffusionEdgeExponents{
        diffusion_lerp(1.0, left_exp_target, w),
        diffusion_lerp(1.0, right_exp_target, w)
    };
}

struct DiffusionRowEdges {
    double win_left{0.0};
    double win_right{0.0};
    double padded_left{0.0};
    double padded_right{0.0};
};

// Shared edge warp used by both the GLES2 mesh and the strip fallback.
[[nodiscard]] inline DiffusionRowEdges compute_diffusion_row_edges(
    const DiffusionRect& win,
    const DiffusionPadding& pad,
    double logo_x,
    double neck_half_w,
    double y,
    double win_edge_final,
    double denom,
    double shape,
    const DiffusionEdgeExponents& exps,
    bool anchor_below = false) noexcept {
    const double safe_w = std::max(0.0, win.w);
    const double dist = anchor_below ? (y - win_edge_final) : (win_edge_final - y);
    const double k = std::clamp(diffusion_smoothstep(dist / denom) * shape, 0.0, 1.0);
    const double k_left = (k > 0.0) ? std::pow(k, exps.left) : 0.0;
    const double k_right = (k > 0.0) ? std::pow(k, exps.right) : 0.0;
    const double win_left = diffusion_lerp(win.x, logo_x - neck_half_w, k_left);
    const double win_right = diffusion_lerp(win.x + safe_w, logo_x + neck_half_w, k_right);
    const double cur_w = std::max(0.0, win_right - win_left);
    const double sx = (safe_w > 0.0) ? (cur_w / safe_w) : 0.0;
    return DiffusionRowEdges{
        win_left,
        win_right,
        win_left - std::max(0.0, pad.left) * sx,
        win_right + std::max(0.0, pad.right) * sx
    };
}

[[nodiscard]] inline DiffusionRect compute_diffusion_canvas_bounds(
    const DiffusionRect& win,
    const DiffusionPadding& pad,
    double logo_x,
    double logo_y,
    double neck_half_w = kDefaultDiffusionNeckHalfWidth) noexcept {
    const double safe_w = std::max(0.0, win.w);
    const double safe_h = std::max(0.0, win.h);
    const double safe_pl = std::max(0.0, pad.left);
    const double safe_pt = std::max(0.0, pad.top);
    const double safe_pr = std::max(0.0, pad.right);
    const double safe_pb = std::max(0.0, pad.bottom);

    const double x0 = std::floor(std::min(win.x, logo_x - neck_half_w) - safe_pl) - 2.0;
    const double y0 = std::floor(std::min(win.y, logo_y) - safe_pt) - 2.0;
    const double x1 = std::ceil(std::max(win.x + safe_w, logo_x + neck_half_w) + safe_pr) + 2.0;
    const double y1 = std::ceil(std::max(win.y + safe_h, logo_y) + safe_pb) + 2.0;
    return DiffusionRect{x0, y0, std::max(1.0, x1 - x0), std::max(1.0, y1 - y0)};
}

[[nodiscard]] inline DiffusionMeshParams compute_diffusion_mesh(
    const DiffusionRect& win,
    const DiffusionPadding& pad,
    const DiffusionRect& canvas,
    double logo_x,
    double logo_y,
    double t,
    size_t rows = kDefaultDiffusionMeshRows,
    double neck_half_w = kDefaultDiffusionNeckHalfWidth,
    double output_w = 0.0) {
    DiffusionMeshParams mp{};
    const double clamped_t = std::clamp(t, 0.0, 1.0);
    const size_t n = std::clamp<size_t>(rows, 4, 256);
    const double safe_w = std::max(0.0, win.w);
    const double safe_h = std::max(0.0, win.h);
    const double safe_pl = std::max(0.0, pad.left);
    const double safe_pt = std::max(0.0, pad.top);
    const double safe_pr = std::max(0.0, pad.right);
    const double safe_pb = std::max(0.0, pad.bottom);

    const double m = 1.0 - clamped_t;
    const double shape = diffusion_smoothstep(m / 0.45);
    const double slide = diffusion_smoothstep((m - 0.25) / 0.75);

    const double win_bottom_final = win.y + safe_h;
    const bool anchor_below = (logo_y > win.y + safe_h * 0.5);
    const double win_top = anchor_below
        ? diffusion_lerp(win.y, logo_y, slide)
        : diffusion_lerp(win.y, logo_y, shape);
    const double win_bottom = anchor_below
        ? diffusion_lerp(win_bottom_final, logo_y, shape)
        : diffusion_lerp(win_bottom_final, logo_y, slide);
    const double cur_h = win_bottom - win_top;
    const double sy = (safe_h > 0.0) ? std::max(0.0, cur_h / safe_h) : 0.0;
    const double padded_top = win_top - safe_pt * sy;
    const double padded_bottom = win_bottom + safe_pb * sy;
    const double edge_final = anchor_below ? win.y : win_bottom_final;
    const double denom = anchor_below
        ? std::max(1.0, logo_y - win.y)
        : std::max(1.0, win_bottom_final - logo_y);

    const DiffusionEdgeExponents exps = compute_diffusion_edge_exponents(safe_w, output_w);

    mp.canvas_x = canvas.x;
    mp.canvas_y = canvas.y;
    mp.canvas_w = canvas.w;
    mp.canvas_h = canvas.h;
    mp.win_x = win.x;
    mp.win_y = win.y;
    mp.win_w = safe_w;
    mp.win_h = safe_h;
    mp.pad_l = safe_pl;
    mp.pad_t = safe_pt;
    mp.pad_r = safe_pr;
    mp.pad_b = safe_pb;
    mp.logo_x = logo_x;
    mp.logo_y = logo_y;
    mp.neck_half_w = neck_half_w;
    mp.shape = shape;
    mp.slide = slide;
    mp.padded_top = padded_top;
    mp.padded_bottom = padded_bottom;
    mp.win_bottom_final = edge_final;
    mp.denom = denom;
    mp.left_exp = exps.left;
    mp.right_exp = exps.right;
    mp.anchor_below = anchor_below;

    if (safe_w <= 0.0 || safe_h <= 0.0 || padded_bottom - padded_top < 0.25) {
        mp.visible = false;
        return mp;
    }

    mp.visible = true;
    mp.vertices.reserve((n + 1) * 2);
    // Pad mesh skirt slightly so fragment-level edge anti-aliasing is never clipped by triangle edges.
    constexpr double kAaSkirt = 1.5;
    for (size_t i = 0; i <= n; ++i) {
        const double f = static_cast<double>(i) / static_cast<double>(n);
        const double y = diffusion_lerp(padded_top, padded_bottom, f);
        const DiffusionRowEdges re = compute_diffusion_row_edges(
            win, pad, logo_x, neck_half_w, y, edge_final, denom, shape, exps, anchor_below);
        const double p_left = re.padded_left - kAaSkirt;
        const double p_right = re.padded_right + kAaSkirt;

        mp.vertices.push_back(DiffusionMeshVertex{
            static_cast<float>(p_left - canvas.x),
            static_cast<float>(y - canvas.y),
            0.0f,
            static_cast<float>(f)
        });
        mp.vertices.push_back(DiffusionMeshVertex{
            static_cast<float>(p_right - canvas.x),
            static_cast<float>(y - canvas.y),
            1.0f,
            static_cast<float>(f)
        });
    }
    return mp;
}

[[nodiscard]] inline size_t parse_diffusion_strip_count(const char* env_value) noexcept {
    if (!env_value || env_value[0] == '\0') {
        return kDefaultDiffusionStripCount;
    }
    char* end = nullptr;
    const long parsed = std::strtol(env_value, &end, 10);
    if (end == env_value || (end && *end != '\0') || parsed <= 0) {
        return kDefaultDiffusionStripCount;
    }
    return std::clamp<size_t>(static_cast<size_t>(parsed), kMinDiffusionStripCount, kMaxDiffusionStripCount);
}

[[nodiscard]] inline DiffusionFrame compute_diffusion_frame(
    const DiffusionRect& win,
    const DiffusionPadding& pad,
    double logo_x,
    double logo_y,
    double t,
    size_t strip_count = kDefaultDiffusionStripCount,
    double neck_half_w = kDefaultDiffusionNeckHalfWidth,
    double output_w = 0.0) {
    DiffusionFrame frame{};
    const double clamped_t = std::clamp(t, 0.0, 1.0);
    const size_t n = std::clamp(strip_count, kMinDiffusionStripCount, kMaxDiffusionStripCount);
    const double safe_win_w = std::max(0.0, win.w);
    const double safe_win_h = std::max(0.0, win.h);
    const double safe_pad_l = std::max(0.0, pad.left);
    const double safe_pad_t = std::max(0.0, pad.top);
    const double safe_pad_r = std::max(0.0, pad.right);
    const double safe_pad_b = std::max(0.0, pad.bottom);

    const double m = 1.0 - clamped_t;
    const double shape = diffusion_smoothstep(m / 0.45);
    const double slide = diffusion_smoothstep((m - 0.25) / 0.75);

    const double win_bottom_final = win.y + safe_win_h;
    const bool anchor_below = (logo_y > win.y + safe_win_h * 0.5);
    const double win_top = anchor_below
        ? diffusion_lerp(win.y, logo_y, slide)
        : diffusion_lerp(win.y, logo_y, shape);
    const double win_bottom = anchor_below
        ? diffusion_lerp(win_bottom_final, logo_y, shape)
        : diffusion_lerp(win_bottom_final, logo_y, slide);

    const double cur_h = win_bottom - win_top;
    const double sy = (safe_win_h > 0.0) ? std::max(0.0, cur_h / safe_win_h) : 0.0;

    const double padded_top = win_top - safe_pad_t * sy;
    const double padded_bottom = win_bottom + safe_pad_b * sy;
    const double snap_w = safe_win_w + safe_pad_l + safe_pad_r;
    const double snap_h = safe_win_h + safe_pad_t + safe_pad_b;

    frame.t = clamped_t;
    frame.shape = shape;
    frame.slide = slide;
    frame.win_top = win_top;
    frame.win_bottom = win_bottom;
    frame.padded_top = padded_top;
    frame.padded_bottom = padded_bottom;
    frame.snap_w = snap_w;
    frame.snap_h = snap_h;
    frame.strips.resize(n);

    if (snap_w <= 0.0 || snap_h <= 0.0 || padded_bottom <= padded_top) {
        return frame;
    }

    const double edge_final = anchor_below ? win.y : win_bottom_final;
    const double denom = anchor_below
        ? std::max(1.0, logo_y - win.y)
        : std::max(1.0, win_bottom_final - logo_y);
    const double total_dst_h = padded_bottom - padded_top;
    const double inv_n = 1.0 / static_cast<double>(n);
    const DiffusionEdgeExponents exps = compute_diffusion_edge_exponents(safe_win_w, output_w);

    for (size_t i = 0; i < n; ++i) {
        const double f0 = static_cast<double>(i) * inv_n;
        const double f1 = static_cast<double>(i + 1) * inv_n;
        const int32_t y0 = static_cast<int32_t>(std::lround(padded_top + total_dst_h * f0));
        const int32_t y1 = static_cast<int32_t>(std::lround(padded_top + total_dst_h * f1));
        const double src_y0 = snap_h * f0;
        const double src_y1 = snap_h * f1;

        DiffusionStrip strip{};
        strip.src_x = 0.0;
        strip.src_y = src_y0;
        strip.src_w = snap_w;
        strip.src_h = src_y1 - src_y0;

        if (y1 <= y0 || strip.src_h <= 0.0) {
            strip.enabled = false;
            strip.dst_x = static_cast<int32_t>(std::lround(logo_x - neck_half_w));
            strip.dst_y = y0;
            strip.dst_w = 0;
            strip.dst_h = 0;
            frame.strips[i] = strip;
            continue;
        }

        const double y_mid = 0.5 * (static_cast<double>(y0) + static_cast<double>(y1));
        const DiffusionRowEdges re = compute_diffusion_row_edges(
            win, pad, logo_x, neck_half_w, y_mid, edge_final, denom, shape, exps, anchor_below);

        const int32_t x0 = static_cast<int32_t>(std::lround(re.padded_left));
        const int32_t x1 = static_cast<int32_t>(std::lround(re.padded_right));

        strip.enabled = true;
        strip.dst_x = x0;
        strip.dst_y = y0;
        strip.dst_w = std::max<int32_t>(1, x1 - x0);
        strip.dst_h = y1 - y0;
        frame.strips[i] = strip;
        ++frame.visible_strip_count;
    }

    return frame;
}

} // namespace tinexus::comp

#endif // TINEXUS_COMP_DIFFUSION_GEOMETRY_HPP
