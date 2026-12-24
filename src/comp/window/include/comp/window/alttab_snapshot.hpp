// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace tinexus::comp {

// Removes `target` from an active Alt+Tab snapshot while keeping `active_index` valid
// and preserving the selected window whenever a non-selected window is closed.
// Returns true if `target` was present in `snapshot`.
template <typename Ptr>
inline bool remove_from_alttab_snapshot(std::vector<Ptr>& snapshot,
                                        size_t& active_index,
                                        Ptr target) noexcept {
    auto it = std::find(snapshot.begin(), snapshot.end(), target);
    if (it == snapshot.end()) {
        return false;
    }
    const size_t removed_idx = static_cast<size_t>(std::distance(snapshot.begin(), it));
    snapshot.erase(it);
    if (snapshot.empty()) {
        active_index = 0;
    } else if (removed_idx < active_index) {
        --active_index;
    } else if (active_index >= snapshot.size()) {
        active_index = snapshot.size() - 1;
    }
    return true;
}

} // namespace tinexus::comp
