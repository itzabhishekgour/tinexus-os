// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <iostream>
#include <vector>

#include "comp/window/resize_hit_test.hpp"

using tinexus::comp::ResizeHitCandidate;
using tinexus::comp::detect_resize_edges_front_to_back;
namespace edge = tinexus::comp::resize_edge;

static int g_passed = 0;

static void check(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        std::abort();
    }
    ++g_passed;
    std::cout << "[PASS] " << name << "\n";
}

int main() {
    int win_foot = 1, win_firefox = 2, win_xw = 3, win_a = 4, win_b = 5;

    // 1. Maximized window on top of floating foot must occlude foot's edge
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_firefox, 0, 28, 1366, 740, false, false}, // maximized occluder (front)
            {&win_foot, 100, 100, 802, 630, true, true},    // floating behind
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 100.0, 300.0, &win_firefox, false, hit);
        check(e == edge::None && hit == nullptr, "maximized window occludes floating edge (with owner)");

        hit = nullptr;
        e = detect_resize_edges_front_to_back(order, 100.0, 300.0, nullptr, false, hit);
        check(e == edge::None && hit == nullptr, "maximized window occludes floating edge (box-only)");
    }

    // 2. Fullscreen window on top of floating foot must occlude foot's edge
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_firefox, 0, 0, 1366, 768, false, false}, // fullscreen occluder (front)
            {&win_foot, 100, 100, 802, 630, true, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 100.0, 300.0, &win_firefox, false, hit);
        check(e == edge::None && hit == nullptr, "fullscreen window occludes floating edge");
    }

    // 3. Raised inactive XWayland window above native foot must occlude foot's edge
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_xw, 50, 50, 1000, 700, false, true},   // XWayland raised on top
            {&win_foot, 100, 100, 802, 630, true, true}, // native behind
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 100.0, 300.0, &win_xw, false, hit);
        check(e == edge::None && hit == nullptr, "raised XWayland occludes native edge");
    }

    // 4. Two inactive native windows: front-to-back order decides (never insertion order)
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_a, 50, 50, 1000, 700, false, true},  // front
            {&win_b, 100, 100, 802, 630, true, true},  // back
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 100.0, 300.0, &win_a, false, hit);
        check(e == edge::None && hit == nullptr, "front window occludes back window edge");

        // Unoccluded edge of front window still resizes cleanly
        hit = nullptr;
        e = detect_resize_edges_front_to_back(order, 50.0, 300.0, &win_a, false, hit);
        check(e == edge::Left && hit == &win_a, "front window left edge resizes");
    }

    // 5. Outer 4px resize gutter over empty desktop works when unoccluded
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_foot, 100, 100, 802, 630, true, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 97.0, 300.0, nullptr, false, hit);
        check(e == edge::Left && hit == &win_foot, "unoccluded outer gutter over desktop resizes");
    }

    // 6. Outer 4px gutter covered by another window buffer must NOT steal resize
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_foot, 100, 100, 802, 630, true, true},
            {&win_firefox, 0, 28, 1366, 740, false, false},
        };
        void* hit = nullptr;
        // Even if scene-box list were stale, topmost_hit_owner blocks stealing!
        uint32_t e = detect_resize_edges_front_to_back(order, 97.0, 300.0, &win_firefox, false, hit);
        check(e == edge::None && hit == nullptr, "topmost_hit_owner blocks outer gutter steal");
    }

    // 7. Popup / overlay / top layer-shell surface blocks resize edge beneath it
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_foot, 100, 100, 802, 630, true, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 100.0, 300.0, nullptr, true, hit);
        check(e == edge::None && hit == nullptr, "popup/overlay surface blocks underlying resize");
    }

    // 8. Corner resize on unoccluded bottom-right corner
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_foot, 100, 100, 802, 630, true, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 902.0, 730.0, &win_foot, false, hit);
        check(e == (edge::Bottom | edge::Right) && hit == &win_foot, "bottom-right corner resizes");
    }

    // 9. SSD window-controls strip (x in 8..76, y in 2..28) must NOT trigger resize
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_foot, 100, 100, 802, 630, true, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 120.0, 104.0, &win_foot, false, hit);
        check(e == edge::None && hit == nullptr, "SSD window controls strip excluded from top resize");
    }

    // 10. CSD window without SSD: top-left inside 8..76, 2..28 still gets top resize edge
    {
        std::vector<ResizeHitCandidate> order = {
            {&win_firefox, 100, 100, 800, 600, false, true},
        };
        void* hit = nullptr;
        uint32_t e = detect_resize_edges_front_to_back(order, 120.0, 102.0, &win_firefox, false, hit);
        check(e == edge::Top && hit == &win_firefox, "CSD window top edge not excluded by SSD control strip");
    }

    std::cout << "All " << g_passed << " resize_hit_test checks passed.\n";
    return 0;
}
