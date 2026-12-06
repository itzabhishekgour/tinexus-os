// SPDX-License-Identifier: GPL-2.0-or-later
#include "clipd/clipboard_history.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace tinexus::clipd {

namespace {
std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

bool payloads_equal(const ClipboardEntry& a, const ClipboardEntry& b) {
    if (a.primary_mime != b.primary_mime || a.payloads.size() != b.payloads.size()) {
        return false;
    }
    for (size_t i = 0; i < a.payloads.size(); ++i) {
        if (a.payloads[i].mime_type != b.payloads[i].mime_type ||
            a.payloads[i].data != b.payloads[i].data) {
            return false;
        }
    }
    return true;
}
} // namespace

ClipboardHistory::ClipboardHistory(size_t limit)
    : m_limit(std::clamp(limit, kMinHistoryLimit, kMaxHistoryLimit)) {}

void ClipboardHistory::set_limit(size_t limit) {
    m_limit = std::clamp(limit, kMinHistoryLimit, kMaxHistoryLimit);
    trim_to_limit();
}

bool ClipboardHistory::is_sensitive_offer(const std::vector<std::string>& offered_mimes) {
    for (const auto& mime : offered_mimes) {
        const std::string lower = to_lower_ascii(mime);
        if (lower == "x-kde-passwordmanagerhint" ||
            lower == "application/x-password" ||
            lower == "x-gnome-password") {
            return true;
        }
    }
    return false;
}

std::string ClipboardHistory::make_summary(const std::string& primary_mime,
                                           const std::vector<uint8_t>& data) {
    if (primary_mime == "image/png") {
        const size_t kb = std::max<size_t>(1, data.size() / 1024);
        return "[Image PNG, " + std::to_string(kb) + " KB]";
    }

    std::string text(data.begin(), data.end());
    std::string cleaned;
    cleaned.reserve(std::min<size_t>(text.size(), 96));
    bool prev_space = false;
    for (char ch : text) {
        if (ch == '\r' || ch == '\n' || ch == '\t') {
            if (!cleaned.empty() && !prev_space) {
                cleaned.push_back(' ');
                prev_space = true;
            }
        } else if (static_cast<unsigned char>(ch) >= 0x20) {
            cleaned.push_back(ch);
            prev_space = (ch == ' ');
        }
        if (cleaned.size() >= 96) {
            break;
        }
    }
    while (!cleaned.empty() && cleaned.back() == ' ') {
        cleaned.pop_back();
    }
    if (cleaned.empty()) {
        return "[" + primary_mime + "]";
    }
    if (text.size() > 96 && cleaned.size() >= 93) {
        cleaned.resize(93);
        cleaned += "...";
    }
    return cleaned;
}

bool ClipboardHistory::push(std::vector<MimePayload> payloads,
                            const std::vector<std::string>& offered_mimes) {
    if (payloads.empty() || is_sensitive_offer(offered_mimes)) {
        return false;
    }

    size_t total_bytes = 0;
    bool has_non_empty = false;
    for (const auto& p : payloads) {
        if (p.data.empty()) continue;
        has_non_empty = true;
        const size_t cap = (p.mime_type == "image/png") ? kMaxBinaryBytes : kMaxTextBytes;
        if (p.data.size() > cap) {
            return false;
        }
        total_bytes += p.data.size();
    }
    if (!has_non_empty) {
        return false;
    }

    ClipboardEntry entry;
    entry.id = m_next_id++;
    entry.primary_mime = payloads.front().mime_type;
    entry.summary = make_summary(entry.primary_mime, payloads.front().data);
    entry.payloads = std::move(payloads);
    entry.total_bytes = total_bytes;

    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (payloads_equal(*it, entry)) {
            if (it == m_entries.begin()) {
                return false;
            }
            ClipboardEntry promoted = std::move(*it);
            m_entries.erase(it);
            m_entries.push_front(std::move(promoted));
            return true;
        }
    }

    m_entries.push_front(std::move(entry));
    trim_to_limit();
    return true;
}

const ClipboardEntry* ClipboardHistory::select(size_t index) {
    if (index >= m_entries.size()) {
        return nullptr;
    }
    if (index > 0) {
        ClipboardEntry chosen = std::move(m_entries[index]);
        m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
        m_entries.push_front(std::move(chosen));
    }
    return &m_entries.front();
}

const ClipboardEntry* ClipboardHistory::latest() const noexcept {
    return m_entries.empty() ? nullptr : &m_entries.front();
}

void ClipboardHistory::clear() {
    m_entries.clear();
}

void ClipboardHistory::trim_to_limit() {
    while (m_entries.size() > m_limit) {
        m_entries.pop_back();
    }
}

} // namespace tinexus::clipd
