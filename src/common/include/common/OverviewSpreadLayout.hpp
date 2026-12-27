// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// OverviewSpreadLayout.hpp — Non-Overlapping Spread Layout Math
// ============================================================================
// Pure deterministic layout shared by tinexus-shell (ShellBridge / QML) and
// unit tests to arrange 1 to 10+ windows inside a workspace preview stage with
// zero pairwise overlap, balanced centered rows, preserved aspect ratios, and
// vertical scroll support at high window counts.
// ============================================================================

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace tinexus::common::overview {

struct SpreadWindowInput {
    uint64_t id{0};
    double   width{800.0};
    double   height{600.0};
    double   x{0.0};
    double   y{0.0};
    bool     is_maximized{false};
    bool     is_minimized{false};
    bool     has_geometry{false};
    double   border_w{1.0};
};

struct SpreadSlot {
    uint64_t id{0};
    double   x{0.0};
    double   y{0.0};
    double   w{0.0};
    double   h{0.0};
    double   title_bar_h{26.0};
    double   border_w{1.0};
};

// Exact aspect-preserving card fit inside box, accounting for border_w (left/right/bottom)
// and title_bar_h (top) so content, hole mask, scrim cutout, and GPU preview match 1:1.
inline SpreadSlot fit_window_in_box(uint64_t id,
                                    double box_x,
                                    double box_y,
                                    double box_w,
                                    double box_h,
                                    double src_w,
                                    double src_h,
                                    double title_bar_h,
                                    double border_w) {
    const double eff_b = std::clamp(border_w, 0.0, 6.0);
    const double eff_title = std::min(std::max(14.0, title_bar_h), std::max(14.0, box_h * 0.25));
    const double sw = std::max(1.0, src_w);
    const double sh = std::max(1.0, src_h);
    const double max_cw = std::max(16.0, box_w - 2.0 * eff_b);
    const double max_ch = std::max(16.0, box_h - eff_title - eff_b);
    const double fit_scale = std::min(max_cw / sw, max_ch / sh);
    const double tile_w = std::clamp(sw * fit_scale + 2.0 * eff_b, std::min(box_w, 48.0), box_w);
    const double tile_h = std::clamp(sh * fit_scale + eff_title + eff_b, std::min(box_h, 40.0), box_h);
    const double sx = box_x + (box_w - tile_w) * 0.5;
    const double sy = box_y + (box_h - tile_h) * 0.5;
    return SpreadSlot{id, sx, sy, tile_w, tile_h, eff_title, eff_b};
}

struct SpreadLayoutResult {
    std::vector<SpreadSlot> items;
    double content_height{0.0};
    int    rows{0};
    int    max_cols{0};
    bool   needs_scroll{false};
};

inline std::vector<int> choose_balanced_row_counts(int n, double avail_w, double avail_h) {
    std::vector<int> rows;
    if (n <= 0) return rows;
    if (n == 1) {
        rows = {1};
        return rows;
    }
    if (n <= 3) {
        rows = {n};
        return rows;
    }
    if (n == 4) {
        rows = {2, 2};
        return rows;
    }
    if (n == 5) {
        rows = {3, 2};
        return rows;
    }
    if (n == 6) {
        rows = {3, 3};
        return rows;
    }
    if (n <= 9) {
        const int r = 3;
        int rem = n;
        for (int i = 0; i < r; ++i) {
            const int take = (rem + (r - i) - 1) / (r - i);
            rows.push_back(take);
            rem -= take;
        }
        return rows;
    }

    // 10+ windows: pick cols maximizing tile readability while respecting stage aspect ratio.
    const double aspect = (avail_h > 1.0) ? std::clamp(avail_w / avail_h, 0.8, 2.4) : 1.6;
    const int cols = std::max(3, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n) * aspect))));
    const int num_rows = (n + cols - 1) / cols;
    int rem = n;
    for (int i = 0; i < num_rows; ++i) {
        const int take = std::min(cols, rem);
        rows.push_back(take);
        rem -= take;
    }
    return rows;
}

