// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <vector>

namespace tinexus::comp {

// Edge bitmask matching wlr_edges values (WL/WLR_EDGE_*)
namespace resize_edge {
inline constexpr uint32_t None   = 0u;
inline constexpr uint32_t Top    = 1u << 0;
inline constexpr uint32_t Bottom = 1u << 1;
inline constexpr uint32_t Left   = 1u << 2;
inline constexpr uint32_t Right  = 1u << 3;
} // namespace resize_edge

struct ResizeHitCandidate {
    void*   wrapper{nullptr};
    int32_t x{0};
    int32_t y{0};
    int32_t w{0};
    int32_t h{0};
    bool    has_ssd{false};
    // False for maximized/fullscreen windows: they MUST still occlude windows behind them,
    // even though their own edges are not interactive resize borders.
    bool    resizable{true};
};

// Evaluates resize-edge hit-testing in strict front-to-back scene order.
// - `front_to_back`: visible windows on the active workspace (including maximized/fullscreen
//   as occluders with resizable=false), ordered topmost-first directly from the scene graph.
// - `topmost_hit_owner`: window wrapper owning the node returned by wlr_scene_node_at(),
//   or nullptr if the pointer is over empty desktop / background / bottom layer.
// - `topmost_is_occluding_non_window`: true when the topmost node belongs to a popup or
//   top/overlay layer-shell surface that sits above normal windows.
inline uint32_t detect_resize_edges_front_to_back(
    const std::vector<ResizeHitCandidate>& front_to_back,
    double cx,
    double cy,
    const void* topmost_hit_owner,
    bool topmost_is_occluding_non_window,
    void*& out_wrapper) noexcept {
    out_wrapper = nullptr;

    if (topmost_is_occluding_non_window) {
        return resize_edge::None;
    }

    auto hit_box_edges = [cx, cy](const ResizeHitCandidate& c) -> uint32_t {
        if (c.w <= 0 || c.h <= 0) return resize_edge::None;
        const double outer_margin = c.has_ssd ? 4.0 : 2.0;
        const double lx = cx - static_cast<double>(c.x);
        const double ly = cy - static_cast<double>(c.y);
        if (lx < -outer_margin || lx >= static_cast<double>(c.w) + outer_margin ||
            ly < -outer_margin || ly >= static_cast<double>(c.h) + outer_margin) {
            return resize_edge::None;
        }
        // Do not hijack SSD window controls or header action strip
        if (c.has_ssd && ly >= 2.0 && ly <= 28.0 && lx >= 8.0 && lx <= 76.0) {
            return resize_edge::None;
        }
        const double inner_top  = c.has_ssd ? 6.0 : 5.0;
        const double inner_side = 6.0;
        const bool near_top    = (ly >= -outer_margin && ly <= inner_top);
        const bool near_bottom = (ly >= static_cast<double>(c.h) - inner_side &&
                                  ly <= static_cast<double>(c.h) + outer_margin);
        const bool near_left   = (lx >= -outer_margin && lx <= inner_side);
        const bool near_right  = (lx >= static_cast<double>(c.w) - inner_side &&
                                  lx <= static_cast<double>(c.w) + outer_margin);

        uint32_t edges = resize_edge::None;
        if (near_top)    edges |= resize_edge::Top;
        if (near_bottom) edges |= resize_edge::Bottom;
        if (near_left)   edges |= resize_edge::Left;
        if (near_right)  edges |= resize_edge::Right;
        return edges;
    };

    auto is_point_inside_box = [cx, cy](const ResizeHitCandidate& c) -> bool {
        return c.w > 0 && c.h > 0 &&
               cx >= static_cast<double>(c.x) && cx < static_cast<double>(c.x + c.w) &&
               cy >= static_cast<double>(c.y) && cy < static_cast<double>(c.y + c.h);
    };

    for (const auto& c : front_to_back) {
        if (!c.wrapper) continue;

        if (c.resizable) {
            const uint32_t edges = hit_box_edges(c);
            if (edges != resize_edge::None) {
                // If scene-graph hit-testing resolved a DIFFERENT window buffer at (cx, cy)
                // (e.g. a CSD surface extending past its geometry or an overlapping window above),
                // never steal hover/click/resize for an occluded window behind it.
                if (topmost_hit_owner != nullptr && topmost_hit_owner != c.wrapper) {
                    return resize_edge::None;
                }
                out_wrapper = c.wrapper;
                return edges;
            }
        }

        if (is_point_inside_box(c)) {
            return resize_edge::None;
        }
    }

    return resize_edge::None;
}

} // namespace tinexus::comp
