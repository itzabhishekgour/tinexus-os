// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/OverviewSpreadLayout.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

static bool overlaps(const tinexus::common::overview::SpreadSlot& a,
                     const tinexus::common::overview::SpreadSlot& b) {
    const double eps = 0.01;
    return (a.x < b.x + b.w - eps) && (a.x + a.w > b.x + eps) &&
           (a.y < b.y + b.h - eps) && (a.y + a.h > b.y + eps);
}

int main() {
    using namespace tinexus::common::overview;

    const double stage_w = 1100.0;
    const double stage_h = 680.0;
    for (int n : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 16, 20}) {
        std::vector<SpreadWindowInput> wins;
        for (int i = 0; i < n; ++i) {
            const double w = (i % 3 == 0) ? 1920.0 : ((i % 3 == 1) ? 900.0 : 1280.0);
            const double h = (i % 3 == 0) ? 1080.0 : ((i % 3 == 1) ? 1000.0 : 720.0);
            wins.push_back({static_cast<uint64_t>(i + 1), w, h});
        }
        const auto res = compute_overview_spread_layout(stage_w, stage_h, wins);
        CHECK(static_cast<int>(res.items.size()) == n);
        CHECK(res.content_height >= stage_h - 0.5);

        for (int i = 0; i < n; ++i) {
            const auto& s = res.items[static_cast<size_t>(i)];
            CHECK(s.id == static_cast<uint64_t>(i + 1));
            CHECK(s.w > 0.0 && s.h > 0.0);
            CHECK(s.x >= -0.01 && s.y >= -0.01);
            CHECK(s.x + s.w <= stage_w + 0.01);
            CHECK(s.y + s.h <= res.content_height + 0.01);
            for (int j = i + 1; j < n; ++j) {
                CHECK(!overlaps(s, res.items[static_cast<size_t>(j)]));
            }
        }
    }

    // Small stage stress test with 12 windows must enable scroll and stay non-overlapping.
    std::vector<SpreadWindowInput> many;
    for (int i = 0; i < 12; ++i) many.push_back({static_cast<uint64_t>(100 + i), 1280, 720});
    const auto small_res = compute_overview_spread_layout(520.0, 320.0, many);
    CHECK(small_res.needs_scroll);
    for (size_t i = 0; i < small_res.items.size(); ++i) {
        for (size_t j = i + 1; j < small_res.items.size(); ++j) {
            CHECK(!overlaps(small_res.items[i], small_res.items[j]));
        }
    }

    std::printf("PASS: test_overview_spread_layout\n");
    return 0;
}