inline SpreadLayoutResult compute_overview_spread_layout(
    double stage_w,
    double stage_h,
    const std::vector<SpreadWindowInput>& windows,
    double pad = 12.0,
    double gap = 12.0,
    double title_bar_h = 20.0,
    double min_tile_w = 110.0,
    double min_tile_h = 74.0) {
    SpreadLayoutResult result;
    const int n = static_cast<int>(windows.size());
    if (n == 0 || stage_w <= 2.0 || stage_h <= 2.0) {
        result.content_height = std::max(0.0, stage_h);
        return result;
    }

    const double eff_pad = std::clamp(pad, 0.0, std::min(stage_w, stage_h) * 0.12);
    const double eff_gap = std::clamp(gap, 2.0, 24.0);
    const double avail_w = std::max(40.0, stage_w - 2.0 * eff_pad);
    const double avail_h = std::max(40.0, stage_h - 2.0 * eff_pad);

    std::vector<int> row_counts = choose_balanced_row_counts(n, avail_w, avail_h);
    const int num_rows = static_cast<int>(row_counts.size());
    int max_cols = 1;
    for (int c : row_counts) max_cols = std::max(max_cols, c);

    // Compute cell dimensions; allow vertical scroll if high count squeezes below minimum height.
    const double cell_w = std::max(40.0, (avail_w - eff_gap * (max_cols - 1)) / max_cols);
    double cell_h = (avail_h - eff_gap * (num_rows - 1)) / num_rows;
    bool needs_scroll = false;
    if (n >= 10 && (cell_h < min_tile_h || cell_w < min_tile_w)) {
        // Keep tiles readable and enable smooth scrolling inside the workspace card.
        const int scroll_cols = std::max(1, static_cast<int>(std::floor((avail_w + eff_gap) / (min_tile_w + eff_gap))));
        if (scroll_cols >= 2 && scroll_cols < max_cols) {
            row_counts.clear();
            const int sr = (n + scroll_cols - 1) / scroll_cols;
            int rem = n;
            for (int i = 0; i < sr; ++i) {
                const int take = std::min(scroll_cols, rem);
                row_counts.push_back(take);
                rem -= take;
            }
            max_cols = scroll_cols;
        }
        cell_h = std::max(cell_h, min_tile_h);
        needs_scroll = true;
    }

    const int final_rows = static_cast<int>(row_counts.size());
    const double final_cell_w = std::max(40.0, (avail_w - eff_gap * (max_cols - 1)) / max_cols);
    // Cap single window to 86% of the stage for pleasant visual breathing room.
    const double single_cap = (n == 1) ? 0.86 : 1.0;

    const double total_grid_h = final_rows * cell_h + (final_rows - 1) * eff_gap;
    double y_cursor = (total_grid_h < avail_h)
        ? (eff_pad + (avail_h - total_grid_h) * 0.5)
        : eff_pad;

    result.items.reserve(static_cast<size_t>(n));
    size_t idx = 0;
    for (int r = 0; r < final_rows; ++r) {
        const int cols_in_row = row_counts[static_cast<size_t>(r)];
        const double row_w = cols_in_row * final_cell_w + (cols_in_row - 1) * eff_gap;
        double x_cursor = eff_pad + (avail_w - row_w) * 0.5;

        for (int c = 0; c < cols_in_row && idx < windows.size(); ++c, ++idx) {
            const auto& win = windows[idx];
            const double max_w = final_cell_w * single_cap;
            const double max_h = cell_h * single_cap;
            const double bx = x_cursor + (final_cell_w - max_w) * 0.5;
            const double by = y_cursor + (cell_h - max_h) * 0.5;
            result.items.push_back(fit_window_in_box(
                win.id, bx, by, max_w, max_h,
                win.width, win.height, title_bar_h, win.border_w));
            x_cursor += final_cell_w + eff_gap;
        }
        y_cursor += cell_h + eff_gap;
    }

    result.rows = final_rows;
    result.max_cols = max_cols;
    result.content_height = std::max(stage_h, total_grid_h + 2.0 * eff_pad);
    result.needs_scroll = needs_scroll || (result.content_height > stage_h + 0.5);
    return result;
}

