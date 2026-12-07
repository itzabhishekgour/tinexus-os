// SPDX-License-Identifier: Apache-2.0
#include "indexer/desktop_entry.hpp"
#include "common/DesktopEntryFilter.hpp"

namespace tinexus::indexer {

std::string DesktopParser::sanitize_exec(std::string_view raw_exec) noexcept {
    return tinexus::common::desktop::clean_exec_field_codes(raw_exec, /*keep_percent_escape=*/true);
}

std::optional<DesktopEntry> DesktopParser::parse_file(const std::filesystem::path& path) noexcept {
    auto parsed = tinexus::common::desktop::parse_desktop_entry(path);
    if (!parsed) {
        return std::nullopt;
    }

    DesktopEntry entry;
    entry.file_path = path;
    entry.desktop_id = std::move(parsed->desktop_id);
    entry.name = std::move(parsed->name);
    entry.generic_name = std::move(parsed->generic_name);
    entry.comment = std::move(parsed->comment);
    entry.exec = std::move(parsed->exec);
    entry.icon = std::move(parsed->icon);
    entry.categories = std::move(parsed->categories);
    entry.keywords = std::move(parsed->keywords);
    entry.aliases = std::move(parsed->aliases);
    entry.no_display = parsed->no_display;
    entry.terminal = parsed->terminal;
    return entry;
}

} // namespace tinexus::indexer
