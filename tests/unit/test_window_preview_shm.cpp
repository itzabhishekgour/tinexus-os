// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/WindowPreviewShm.hpp>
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

int main() {
    using namespace tinexus::common::shm;
    const std::string name = make_window_preview_shm_name(::getpid());

    WindowPreviewShmWriter writer;
    CHECK(writer.init(name));

    WindowPreviewShmReader reader;
    CHECK(reader.open(name));

    PreviewSlotEntry items[2]{};
    items[0].window_id = 42;
    items[0].x = 10.5f;
    items[0].y = 20.0f;
    items[0].w = 300.0f;
    items[0].h = 200.0f;
    items[0].corner_radius = 12.0f;
    items[0].opacity = 0.9f;
    items[0].z_order = 10;
    items[0].flags = kPreviewSlotAspectCrop | kPreviewSlotOverview;

    items[1].window_id = 99;
    items[1].x = 50.0f;
    items[1].y = 60.0f;
    items[1].w = 320.0f;
    items[1].h = 210.0f;
    items[1].corner_radius = 14.0f;
    items[1].opacity = 1.0f;
    items[1].z_order = 20;
    items[1].flags = kPreviewSlotAspectFit | kPreviewSlotAltTab | kPreviewSlotHighRate;

    writer.publish(items, 2, true, 1024.0f, 576.0f);

    std::vector<PreviewSlotEntry> read_back;
    bool active = false;
    float sw = 0.0f, sh = 0.0f;
    CHECK(reader.read_snapshot(read_back, active, &sw, &sh));
    CHECK(active);
    CHECK(read_back.size() == 2);
    CHECK(sw == 1024.0f && sh == 576.0f);
    CHECK(read_back[0].window_id == 42);
    CHECK(read_back[0].z_order == 10);
    CHECK(read_back[1].window_id == 99);
    CHECK(read_back[1].z_order == 20);
    CHECK((read_back[1].flags & kPreviewSlotHighRate) != 0);

    writer.publish(nullptr, 0, false);
    CHECK(reader.read_snapshot(read_back, active));
    CHECK(!active);
    CHECK(read_back.empty());

    reader.close();
    writer.close();
    std::printf("PASS: test_window_preview_shm\n");
    return 0;
}
