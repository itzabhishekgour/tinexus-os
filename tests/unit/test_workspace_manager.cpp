// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/workspace/workspace_manager.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>

extern "C" {
#define static
#include <wlr/types/wlr_scene.h>
#undef static
}

// Always-on check macro (unlike assert(), never compiled out under Release -DNDEBUG).
#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #expr "\n";   \
            std::abort();                                                               \
        }                                                                               \
    } while (false)

namespace {

using tinexus::comp::WorkspaceManager;

struct SceneFixture {
    struct wlr_scene* scene{nullptr};
    struct wlr_scene_tree* normal_tree{nullptr};
    struct wlr_scene_tree* ws1_tree{nullptr};
    struct wlr_scene_tree* ws2_tree{nullptr};
    int destroy_count{0};

    SceneFixture() {
        scene = wlr_scene_create();
        CHECK(scene != nullptr);
        normal_tree = wlr_scene_tree_create(&scene->tree);
        ws1_tree = wlr_scene_tree_create(normal_tree);
        ws2_tree = wlr_scene_tree_create(normal_tree);
        CHECK(normal_tree && ws1_tree && ws2_tree);

        auto& mgr = WorkspaceManager::instance();
        mgr.initialize_default_workspaces(3);
        mgr.set_viewport_width(1920);
        mgr.set_workspace_scene_tree(1, ws1_tree);
        mgr.set_workspace_scene_tree(2, ws2_tree);
        mgr.set_scene_tree_destroy_callback([this](struct wlr_scene_tree* tree) {
            if (tree) {
                ++destroy_count;
                wlr_scene_node_destroy(&tree->node);
            }
        });
    }