// Geometry-aware Overview layout:
// - Single maximized window fills the desktop card (preserving exact aspect ratio).
// - Non-overlapping tiled windows preserve their real proportional rects (e.g. halves).
// - Overlapping floating windows or 10+ windows spread via compute_overview_spread_layout.
inline SpreadLayoutResult compute_overview_workspace_layout(
    double stage_w,
    double stage_h,
    double out_w,
    double out_h,
    double usable_top,
    const std::vector<SpreadWindowInput>& windows,
    double pad = 12.0,
    double gap = 12.0,
    double title_bar_h = 26.0,
    double min_tile_w = 110.0,
    double min_tile_h = 74.0,
    double border_w = 2.0) {
    const int n = static_cast<int>(windows.size());
    if (n == 0 || stage_w <= 2.0 || stage_h <= 2.0 || out_w <= 2.0 || out_h <= 2.0) {
        return compute_overview_spread_layout(stage_w, stage_h, windows, pad, gap, title_bar_h, min_tile_w, min_tile_h);
    }

    const double eff_usable_y = std::clamp(usable_top, 0.0, out_h * 0.25);
    const double usable_w = std::max(1.0, out_w);
    const double usable_h = std::max(1.0, out_h - eff_usable_y);

    // Case 1: Single maximized window -> fill desktop card as far as aspect ratio allows,
    // solving exact preview content rect inside border_w and title_bar_h so zero side/top strips appear.
    if (n == 1 && windows[0].is_maximized) {
        SpreadLayoutResult result;
        const double eff_pad = std::clamp(pad * 0.35, 0.0, std::min(stage_w, stage_h) * 0.04);
        const double avail_w = std::max(40.0, stage_w - 2.0 * eff_pad);
        const double avail_h = std::max(40.0, stage_h - 2.0 * eff_pad);
        const double eff_b = (windows[0].border_w > 0.0) ? windows[0].border_w : border_w;
        result.items.push_back(fit_window_in_box(
            windows[0].id, eff_pad, eff_pad, avail_w, avail_h,
            windows[0].width, windows[0].height, title_bar_h, eff_b));
        result.rows = 1;
        result.max_cols = 1;
        result.content_height = stage_h;
        result.needs_scroll = false;
        return result;
    }

    // Case 2: 2..9 non-overlapping tiled windows with real geometry -> preserve real rects!
    bool all_have_geom = (n >= 2 && n <= 9);
    for (const auto& w : windows) {
        if (!w.has_geometry || w.is_minimized) {
            all_have_geom = false;
            break;
        }
    }
    if (all_have_geom) {
        bool overlaps = false;
        for (int i = 0; i < n && !overlaps; ++i) {
            const auto& a = windows[static_cast<size_t>(i)];
            const double ax0 = a.x, ay0 = a.y, ax1 = a.x + a.width, ay1 = a.y + a.height;
            for (int j = i + 1; j < n; ++j) {
                const auto& b = windows[static_cast<size_t>(j)];
                const double ix0 = std::max(ax0, b.x);
                const double iy0 = std::max(ay0, b.y);
                const double ix1 = std::min(ax1, b.x + b.width);
                const double iy1 = std::min(ay1, b.y + b.height);
                // Allow <= 6px border touch tolerance
                if ((ix1 - ix0) > 6.0 && (iy1 - iy0) > 6.0) {
                    overlaps = true;
                    break;
                }
            }
        }
        if (!overlaps) {
            SpreadLayoutResult result;
            const double eff_pad = std::clamp(pad * 0.5, 0.0, std::min(stage_w, stage_h) * 0.05);
            const double avail_w = std::max(40.0, stage_w - 2.0 * eff_pad);
            const double avail_h = std::max(40.0, stage_h - 2.0 * eff_pad);
            result.items.reserve(static_cast<size_t>(n));
            for (const auto& w : windows) {
                const double nx = std::clamp(w.x / usable_w, 0.0, 0.98);
                const double ny = std::clamp((w.y - eff_usable_y) / usable_h, 0.0, 0.98);
                const double nw = std::clamp(w.width / usable_w, 0.08, 1.0 - nx);
                const double nh = std::clamp(w.height / usable_h, 0.08, 1.0 - ny);
                const double rx = eff_pad + nx * avail_w;
                const double ry = eff_pad + ny * avail_h;
                const double rw = std::max(48.0, nw * avail_w);
                const double rh = std::max(40.0, nh * avail_h);
                result.items.push_back(fit_window_in_box(
                    w.id, rx, ry, rw, rh,
                    w.width, w.height, title_bar_h, w.border_w));
            }
            result.rows = 1;
            result.max_cols = n;
            result.content_height = stage_h;
            result.needs_scroll = false;
            return result;
        }
    }

    // Case 3: Overlapping floating windows or 10+ windows -> spread cleanly
    return compute_overview_spread_layout(stage_w, stage_h, windows, pad, gap, title_bar_h, min_tile_w, min_tile_h);
}

} // namespace tinexus::common::overview
