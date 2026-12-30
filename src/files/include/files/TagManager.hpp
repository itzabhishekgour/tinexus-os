// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <optional>
#include <cstdint>
#include <mutex>

namespace tinexus::files {

struct TagColor {
    uint8_t r{142};
    uint8_t g{142};
    uint8_t b{147};
    uint8_t a{255};
};

struct TagDefinition {
    std::string name;
    TagColor color;
};

// Known limitation: tags are keyed by canonical path in ~/.config/tinexus/tags.json
// and do not survive external rename/move across external renames.
class TagManager {
public:
    static TagManager& instance();

    static const std::vector<TagDefinition>& available_tags();
    static TagColor tag_color(const std::string& tag_name);

    [[nodiscard]] std::optional<std::string> get_tag(const std::filesystem::path& path) const;
    void set_tag(const std::filesystem::path& path, const std::string& tag_name);
    void remove_tag(const std::filesystem::path& path);

    void load();
    void save() const;

private:
    TagManager();
    std::filesystem::path config_file_path() const;
    std::string serialize_locked() const;

    mutable std::mutex m_mutex;
    mutable std::mutex m_saveMutex;
    std::unordered_map<std::string, std::string> m_path_to_tag; // canonical path -> tag name
};

} // namespace tinexus::files
