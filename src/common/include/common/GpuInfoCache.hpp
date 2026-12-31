// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// GpuInfoCache.hpp - Shared GPU label cache & validation (pure C++20, no Qt)
// ============================================================================
// Lets UI apps (tinexus-about, tinexus-settings-ui) read compositor / cached
// GPU strings without calling EGL/GBM/Vulkan in-process. When the cache is
// missing, corrupt, or stale on multi-GPU systems, callers spawn the existing
// tinexus-hardware-probe helper with --print-gpus asynchronously.
// ============================================================================

#include "RuntimePaths.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

namespace tinexus::hardware {

struct GpuCacheEntry {
    std::string gpus;
    int drm_count{0};
    std::string boot_id;
    std::string renderer;
};

namespace detail {

inline std::string gpu_trim_copy(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

inline std::string gpu_to_lower_copy(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::string gpu_read_first_nonempty_line(const std::string& path) {
    if (path.empty()) return {};
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > 4096) {
        return {};
    }
    std::ifstream in(path);
    if (!in.is_open()) return {};
    std::string line;
    while (std::getline(in, line)) {
        std::string t = gpu_trim_copy(line);
        if (!t.empty()) return t;
    }
    return {};
}

inline bool is_drm_card_name(std::string_view name) {
    if (name.size() < 5 || name.substr(0, 4) != "card") return false;
    for (size_t i = 4; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) return false;
    }
    return true;
}

} // namespace detail

inline bool is_valid_gpu_label(std::string_view label) {
    if (label.empty() || label.size() > 512) return false;
    for (char ch : label) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7f) return false;
    }
    const std::string t = detail::gpu_trim_copy(label);
    if (t.empty() || t.front() == '{') return false;
    const std::string low = detail::gpu_to_lower_copy(t);
    if (low == "unknown" || low == "unknown gpu" || low == "hardware gpu" ||
        low == "detecting" || low == "detecting..." || low == "detecting\xe2\x80\xa6") {
        return false;
    }
    return true;
}

inline std::string extract_gpu_label_from_output(std::string_view raw_stdout) {
    std::string chosen;
    size_t pos = 0;
    while (pos < raw_stdout.size()) {
        size_t nl = raw_stdout.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
            ? raw_stdout.substr(pos)
            : raw_stdout.substr(pos, nl - pos);
        const std::string t = detail::gpu_trim_copy(line);
        if (!t.empty() && t.front() != '{' && is_valid_gpu_label(t)) {
            chosen = t;
        }
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return chosen;
}

inline std::string default_gpu_cache_path() {
    return tinexus::common::RuntimePaths::get_runtime_dir() + "/gpu_info.cache";
}

inline std::string default_runtime_gpu_path() {
    return tinexus::common::RuntimePaths::get_runtime_dir() + "/gpu";
}

inline int count_drm_gpu_cards(const std::string& base_drm = "/sys/class/drm") {
    std::error_code ec;
    if (!std::filesystem::exists(base_drm, ec) || ec) return 0;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(base_drm, ec)) {
        if (ec) break;
        const std::string name = entry.path().filename().string();
        if (detail::is_drm_card_name(name)) {
            ++count;
        }
    }
    return count;
}

inline std::string read_boot_id(const std::string& path = "/proc/sys/kernel/random/boot_id") {
    std::ifstream in(path);
    if (!in.is_open()) return {};
    std::string line;
    if (!std::getline(in, line)) return {};
    return detail::gpu_trim_copy(line);
}

inline std::optional<GpuCacheEntry> read_gpu_cache_file(const std::string& cache_path) {
    if (cache_path.empty()) return std::nullopt;
    struct stat st{};
    if (::lstat(cache_path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        return std::nullopt;
    }
    if (st.st_size <= 0 || st.st_size > 4096) {
        return std::nullopt;
    }

    std::ifstream in(cache_path);
    if (!in.is_open()) return std::nullopt;

    bool has_version = false;
    bool has_drm_count = false;
    GpuCacheEntry entry;
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = detail::gpu_trim_copy(line);
        if (t.empty()) continue;
        if (t.rfind("version=", 0) == 0) {
            if (t.substr(8) != "1") return std::nullopt;
            has_version = true;
        } else if (t.rfind("drm_count=", 0) == 0) {
            const std::string num = detail::gpu_trim_copy(t.substr(10));
            if (num.empty()) return std::nullopt;
            for (char ch : num) {
                if (!std::isdigit(static_cast<unsigned char>(ch))) return std::nullopt;
            }
            try {
                entry.drm_count = std::stoi(num);
            } catch (...) {
                return std::nullopt;
            }
            has_drm_count = true;
        } else if (t.rfind("boot_id=", 0) == 0) {
            entry.boot_id = detail::gpu_trim_copy(t.substr(8));
        } else if (t.rfind("renderer=", 0) == 0) {
            entry.renderer = detail::gpu_trim_copy(t.substr(9));
        } else if (t.rfind("gpus=", 0) == 0) {
            entry.gpus = detail::gpu_trim_copy(t.substr(5));
        } else {
            // Unexpected line means corrupt/tampered cache file.
            return std::nullopt;
        }
    }

    if (!has_version || !has_drm_count || !is_valid_gpu_label(entry.gpus)) {
        return std::nullopt;
    }
    return entry;
}

