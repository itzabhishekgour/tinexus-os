// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "common/RuntimePaths.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>

namespace tinexus::common {

/**
 * @brief Parses compositor runtime `outputs` telemetry text and returns the set
 *        of connector names that are currently mirroring another output
 *        (field 14 `mirror_of` non-empty in `output|...` lines).
 */
[[nodiscard]] inline std::unordered_set<std::string>
parse_mirrored_outputs_text(std::string_view text) {
    std::unordered_set<std::string> mirrored;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string_view line = (nl == std::string_view::npos)
            ? text.substr(pos)
            : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() : nl + 1;

        if (!line.starts_with("output|")) continue;

        // Fields: 0="output", 1=connector, ..., 13=is_primary, 14=mirror_of
        std::string_view fields[15];
        size_t field_idx = 0;
        size_t fstart = 0;
        while (field_idx < 15) {
            const size_t bar = line.find('|', fstart);
            if (bar == std::string_view::npos) {
                fields[field_idx++] = line.substr(fstart);
                break;
            }
            fields[field_idx++] = line.substr(fstart, bar - fstart);
            fstart = bar + 1;
        }
        if (field_idx >= 15 && !fields[1].empty() && !fields[14].empty()) {
            mirrored.emplace(fields[1]);
        }
    }
    return mirrored;
}

/**
 * @brief Reads `${XDG_RUNTIME_DIR}/tinexus/outputs` (or an explicit path) and
 *        returns connectors currently mirroring another output. Returns an empty
 *        set on any missing/unreadable file so non-mirrored flows fail open safely.
 */
[[nodiscard]] inline std::unordered_set<std::string>
read_mirrored_outputs(const std::filesystem::path& outputs_path = {}) noexcept {
    try {
        const std::filesystem::path path = outputs_path.empty()
            ? (std::filesystem::path(RuntimePaths::get_runtime_dir()) / "outputs")
            : outputs_path;
        std::ifstream in(path);
        if (!in.is_open()) return {};
        std::ostringstream ss;
        ss << in.rdbuf();
        return parse_mirrored_outputs_text(ss.str());
    } catch (...) {
        return {};
    }
}

} // namespace tinexus::common
