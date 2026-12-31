// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace tinexus::comp {

enum class VerticalSwipeAction : uint8_t {
    None = 0,
    ShowDesktop,
    RestoreDesktop,
    OpenAppGrid,
    CloseAppGrid,
};

struct GestureSwipeConfig {
    double axis_lock_min_delta{10.0};
    double vertical_ratio{1.1};
    double update_trigger_dy{18.0};
    double end_trigger_dy{20.0};
    double appgrid_card_end_dx{24.0};
};

inline VerticalSwipeAction decide_vertical_swipe(uint32_t fingers,
                                                 double accum_dy,
                                                 bool is_end,
                                                 bool app_grid_open,
                                                 bool alttab_open,
                                                 bool is_locked,
                                                 const GestureSwipeConfig& cfg = {}) noexcept {
    if (is_locked || alttab_open) {
        return VerticalSwipeAction::None;
    }

    const double threshold = is_end ? cfg.end_trigger_dy : cfg.update_trigger_dy;

    if (fingers == 3) {
        // Ignore 3-finger vertical swipes while App Grid is open.
        if (app_grid_open) {
            return VerticalSwipeAction::None;
        }
        if (accum_dy >= threshold) {
            return VerticalSwipeAction::ShowDesktop;
        }
        if (accum_dy <= -threshold) {
            return VerticalSwipeAction::RestoreDesktop;
        }
        return VerticalSwipeAction::None;
    }

    if (fingers == 4) {
        if (accum_dy <= -threshold && !app_grid_open) {
            return VerticalSwipeAction::OpenAppGrid;
        }
        if (accum_dy >= threshold && app_grid_open) {
            return VerticalSwipeAction::CloseAppGrid;
        }
        return VerticalSwipeAction::None;
    }

    return VerticalSwipeAction::None;
}

struct ShowDesktopEntry {
    uint64_t window_id{0};
    bool was_fullscreen{false};
};

struct ShowDesktopRestorePlan {
    // Ordered bottom-to-top so stacking order matches what existed before 3-finger down.
    std::vector<ShowDesktopEntry> entries;
    uint64_t preferred_focus_id{0};
};

// Stores ONLY stable monotonic window IDs (never raw pointers) per workspace.
class ShowDesktopSnapshot {
public:
    // Merges newly minimized windows into the workspace snapshot instead of replacing it.
    // Input `bottom_to_top` must already be ordered from lowest Z to highest Z.
    void add_minimized(uint32_t workspace_id,
                       const std::vector<ShowDesktopEntry>& bottom_to_top,
                       uint64_t focused_window_id) {
        if (bottom_to_top.empty()) {
            return;
        }
        WorkspaceState& ws = m_by_workspace[workspace_id];
        for (const auto& entry : bottom_to_top) {
            if (entry.window_id == 0) continue;
            auto it = std::find_if(ws.entries.begin(), ws.entries.end(),
                                   [&](const ShowDesktopEntry& e) { return e.window_id == entry.window_id; });
            if (it == ws.entries.end()) {
                ws.entries.push_back(entry);
            } else if (entry.was_fullscreen) {
                it->was_fullscreen = true;
            }
        }
        if (focused_window_id != 0) {
            const bool in_snapshot = std::any_of(
                ws.entries.begin(), ws.entries.end(),
                [&](const ShowDesktopEntry& e) { return e.window_id == focused_window_id; });
            if (in_snapshot) {
                ws.preferred_focus_id = focused_window_id;
            }
        }
    }

    // Removes a window ID from all workspace snapshots (called on manual restore or close/destroy).
    void remove_window(uint64_t window_id) {
        if (window_id == 0) return;
        for (auto it = m_by_workspace.begin(); it != m_by_workspace.end(); ) {
            WorkspaceState& ws = it->second;
            std::erase_if(ws.entries, [&](const ShowDesktopEntry& e) { return e.window_id == window_id; });
            if (ws.preferred_focus_id == window_id) {
                ws.preferred_focus_id = 0;
            }
            if (ws.entries.empty()) {
                it = m_by_workspace.erase(it);
            } else {
                ++it;
            }
        }
    }

    bool contains(uint32_t workspace_id, uint64_t window_id) const noexcept {
        const auto it = m_by_workspace.find(workspace_id);
        if (it == m_by_workspace.end()) return false;
        return std::any_of(it->second.entries.begin(), it->second.entries.end(),
                           [&](const ShowDesktopEntry& e) { return e.window_id == window_id; });
    }

    bool has_snapshot(uint32_t workspace_id) const noexcept {
        const auto it = m_by_workspace.find(workspace_id);
        return it != m_by_workspace.end() && !it->second.entries.empty();
    }

    size_t size(uint32_t workspace_id) const noexcept {
        const auto it = m_by_workspace.find(workspace_id);
        return (it == m_by_workspace.end()) ? 0u : it->second.entries.size();
    }

    // Pops and returns the workspace's snapshot in bottom-to-top restore order.
    ShowDesktopRestorePlan take_restore_plan(uint32_t workspace_id) {
        ShowDesktopRestorePlan plan;
        auto it = m_by_workspace.find(workspace_id);
        if (it == m_by_workspace.end()) {
            return plan;
        }
        plan.entries = std::move(it->second.entries);
        plan.preferred_focus_id = it->second.preferred_focus_id;
        m_by_workspace.erase(it);
        return plan;
    }

    void clear() noexcept {
        m_by_workspace.clear();
    }

private:
    struct WorkspaceState {
        std::vector<ShowDesktopEntry> entries;
        uint64_t preferred_focus_id{0};
    };
    std::unordered_map<uint32_t, WorkspaceState> m_by_workspace;
};

} // namespace tinexus::comp
