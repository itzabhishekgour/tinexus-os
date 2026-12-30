// SPDX-License-Identifier: GPL-2.0-or-later
#include "files/TagManager.hpp"
#include "common/AtomicFile.hpp"
#include "common/RuntimePaths.hpp"
#include "common/logger.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string_view>

namespace tinexus::files {
namespace {

const std::vector<TagDefinition> S_TAGS = {
    {"Red",    TagColor{255,  69,  58, 255}},
    {"Orange", TagColor{255, 159,  10, 255}},
    {"Yellow", TagColor{255, 214,  10, 255}},
    {"Green",  TagColor{ 48, 209,  88, 255}},
    {"Blue",   TagColor{ 10, 132, 255, 255}},
    {"Purple", TagColor{191,  90, 242, 255}},
    {"Gray",   TagColor{142, 142, 147, 255}}
};

std::string json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 4);
    for (char ch : raw) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool parse_json_string(std::string_view input, size_t& pos, std::string& out) {
    out.clear();
    if (pos >= input.size() || input[pos] != '"') return false;
    ++pos;
    while (pos < input.size()) {
        const char ch = input[pos++];
        if (ch == '"') return true;
        if (ch == '\\') {
            if (pos >= input.size()) return false;
            const char esc = input[pos++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    if (pos + 4 > input.size()) return false;
                    uint32_t cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        const int d = hex_digit(input[pos + static_cast<size_t>(i)]);
                        if (d < 0) return false;
                        cp = (cp << 4) | static_cast<uint32_t>(d);
                    }
                    pos += 4;
                    if (cp != 0) append_utf8(out, cp);
                    break;
                }
                default:
                    return false;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

void skip_ws(std::string_view input, size_t& pos) noexcept {
    while (pos < input.size() &&
           (input[pos] == ' ' || input[pos] == '\t' || input[pos] == '\n' || input[pos] == '\r')) {
        ++pos;
    }
}

std::string canonical_key(const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::canonical(path, ec);
    return ec ? path.string() : canonical.string();
}

} // namespace

TagManager& TagManager::instance() {
    static TagManager s_instance;
    return s_instance;
}

TagManager::TagManager() {
    load();
}

const std::vector<TagDefinition>& TagManager::available_tags() {
    return S_TAGS;
}

TagColor TagManager::tag_color(const std::string& tag_name) {
    for (const auto& tag : S_TAGS) {
        if (tag.name == tag_name) return tag.color;
    }
    return TagColor{142, 142, 147, 255};
}

std::filesystem::path TagManager::config_file_path() const {
    const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
    std::filesystem::path base;
    if (xdg_config && *xdg_config) {
        base = std::filesystem::path(xdg_config);
    } else {
        const std::string home = tinexus::common::RuntimePaths::get_home_dir();
        if (home.empty()) return {};
        base = std::filesystem::path(home) / ".config";
    }
    return base / "tinexus" / "tags.json";
}

std::string TagManager::serialize_locked() const {
    std::string out = "{\n";
    size_t i = 0;
    for (const auto& [path, tag] : m_path_to_tag) {
        out += "  \"";
        out += json_escape(path);
        out += "\": \"";
        out += json_escape(tag);
        out += "\"";
        if (i + 1 < m_path_to_tag.size()) out.push_back(',');
        out.push_back('\n');
        ++i;
    }
    out += "}\n";
    return out;
}

std::optional<std::string> TagManager::get_tag(const std::filesystem::path& path) const {
    const std::string key = canonical_key(path);
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_path_to_tag.find(key);
    if (it != m_path_to_tag.end()) {
        return it->second;
    }
    return std::nullopt;
}

void TagManager::set_tag(const std::filesystem::path& path, const std::string& tag_name) {
    const std::string key = canonical_key(path);
    std::lock_guard<std::mutex> save_lock(m_saveMutex);
    std::filesystem::path conf;
    std::string payload;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_path_to_tag[key] = tag_name;
        conf = config_file_path();
        payload = serialize_locked();
    }
    if (!conf.empty()) {
        std::string err;
        if (!tinexus::common::write_file_atomic_locked(conf, payload, &err, 0600)) {
            log::warn("TagManager: failed to save tags.json: {}", err);
        }
    }
}

void TagManager::remove_tag(const std::filesystem::path& path) {
    const std::string key = canonical_key(path);
    std::lock_guard<std::mutex> save_lock(m_saveMutex);
    std::filesystem::path conf;
    std::string payload;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_path_to_tag.erase(key);
        conf = config_file_path();
        payload = serialize_locked();
    }
    if (!conf.empty()) {
        std::string err;
        if (!tinexus::common::write_file_atomic_locked(conf, payload, &err, 0600)) {
            log::warn("TagManager: failed to save tags.json: {}", err);
        }
    }
}

void TagManager::load() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_path_to_tag.clear();
    const auto conf = config_file_path();
    if (conf.empty()) return;
    std::error_code ec;
    if (!std::filesystem::exists(conf, ec)) {
        return;
    }

    std::ifstream in(conf, std::ios::binary);
    if (!in.is_open()) return;
    std::ostringstream buf;
    buf << in.rdbuf();
    const std::string content = buf.str();

    size_t pos = 0;
    skip_ws(content, pos);
    if (pos >= content.size() || content[pos] != '{') return;
    ++pos;
    while (pos < content.size()) {
        skip_ws(content, pos);
        if (pos >= content.size() || content[pos] == '}') break;
        if (content[pos] == ',') {
            ++pos;
            continue;
        }
        std::string p;
        if (!parse_json_string(content, pos, p)) break;
        skip_ws(content, pos);
        if (pos >= content.size() || content[pos] != ':') break;
        ++pos;
        skip_ws(content, pos);
        std::string t;
        if (!parse_json_string(content, pos, t)) break;
        if (!p.empty() && !t.empty()) {
            m_path_to_tag[std::move(p)] = std::move(t);
        }
    }
}

void TagManager::save() const {
    std::lock_guard<std::mutex> save_lock(m_saveMutex);
    std::filesystem::path conf;
    std::string payload;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        conf = config_file_path();
        payload = serialize_locked();
    }
    if (conf.empty()) return;
    std::string err;
    if (!tinexus::common::write_file_atomic_locked(conf, payload, &err, 0600)) {
        log::warn("TagManager: failed to save tags.json: {}", err);
    }
}

} // namespace tinexus::files
