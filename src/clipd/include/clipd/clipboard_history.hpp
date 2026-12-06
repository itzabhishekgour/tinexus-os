// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace tinexus::clipd {

struct MimePayload {
    std::string mime_type;
    std::vector<uint8_t> data;
};

struct ClipboardEntry {
    uint64_t id{0};
    std::string primary_mime;
    std::string summary;
    std::vector<MimePayload> payloads;
    size_t total_bytes{0};
};

inline constexpr size_t kMinHistoryLimit = 10;
inline constexpr size_t kMaxHistoryLimit = 200;
inline constexpr size_t kDefaultHistoryLimit = 50;
inline constexpr size_t kMaxTextBytes = 1024ULL * 1024ULL;
inline constexpr size_t kMaxBinaryBytes = 8ULL * 1024ULL * 1024ULL;

/**
 * Bounded Wayland clipboard history store with deduplication and secret-hint filtering.
 */
class ClipboardHistory {
public:
    explicit ClipboardHistory(size_t limit = kDefaultHistoryLimit);

    void set_limit(size_t limit);
    size_t limit() const noexcept { return m_limit; }
    size_t count() const noexcept { return m_entries.size(); }

    /** Returns false when the offer contains password-manager hints or empty/oversized data. */
    bool push(std::vector<MimePayload> payloads,
              const std::vector<std::string>& offered_mimes);

    const ClipboardEntry* select(size_t index);
    const ClipboardEntry* latest() const noexcept;
    void clear();

    const std::deque<ClipboardEntry>& entries() const noexcept { return m_entries; }

    static bool is_sensitive_offer(const std::vector<std::string>& offered_mimes);
    static std::string make_summary(const std::string& primary_mime,
                                    const std::vector<uint8_t>& data);

private:
    void trim_to_limit();

    size_t m_limit{kDefaultHistoryLimit};
    uint64_t m_next_id{1};
    std::deque<ClipboardEntry> m_entries;
};

} // namespace tinexus::clipd