inline bool is_gpu_cache_fresh(const GpuCacheEntry& entry,
                               int current_drm_count,
                               const std::string& current_boot_id,
                               const std::string& current_renderer) {
    if (!is_valid_gpu_label(entry.gpus)) return false;
    if (current_drm_count > 0 && entry.drm_count != current_drm_count) return false;
    if (!current_boot_id.empty() && entry.boot_id != current_boot_id) return false;
    if (!current_renderer.empty() && entry.renderer != current_renderer) return false;
    return true;
}

inline bool write_gpu_cache_file(const std::string& cache_path, const GpuCacheEntry& entry) {
    if (cache_path.empty() || !is_valid_gpu_label(entry.gpus)) return false;
    for (char ch : entry.boot_id) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7f) return false;
    }
    for (char ch : entry.renderer) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7f) return false;
    }

    std::error_code ec;
    const std::filesystem::path target(cache_path);
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) return false;
    }

    std::ostringstream oss;
    oss << "version=1\n"
        << "drm_count=" << entry.drm_count << "\n"
        << "boot_id=" << entry.boot_id << "\n"
        << "renderer=" << entry.renderer << "\n"
        << "gpus=" << detail::gpu_trim_copy(entry.gpus) << "\n";
    const std::string payload = oss.str();
    if (payload.size() > 4096) return false;

    const std::string tmp_path = cache_path + ".tmp." + std::to_string(::getpid());
    const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;

    size_t written = 0;
    while (written < payload.size()) {
        const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            std::filesystem::remove(tmp_path, ec);
            return false;
        }
        written += static_cast<size_t>(n);
    }

    const bool ok_sync = (::fchmod(fd, 0600) == 0 && ::fsync(fd) == 0);
    const bool ok_close = (::close(fd) == 0);
    if (!ok_sync || !ok_close) {
        std::filesystem::remove(tmp_path, ec);
        return false;
    }

    std::filesystem::rename(tmp_path, target, ec);
    if (ec) {
        std::filesystem::remove(tmp_path, ec);
        return false;
    }
    return true;
}

inline std::string read_fresh_cached_gpu(const std::string& cache_path,
                                         const std::string& runtime_gpu_path,
                                         const std::string& base_drm,
                                         const std::string& boot_id_path,
                                         const std::string& current_renderer) {
    const std::string rend_low = detail::gpu_to_lower_copy(current_renderer);
    if (rend_low.find("pixman") != std::string::npos) {
        const std::string comp_gpu = detail::gpu_read_first_nonempty_line(runtime_gpu_path);
        return is_valid_gpu_label(comp_gpu) ? comp_gpu : std::string("Pixman Software Rasterizer");
    }

    const int drm_count = count_drm_gpu_cards(base_drm);
    const std::string boot_id = read_boot_id(boot_id_path);

    if (const auto cached = read_gpu_cache_file(cache_path)) {
        if (is_gpu_cache_fresh(*cached, drm_count, boot_id, current_renderer)) {
            return cached->gpus;
        }
    }

    // Single-GPU systems can trust the compositor's runtime GPU label directly.
    if (drm_count == 1) {
        const std::string comp_gpu = detail::gpu_read_first_nonempty_line(runtime_gpu_path);
        if (is_valid_gpu_label(comp_gpu)) {
            return comp_gpu;
        }
    }

    return {};
}

inline std::string read_fallback_gpu_label(const std::string& runtime_gpu_path,
                                           const std::string& legacy_gpu_path = "/run/tinexus/gpu") {
    const std::string comp_gpu = detail::gpu_read_first_nonempty_line(runtime_gpu_path);
    if (is_valid_gpu_label(comp_gpu)) return comp_gpu;
    const std::string boot_gpu = detail::gpu_read_first_nonempty_line(legacy_gpu_path);
    if (is_valid_gpu_label(boot_gpu)) return boot_gpu;
    return {};
}

inline std::string find_hardware_probe_binary(const std::string& app_dir = {}) {
    if (const char* override_bin = std::getenv("TINEXUS_HARDWARE_PROBE_BIN")) {
        const std::string p = detail::gpu_trim_copy(override_bin);
        if (!p.empty() && ::access(p.c_str(), X_OK) == 0) {
            return p;
        }
        return {};
    }

    const std::string candidates[] = {
        app_dir.empty() ? std::string{} : (app_dir + "/tinexus-hardware-probe"),
        "/usr/bin/tinexus-hardware-probe",
        "/usr/local/bin/tinexus-hardware-probe",
    };
    for (const auto& c : candidates) {
        if (!c.empty() && ::access(c.c_str(), X_OK) == 0) {
            return c;
        }
    }
    return {};
}

} // namespace tinexus::hardware
