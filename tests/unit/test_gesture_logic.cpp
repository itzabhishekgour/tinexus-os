// SPDX-License-Identifier: GPL-2.0-or-later
#include <comp/GestureLogic.hpp>

#include <cassert>
#include <cstdio>
#include <vector>

using tinexus::comp::GestureSwipeConfig;
using tinexus::comp::ShowDesktopEntry;
using tinexus::comp::ShowDesktopSnapshot;
using tinexus::comp::VerticalSwipeAction;
using tinexus::comp::decide_vertical_swipe;

static void test_vertical_swipe_routing() {
    const GestureSwipeConfig cfg;

    // Below threshold -> None
    assert(decide_vertical_swipe(3, 5.0, false, false, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(3, -5.0, false, false, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, -5.0, false, false, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, 5.0, true, true, false, false, cfg) == VerticalSwipeAction::None);

    // 3-finger vertical: show/restore desktop when unlocked and no overlays
    assert(decide_vertical_swipe(3, 22.0, false, false, false, false, cfg) == VerticalSwipeAction::ShowDesktop);
    assert(decide_vertical_swipe(3, -22.0, false, false, false, false, cfg) == VerticalSwipeAction::RestoreDesktop);
    assert(decide_vertical_swipe(3, 20.0, true, false, false, false, cfg) == VerticalSwipeAction::ShowDesktop);
    assert(decide_vertical_swipe(3, -20.0, true, false, false, false, cfg) == VerticalSwipeAction::RestoreDesktop);

    // 3-finger vertical ignored while App Grid, Alt+Tab, or Lock is active
    assert(decide_vertical_swipe(3, 30.0, false, true, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(3, -30.0, false, true, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(3, 30.0, false, false, true, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(3, -30.0, false, false, false, true, cfg) == VerticalSwipeAction::None);

    // 4-finger vertical: open/close App Grid
    assert(decide_vertical_swipe(4, -22.0, false, false, false, false, cfg) == VerticalSwipeAction::OpenAppGrid);
    assert(decide_vertical_swipe(4, -22.0, false, true, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, 22.0, false, true, false, false, cfg) == VerticalSwipeAction::CloseAppGrid);
    assert(decide_vertical_swipe(4, 22.0, false, false, false, false, cfg) == VerticalSwipeAction::None);

    // 4-finger vertical blocked while locked or Alt+Tab open
    assert(decide_vertical_swipe(4, -30.0, false, false, true, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, -30.0, false, false, false, true, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, 30.0, false, true, true, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(4, 30.0, false, true, false, true, cfg) == VerticalSwipeAction::None);

    // Other finger counts -> None
    assert(decide_vertical_swipe(2, 40.0, false, false, false, false, cfg) == VerticalSwipeAction::None);
    assert(decide_vertical_swipe(5, -40.0, false, false, false, false, cfg) == VerticalSwipeAction::None);
}

static void test_show_desktop_snapshot() {
    ShowDesktopSnapshot snap;

    // 3-up with no snapshot is a no-op
    assert(!snap.has_snapshot(1));
    auto empty_plan = snap.take_restore_plan(1);
    assert(empty_plan.entries.empty());
    assert(empty_plan.preferred_focus_id == 0);

    // Initial 3-down on workspace 1 (bottom-to-top: 10, 20[fullscreen])
    snap.add_minimized(1, {{10, false}, {20, true}}, 20);
    assert(snap.has_snapshot(1));
    assert(!snap.has_snapshot(2));
    assert(snap.size(1) == 2);
    assert(snap.contains(1, 10));
    assert(snap.contains(1, 20));

    // Separate workspace keeps its own independent snapshot
    snap.add_minimized(2, {{99, false}}, 99);
    assert(snap.size(2) == 1);

    // Second 3-down merges new window 30 instead of replacing {10, 20}
    snap.add_minimized(1, {{20, false}, {30, false}}, 30);
    assert(snap.size(1) == 3);

    // Manual restore / close removes entry from snapshot
    snap.remove_window(10);
    assert(!snap.contains(1, 10));
    assert(snap.size(1) == 2);

    // Restore workspace 1 returns {20(was_fullscreen=true preserved!), 30} in order
    auto plan1 = snap.take_restore_plan(1);
    assert(!snap.has_snapshot(1));
    assert(plan1.entries.size() == 2);
    assert(plan1.entries[0].window_id == 20);
    assert(plan1.entries[0].was_fullscreen == true);
    assert(plan1.entries[1].window_id == 30);
    assert(plan1.entries[1].was_fullscreen == false);
    assert(plan1.preferred_focus_id == 30);

    // Workspace 2 snapshot was untouched
    assert(snap.has_snapshot(2));
    assert(snap.contains(2, 99));

    // Removing last window clears workspace snapshot cleanly
    snap.remove_window(99);
    assert(!snap.has_snapshot(2));

    // Removing preferred focus id clears preferred_focus_id
    snap.add_minimized(3, {{50, false}, {60, false}}, 60);
    snap.remove_window(60);
    auto plan3 = snap.take_restore_plan(3);
    assert(plan3.entries.size() == 1);
    assert(plan3.entries[0].window_id == 50);
    assert(plan3.preferred_focus_id == 0);
}

int main() {
    test_vertical_swipe_routing();
    test_show_desktop_snapshot();
    std::printf("PASS: unit_test_gesture_logic\n");
    return 0;
}