    ~SceneFixture() {
        WorkspaceManager::instance().set_scene_tree_destroy_callback({});
        if (scene) {
            wlr_scene_node_destroy(&scene->tree.node);
            scene = nullptr;
        }
    }
};

// Regression test for KI-061: exiting fullscreen from an inactive Space must
// reparent the window node out BEFORE destroying the Space tree.
void test_background_fullscreen_exit_preserves_window() {
    SceneFixture fx;
    auto& mgr = WorkspaceManager::instance();

    constexpr uint64_t kWinA = 0x1001;
    constexpr uint64_t kWinB = 0x1002;

    struct wlr_scene_tree* winA_tree = wlr_scene_tree_create(fx.ws1_tree);
    struct wlr_scene_tree* winB_tree = wlr_scene_tree_create(fx.ws2_tree);
    CHECK(winA_tree && winB_tree);

    struct wlr_scene_tree* fsA_tree = wlr_scene_tree_create(fx.normal_tree);
    const uint32_t fsA_id = mgr.promote_to_fullscreen_space(kWinA, 1, false, "WinA", fsA_tree);
    wlr_scene_node_reparent(&winA_tree->node, fsA_tree);

    struct wlr_scene_tree* fsB_tree = wlr_scene_tree_create(fx.normal_tree);
    const uint32_t fsB_id = mgr.promote_to_fullscreen_space(kWinB, 2, false, "WinB", fsB_tree);
    wlr_scene_node_reparent(&winB_tree->node, fsB_tree);

    // Space B is active; Space A is in the background.
    CHECK(mgr.active_workspace_id() == fsB_id);
    CHECK(mgr.find_fullscreen_space_for_window(kWinA) == fsA_id);

    // Exercise the exact shared helper called by toplevel_set_fullscreen / xwayland_set_fullscreen.
    const uint32_t restore_ws = mgr.exit_fullscreen_space(kWinA, winA_tree, 1, fx.normal_tree);
    CHECK(restore_ws == 1);
    CHECK(mgr.find_fullscreen_space_for_window(kWinA) == 0);
    CHECK(mgr.active_workspace_id() == fsB_id);
    CHECK(fx.destroy_count == 1);
    CHECK(winA_tree->node.parent == fx.ws1_tree);

    // Touching winA_tree coordinates and reparenting must remain safe (no UAF/SEGV).
    int lx = 0;
    int ly = 0;
    (void)wlr_scene_node_coords(&winA_tree->node, &lx, &ly);
    wlr_scene_node_reparent(&winA_tree->node, fx.ws2_tree);
    CHECK(winA_tree->node.parent == fx.ws2_tree);

    std::cout << "[PASS] test_background_fullscreen_exit_preserves_window\n";
}

// Verify any lingering children (dialogs, popups, other windows) in a destroyed
// fullscreen Space tree are rescued into a live workspace tree instead of destroyed.
void test_destroy_space_tree_rescues_remaining_children() {
    SceneFixture fx;
    auto& mgr = WorkspaceManager::instance();

    constexpr uint64_t kWinA = 0x2001;
    constexpr uint64_t kWinB = 0x2002;

    struct wlr_scene_tree* fsA_tree = wlr_scene_tree_create(fx.normal_tree);
    struct wlr_scene_tree* winA_tree = wlr_scene_tree_create(fx.ws1_tree);
    struct wlr_scene_tree* popup_tree = wlr_scene_tree_create(fx.ws1_tree);
    struct wlr_scene_tree* dialog_tree = wlr_scene_tree_create(fx.ws1_tree);
    CHECK(fsA_tree && winA_tree && popup_tree && dialog_tree);

    mgr.promote_to_fullscreen_space(kWinA, 1, false, "WinA", fsA_tree);
    wlr_scene_node_reparent(&winA_tree->node, fsA_tree);
    wlr_scene_node_reparent(&popup_tree->node, fsA_tree);
    wlr_scene_node_reparent(&dialog_tree->node, fsA_tree);

    struct wlr_scene_tree* fsB_tree = wlr_scene_tree_create(fx.normal_tree);
    struct wlr_scene_tree* winB_tree = wlr_scene_tree_create(fx.ws2_tree);
    mgr.promote_to_fullscreen_space(kWinB, 2, false, "WinB", fsB_tree);
    wlr_scene_node_reparent(&winB_tree->node, fsB_tree);

    // Demote A directly without manually moving popup_tree / dialog_tree first.
    const uint32_t restore_ws = mgr.demote_fullscreen_space(kWinA, false);
    CHECK(restore_ws == 1);
    CHECK(fx.destroy_count == 1);
    CHECK(winA_tree->node.parent == fx.ws1_tree);
    CHECK(popup_tree->node.parent == fx.ws1_tree);
    CHECK(dialog_tree->node.parent == fx.ws1_tree);

    int lx = 0;
    int ly = 0;
    (void)wlr_scene_node_coords(&popup_tree->node, &lx, &ly);
    (void)wlr_scene_node_coords(&dialog_tree->node, &lx, &ly);

    std::cout << "[PASS] test_destroy_space_tree_rescues_remaining_children\n";
}

// Verify an invalid fallback workspace id resolves cleanly to workspace 1.
void test_exit_fullscreen_invalid_fallback_uses_ws1() {
    SceneFixture fx;
    auto& mgr = WorkspaceManager::instance();

    constexpr uint64_t kWin = 0x3001;
    struct wlr_scene_tree* win_tree = wlr_scene_tree_create(fx.ws1_tree);
    CHECK(win_tree);

    const uint32_t restore_ws = mgr.exit_fullscreen_space(kWin, win_tree, 999, fx.normal_tree);
    CHECK(restore_ws == 1);
    CHECK(win_tree->node.parent == fx.ws1_tree);

    std::cout << "[PASS] test_exit_fullscreen_invalid_fallback_uses_ws1\n";
}

// Verify multi-output instant switch disables horizontal slide and prevents
// off-screen workspace trees from enabling or translating during switches/swipes.
void test_multi_output_instant_switch_prevents_slide_bleed() {
    SceneFixture fx;
    auto& mgr = WorkspaceManager::instance();

    // Ensure ws1 is active and ws2 is disabled at start.
    wlr_scene_node_set_enabled(&fx.ws1_tree->node, true);
    wlr_scene_node_set_enabled(&fx.ws2_tree->node, false);

    // Single-output mode slides smoothly.
    mgr.set_instant_switch(false);
    CHECK(mgr.switch_workspace(2));
    CHECK(mgr.has_active_animation());
    CHECK(fx.ws1_tree->node.enabled);
    CHECK(fx.ws2_tree->node.enabled);

    // Enabling instant switch mid-slide snaps immediately and hides off-screen tree.
    mgr.set_instant_switch(true);
    CHECK(!mgr.has_active_animation());
    CHECK(!fx.ws1_tree->node.enabled);
    CHECK(fx.ws2_tree->node.enabled);
    CHECK(fx.ws2_tree->node.x == 0);
    CHECK(mgr.active_workspace_id() == 2);

    // Direct switch in multi-output mode never animates or enables the old workspace.
    CHECK(mgr.switch_workspace(1));
    CHECK(!mgr.has_active_animation());
    CHECK(fx.ws1_tree->node.enabled);
    CHECK(!fx.ws2_tree->node.enabled);
    CHECK(fx.ws1_tree->node.x == 0);

    // Interactive 3-finger swipe must not reveal or shift ws2 until swipe ends.
    mgr.begin_gesture_swipe();
    mgr.update_gesture_swipe(-600.0, 100);
    CHECK(fx.ws1_tree->node.enabled);
    CHECK(!fx.ws2_tree->node.enabled);
    CHECK(fx.ws1_tree->node.x == 0);
    mgr.end_gesture_swipe(false);
    CHECK(!mgr.has_active_animation());
    CHECK(!fx.ws1_tree->node.enabled);
    CHECK(fx.ws2_tree->node.enabled);
    CHECK(fx.ws2_tree->node.x == 0);
    CHECK(mgr.active_workspace_id() == 2);

    std::cout << "[PASS] test_multi_output_instant_switch_prevents_slide_bleed\n";
}

} // namespace

int main() {
    test_background_fullscreen_exit_preserves_window();
    test_destroy_space_tree_rescues_remaining_children();
    test_exit_fullscreen_invalid_fallback_uses_ws1();
    test_multi_output_instant_switch_prevents_slide_bleed();
    return 0;
}
