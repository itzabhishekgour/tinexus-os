// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// LockKeyState.hpp — Shared Caps/Num/Scroll Lock Policy & Atomic Persistence
// ============================================================================
// Used by tinexus-comp (greeter & session) and unit tests to resolve the
// startup Num Lock policy ("last" default with first-boot "on"), persist the
// last state atomically under XDG_STATE_HOME, read sysfs LED brightness as a
// safe read-only greeter->session handoff, and publish lock-key state JSON
// under XDG_RUNTIME_DIR (mode 0600) for same-UID greeter UI.
// ============================================================================

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::common::lockkeys {

enum class NumLockStartupPolicy : uint8_t {
    Last = 0,
    On   = 1,
    Off  = 2,
};

inline std::string lower_trimmed(std::string_view raw) {
    size_t b = 0;
    while (b < raw.size() && std::isspace(static_cast<unsigned char>(raw[b]))) ++b;
    size_t e = raw.size();
    while (e > b && std::isspace(static_cast<unsigned char>(raw[e - 1]))) --e;
    if (e - b >= 2 &&
        ((raw[b] == '"' && raw[e - 1] == '"') || (raw[b] == '\'' && raw[e - 1] == '\''))) {
        ++b;
        --e;
    }
    std::string out;
    out.reserve(e - b);
    for (size_t i = b; i < e; ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i]))));
    }
    return out;
}

inline NumLockStartupPolicy parse_num_lock_startup_policy(std::string_view raw) noexcept {
    const std::string low = lower_trimmed(raw);
    if (low == "on" || low == "true" || low == "1") return NumLockStartupPolicy::On;
    if (low == "off" || low == "false" || low == "0") return NumLockStartupPolicy::Off;
    return NumLockStartupPolicy::Last;
}

inline const char* num_lock_startup_policy_to_string(NumLockStartupPolicy policy) noexcept {
    switch (policy) {
        case NumLockStartupPolicy::On:   return "on";
        case NumLockStartupPolicy::Off:  return "off";
        case NumLockStartupPolicy::Last:
        default:                         return "last";
    }
}

// Resolves initial Num Lock state for compositor startup.
// - On   -> true
// - Off  -> false
// - Last -> last_num_lock if known (saved state or greeter handoff), else true (first boot default)
inline bool resolve_startup_num_lock(NumLockStartupPolicy policy,
                                     bool has_last_state,
                                     bool last_num_lock) noexcept {
    switch (policy) {
        case NumLockStartupPolicy::On:   return true;
        case NumLockStartupPolicy::Off:  return false;
        case NumLockStartupPolicy::Last:
        default:                         return has_last_state ? last_num_lock : true;
    }
}

inline std::filesystem::path resolve_config_settings_path() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "tinexus" / "settings.toml";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml";
    }
    return {};
}

inline std::filesystem::path resolve_input_state_path() {
    if (const char* xdg = std::getenv("XDG_STATE_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "tinexus" / "input-state.toml";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".local" / "state" / "tinexus" / "input-state.toml";
    }
    return {};
}

inline NumLockStartupPolicy load_num_lock_policy_from_settings(
    const std::filesystem::path& settings_path = resolve_config_settings_path()) {
    if (settings_path.empty()) return NumLockStartupPolicy::Last;
    std::error_code ec;
    if (!std::filesystem::exists(settings_path, ec) || ec) {
        return NumLockStartupPolicy::Last;
    }
    std::ifstream in(settings_path);
    if (!in.is_open()) return NumLockStartupPolicy::Last;

    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = lower_trimmed(std::string_view(line).substr(0, eq));
        if (key == "num_lock_startup") {
            return parse_num_lock_startup_policy(std::string_view(line).substr(eq + 1));
        }
    }
    return NumLockStartupPolicy::Last;
}

