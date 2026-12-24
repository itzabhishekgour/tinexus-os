// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdlib>
#include <iostream>
#include <vector>

#include "comp/window/alttab_snapshot.hpp"

using tinexus::comp::remove_from_alttab_snapshot;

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
    int a = 1, b = 2, c = 3, d = 4;

    // 1. Closing a non-selected window BEFORE active index keeps the same window selected
    {
        std::vector<int*> snap = {&a, &b, &c};
        size_t idx = 1; // &b
        bool changed = remove_from_alttab_snapshot(snap, idx, &a);
        check(changed && snap.size() == 2 && idx == 0 && snap[idx] == &b,
              "close non-selected before active keeps selection on same window");
    }

    // 2. Closing a non-selected window AFTER active index keeps the same window selected
    {
        std::vector<int*> snap = {&a, &b, &c};
        size_t idx = 1; // &b
        bool changed = remove_from_alttab_snapshot(snap, idx, &c);
        check(changed && snap.size() == 2 && idx == 1 && snap[idx] == &b,
              "close non-selected after active keeps selection on same window");
    }

    // 3. Closing the selected middle window advances validly to next window
    {
        std::vector<int*> snap = {&a, &b, &c};
        size_t idx = 1; // &b
        bool changed = remove_from_alttab_snapshot(snap, idx, &b);
        check(changed && snap.size() == 2 && idx == 1 && snap[idx] == &c,
              "close selected middle window keeps valid index");
    }

    // 4. Closing the selected tail window clamps index to new tail
    {
        std::vector<int*> snap = {&a, &b, &c};
        size_t idx = 2; // &c
        bool changed = remove_from_alttab_snapshot(snap, idx, &c);
        check(changed && snap.size() == 2 && idx == 1 && snap[idx] == &b,
              "close selected tail window clamps index to new last");
    }

    // 5. Closing the last remaining window empties snapshot and resets index to 0
    {
        std::vector<int*> snap = {&a};
        size_t idx = 0;
        bool changed = remove_from_alttab_snapshot(snap, idx, &a);
        check(changed && snap.empty() && idx == 0,
              "close last remaining window empties snapshot and resets index");
    }

    // 6. Closing a window NOT in snapshot returns false and leaves state untouched
    {
        std::vector<int*> snap = {&a, &b};
        size_t idx = 1;
        bool changed = remove_from_alttab_snapshot(snap, idx, &d);
        check(!changed && snap.size() == 2 && idx == 1 && snap[idx] == &b,
              "close window outside snapshot returns false without mutation");
    }

    // 7. Closing from an already-empty snapshot is a no-op
    {
        std::vector<int*> snap;
        size_t idx = 0;
        bool changed = remove_from_alttab_snapshot(snap, idx, &a);
        check(!changed && snap.empty() && idx == 0,
              "close on empty snapshot is a no-op");
    }

    std::cout << "All " << g_passed << " alttab_snapshot checks passed.\n";
    return 0;
}
