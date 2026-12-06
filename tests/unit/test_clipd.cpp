// SPDX-License-Identifier: GPL-2.0-or-later
#include "clipd/clipboard_history.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": "       \
                      << #cond << "\n";                                         \
            return 1;                                                           \
        }                                                                       \
    } while (false)

namespace {
std::vector<uint8_t> to_bytes(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}
} // namespace

int main() {
    using namespace tinexus::clipd;

    ClipboardHistory history(10);
    CHECK(history.limit() == 10);
    CHECK(history.count() == 0);

    // Password manager selections must never enter history.
    CHECK(!history.push(
        {MimePayload{"text/plain;charset=utf-8", to_bytes("s3cr3t!")}},
        {"text/plain;charset=utf-8", "x-kde-passwordManagerHint"}));
    CHECK(history.count() == 0);

    // Push entries and verify LIFO ordering + deduplication.
    CHECK(history.push(
        {MimePayload{"text/plain;charset=utf-8", to_bytes("alpha")}},
        {"text/plain;charset=utf-8"}));
    CHECK(history.push(
        {MimePayload{"text/plain;charset=utf-8", to_bytes("beta")}},
        {"text/plain;charset=utf-8"}));
    CHECK(history.count() == 2);
    CHECK(history.latest() != nullptr);
    CHECK(history.latest()->summary == "beta");

    // Re-pushing "alpha" promotes it instead of creating a duplicate.
    CHECK(history.push(
        {MimePayload{"text/plain;charset=utf-8", to_bytes("alpha")}},
        {"text/plain;charset=utf-8"}));
    CHECK(history.count() == 2);
    CHECK(history.latest()->summary == "alpha");

    // Repeating the current head is a no-op.
    CHECK(!history.push(
        {MimePayload{"text/plain;charset=utf-8", to_bytes("alpha")}},
        {"text/plain;charset=utf-8"}));

    // Select an older entry promotes it to index 0.
    const ClipboardEntry* selected = history.select(1);
    CHECK(selected != nullptr);
    CHECK(selected->summary == "beta");
    CHECK(history.latest()->summary == "beta");
    CHECK(history.select(99) == nullptr);

    // Verify bounded eviction at configured limit.
    for (int i = 0; i < 12; ++i) {
        CHECK(history.push(
            {MimePayload{"text/plain", to_bytes("item-" + std::to_string(i))}},
            {"text/plain"}));
    }
    CHECK(history.count() == 10);
    CHECK(history.latest()->summary == "item-11");

    // Shrinking limit clamps and evicts oldest tail entries.
    history.set_limit(10);
    CHECK(history.count() == 10);

    // Image summary formatting.
    std::vector<uint8_t> png_bytes(4096, 0x89);
    CHECK(history.push({MimePayload{"image/png", png_bytes}}, {"image/png"}));
    CHECK(history.latest()->summary == "[Image PNG, 4 KB]");

    history.clear();
    CHECK(history.count() == 0);
    CHECK(history.latest() == nullptr);

    std::cout << "[PASS] unit_test_clipd\n";
    return 0;
}