inline std::optional<bool> load_last_num_lock_state(
    const std::filesystem::path& state_path = resolve_input_state_path()) {
    if (state_path.empty()) return std::nullopt;
    std::error_code ec;
    if (!std::filesystem::exists(state_path, ec) || ec) {
        return std::nullopt;
    }
    std::ifstream in(state_path);
    if (!in.is_open()) return std::nullopt;

    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = lower_trimmed(std::string_view(line).substr(0, eq));
        if (key == "num_lock" || key == "last_num_lock") {
            const std::string val = lower_trimmed(std::string_view(line).substr(eq + 1));
            if (val == "true" || val == "1" || val == "on") return true;
            if (val == "false" || val == "0" || val == "off") return false;
        }
    }
    return std::nullopt;
}

inline bool write_file_atomic_private(const std::filesystem::path& target_path,
                                      std::string_view content,
                                      mode_t mode = 0600) noexcept {
    if (target_path.empty()) return false;
    std::error_code ec;
    const auto parent = target_path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) return false;
        ::chmod(parent.c_str(), 0700);
    }
    const std::string tmp_path = target_path.string() + ".tmp." + std::to_string(::getpid());
    const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return false;

    size_t written = 0;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n > 0) {
            written += static_cast<size_t>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            ::close(fd);
            ::unlink(tmp_path.c_str());
            return false;
        }
    }
    if (::fsync(fd) != 0) {
        ::close(fd);
        ::unlink(tmp_path.c_str());
        return false;
    }
    ::close(fd);
    ::chmod(tmp_path.c_str(), mode);
    if (::rename(tmp_path.c_str(), target_path.c_str()) != 0) {
        ::unlink(tmp_path.c_str());
        return false;
    }
    return true;
}

inline bool save_last_num_lock_state_atomic(
    bool num_lock_on,
    const std::filesystem::path& state_path = resolve_input_state_path()) noexcept {
    std::string body = "# Tinexus persistent input state\nnum_lock = ";
    body += (num_lock_on ? "true\n" : "false\n");
    return write_file_atomic_private(state_path, body, 0600);
}

// Read-only kernel LED probe (world-readable sysfs) used for seamless greeter -> session
// continuity when Num Lock was toggled on the login screen before entering the desktop.
inline std::optional<bool> read_sysfs_num_lock_led(
    const std::filesystem::path& leds_root = "/sys/class/leds") noexcept {
    std::error_code ec;
    if (!std::filesystem::exists(leds_root, ec) || ec) {
        return std::nullopt;
    }
    bool saw_any = false;
    bool any_on = false;
    for (const auto& entry : std::filesystem::directory_iterator(leds_root, ec)) {
        if (ec) break;
        const std::string name = entry.path().filename().string();
        if (name.find("::numlock") == std::string::npos) continue;
        std::ifstream f(entry.path() / "brightness");
        if (!f.is_open()) continue;
        int val = -1;
        f >> val;
        if (val == 0 || val == 1) {
            saw_any = true;
            if (val == 1) any_on = true;
        }
    }
    if (!saw_any) return std::nullopt;
    return any_on;
}

inline std::string format_lock_keys_json(bool caps_on, bool num_on, bool has_numpad) {
    return std::string("{\"caps\":") + (caps_on ? "true" : "false") +
           ",\"num\":" + (num_on ? "true" : "false") +
           ",\"hasNumpad\":" + (has_numpad ? "true" : "false") + "}\n";
}

inline bool write_runtime_lock_keys_json_atomic(const std::filesystem::path& runtime_json_path,
                                                bool caps_on,
                                                bool num_on,
                                                bool has_numpad) noexcept {
    return write_file_atomic_private(
        runtime_json_path, format_lock_keys_json(caps_on, num_on, has_numpad), 0600);
}

// Formats a single push line for the verified lock-ctl Unix socket protocol.
inline std::string format_lock_ctl_keys_line(bool caps_on, bool num_on, bool has_numpad) {
    return std::string("keys ") + (caps_on ? "1" : "0") + " " +
           (num_on ? "1" : "0") + " " + (has_numpad ? "1" : "0") + "\n";
}

} // namespace tinexus::common::lockkeys
