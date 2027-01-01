// SPDX-License-Identifier: Apache-2.0
#include "common/DisplayUtils.hpp"
#include "common/GraphicsProbe.hpp"
#include "common/RuntimePaths.hpp"
#include "common/version.hpp"
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <algorithm>
#include <cctype>
#include <vector>
#include <cstdint>
#include <cstdio>

namespace fs = std::filesystem;

#ifndef TINEXUS_WLROOTS_VERSION
#define TINEXUS_WLROOTS_VERSION ""
#endif

namespace tinexus::hardware {

namespace {
std::string resolve_active_renderer() {
    // 1. Check live compositor authoritative state file (dynamic runtime dir or /run/tinexus)
    std::error_code ec;
    std::string dyn_renderer = tinexus::common::RuntimePaths::get_runtime_dir() + "/renderer";
    std::string path_to_check;
    if (fs::exists(dyn_renderer, ec)) {
        path_to_check = dyn_renderer;
    } else if (fs::exists("/run/tinexus/renderer", ec)) {
        path_to_check = "/run/tinexus/renderer";
    }

    if (!path_to_check.empty()) {
        std::ifstream f(path_to_check);
        std::string line;
        if (std::getline(f, line) && !line.empty()) {
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
                line.pop_back();
            }
            if (line == "vulkan" || line == "vk") return "Vulkan";
            if (line == "gles2" || line == "gl") return "OpenGL ES 2";
            if (line == "pixman") return "Pixman";
        }
    }

    // 2. Check environment variable
    const char* env_renderer = std::getenv("WLR_RENDERER");
    if (env_renderer) {
        std::string r = env_renderer;
        if (r == "vulkan" || r == "vk") return "Vulkan";
        if (r == "gles2" || r == "gl") return "OpenGL ES 2";
        if (r == "pixman") return "Pixman";
    }

    // 3. If unset, check if DRM card exists (wlroots default on live hardware is OpenGL ES 2)
    if (fs::exists("/dev/dri", ec)) {
        for (const auto& entry : fs::directory_iterator("/dev/dri", ec)) {
            if (entry.path().filename().string().rfind("card", 0) == 0) {
                return "OpenGL ES 2";
            }
        }
    }

    return "Pixman";
}

std::string wlroots_label() {
    const std::string ver = TINEXUS_WLROOTS_VERSION;
    return ver.empty() ? std::string("wlroots") : ("wlroots " + ver);
}

bool is_generic_gpu_placeholder(const std::string& s) {
    return s.empty() ||
           s == "Hardware GPU" ||
           s == "Software Rasterizer" ||
           s.rfind("Hardware GPU (", 0) == 0;
}

void append_unique_gpu(std::vector<std::string>& out, const std::string& name) {
    if (is_generic_gpu_placeholder(name)) return;
    if (std::find(out.begin(), out.end(), name) == out.end()) {
        out.push_back(name);
    }
}
} // namespace

std::string DisplayUtils::get_renderer_backend_string() {
    const std::string renderer = resolve_active_renderer();
    if (renderer == "Pixman") {
        return "Pixman Software Rasterizer (" + wlroots_label() + ")";
    }
    return renderer + " (" + wlroots_label() + ")";
}

std::string DisplayUtils::get_compositor_version_string() {
    const std::string renderer = resolve_active_renderer();
    return "TArk Compositor (" + wlroots_label() + " • " + renderer + ")";
}

namespace {

void replace_all(std::string& str, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, from.length(), to);
        pos += to.length();
    }
}

std::string trim_copy(std::string s) {
    auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

bool iequals_prefix(const std::string& s, const std::string& prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

std::string read_first_nonempty_line(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) return {};
    std::string line;
    while (std::getline(f, line)) {
        line = trim_copy(line);
        if (!line.empty()) return line;
    }
    return {};
}

} // namespace

std::string DisplayUtils::sanitize_gpu_name(const std::string& raw_renderer) {
    std::string s = trim_copy(raw_renderer);
    if (s.empty()) return {};

    std::string lower = s;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

    if (lower.find("llvmpipe") != std::string::npos) {
        return "Software Rasterizer (LLVMpipe)";
    }
    if (lower.find("softpipe") != std::string::npos) {
        return "Software Rasterizer (Softpipe)";
    }
    if (lower.find("swrast") != std::string::npos) {
        return "Software Rasterizer (swrast)";
    }

    // Handle Mesa Zink wrapper e.g. "zink Vulkan 1.3(Intel(R) ...)"
    if (iequals_prefix(s, "zink")) {
        auto open_p = s.find('(');
        auto close_p = s.rfind(')');
        if (open_p != std::string::npos && close_p != std::string::npos && close_p > open_p + 1) {
            s = trim_copy(s.substr(open_p + 1, close_p - open_p - 1));
        }
    }

    // Strip leading "Mesa " driver tag
    if (iequals_prefix(s, "Mesa ")) {
        s = trim_copy(s.substr(5));
    }

    // Strip NVIDIA "/PCIe/SSE2" suffix
    for (const char* suffix : {"/PCIe", "/SSE2", "/SSE"}) {
        auto pos = s.find(suffix);
        if (pos != std::string::npos && pos > 0) {
            s = trim_copy(s.substr(0, pos));
        }
    }

    // Strip trailing Mesa/LLVM/DRM chipset/codename parentheticals, e.g.
    // " (ADL GT2)", " (radeonsi, renoir, LLVM 18.1.8, DRM 3.57, ...)"
    while (!s.empty() && s.back() == ')') {
        auto open_p = s.rfind(" (");
        if (open_p == std::string::npos || open_p == 0) break;
        std::string inside = s.substr(open_p + 2, s.size() - open_p - 3);
        std::string inside_lower = inside;
        std::transform(inside_lower.begin(), inside_lower.end(), inside_lower.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (inside_lower == "r" || inside_lower == "tm" || inside_lower == "c") {
            break;
        }
        s = trim_copy(s.substr(0, open_p));
    }

    // Normalize trademark symbols cleanly
    replace_all(s, "(R)", "\xC2\xAE");
    replace_all(s, "(r)", "\xC2\xAE");
    replace_all(s, "(TM)", "\xE2\x84\xA2");
    replace_all(s, "(tm)", "\xE2\x84\xA2");
    replace_all(s, "(C)", "\xC2\xA9");

    // Add ™ to AMD Radeon when Mesa omits it
    const std::string radeon_plain = "AMD Radeon ";
    if (s.find("AMD Radeon\xE2\x84\xA2") == std::string::npos) {
        auto pos = s.find(radeon_plain);
        if (pos != std::string::npos) {
            s.replace(pos, radeon_plain.size(), "AMD Radeon\xE2\x84\xA2 ");
        }
    }

    return trim_copy(s);
}

std::string DisplayUtils::get_gpu_hardware_string() {
    const std::string active_renderer = resolve_active_renderer();
    if (active_renderer == "Pixman") {
        const std::string runtime_gpu = read_first_nonempty_line(
            tinexus::common::RuntimePaths::get_runtime_dir() + "/gpu");
        return !runtime_gpu.empty() ? runtime_gpu : "Pixman Software Rasterizer";
    }

    std::vector<std::string> gpus;

    // 1. Live compositor-reported GPU label(s), split on " / " when multi-GPU
    const std::string runtime_gpu = read_first_nonempty_line(
        tinexus::common::RuntimePaths::get_runtime_dir() + "/gpu");
    auto ingest_joined = [&](const std::string& raw) {
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t sep = raw.find(" / ", pos);
            std::string part = (sep == std::string::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
            append_unique_gpu(gpus, trim_copy(part));
            if (sep == std::string::npos) break;
            pos = sep + 3;
        }
    };
    if (!runtime_gpu.empty()) {
        ingest_joined(runtime_gpu);
    }

    // 2. Hardware probe cached primary GPU name (written at boot by tinexus-hardware-probe)
    const std::string legacy_gpu = read_first_nonempty_line("/run/tinexus/gpu");
    if (!legacy_gpu.empty()) {
        ingest_joined(legacy_gpu);
    }

    // 3. Dynamically enumerate all DRM GPUs so secondary GPUs are never hidden
    auto devices = GraphicsProbe::enumerate_gpus();
    std::stable_sort(devices.begin(), devices.end(), [](const GpuDeviceInfo& a, const GpuDeviceInfo& b) {
        if (a.display_connected != b.display_connected) return a.display_connected > b.display_connected;
        return a.card_name < b.card_name;
    });

    if (gpus.empty() || devices.size() > gpus.size()) {
        for (const auto& dev : devices) {
            const std::string node = !dev.render_path.empty() ? dev.render_path : dev.card_path;
            if (node.empty()) continue;
            std::string egl_ver, probed_name, err;
            if (GraphicsProbe::probe_egl_gbm(node, egl_ver, probed_name, err)) {
                std::string clean = sanitize_gpu_name(probed_name);
                if (clean.find("Software Rasterizer") == std::string::npos) {
                    append_unique_gpu(gpus, clean);
                }
            }
        }
    }

    if (!gpus.empty()) {
        std::string joined;
        for (size_t i = 0; i < gpus.size(); ++i) {
            if (i > 0) joined += " / ";
            joined += gpus[i];
        }
        return joined;
    }

    auto probe = GraphicsProbe::evaluate();
    if (!probe.gpu_name.empty()) {
        std::string sanitized = sanitize_gpu_name(probe.gpu_name);
        if (!is_generic_gpu_placeholder(sanitized)) return sanitized;
        if (!is_generic_gpu_placeholder(probe.gpu_name)) return probe.gpu_name;
    }

    return "Unknown GPU";
}

std::string DisplayUtils::get_os_pretty_name(const std::string& os_release_path) {
    std::ifstream f(os_release_path);
    if (f.is_open()) {
        std::string line;
        std::string name_val;
        std::string version_val;
        while (std::getline(f, line)) {
            auto strip_quotes = [](std::string v) {
                v = trim_copy(v);
                if (v.size() >= 2 &&
                    ((v.front() == '"' && v.back() == '"') ||
                     (v.front() == '\'' && v.back() == '\''))) {
                    v = v.substr(1, v.size() - 2);
                }
                return v;
            };
            if (line.rfind("PRETTY_NAME=", 0) == 0) {
                std::string pretty = strip_quotes(line.substr(12));
                if (!pretty.empty()) return pretty;
            } else if (line.rfind("NAME=", 0) == 0) {
                name_val = strip_quotes(line.substr(5));
            } else if (line.rfind("VERSION=", 0) == 0) {
                version_val = strip_quotes(line.substr(8));
            }
        }
        if (!name_val.empty()) {
            return version_val.empty() ? name_val : (name_val + " " + version_val);
        }
    }
    return std::string(tinexus::PLATFORM_NAME) + " " + std::string(tinexus::VERSION_STRING);
}

DisplayInfo DisplayUtils::get_primary_display(const std::string& base_drm) {
    DisplayInfo info;
    info.connector_name = "unknown";
    info.resolution = "unknown";
    info.refresh_rate = "unknown";
    info.connected = false;

    // 1. Primary Authoritative Source: Live active compositor output state
    if (base_drm == "/sys/class/drm") {
        std::error_code ec;
        std::string dyn_display = tinexus::common::RuntimePaths::get_runtime_dir() + "/display";
        std::string display_path;
        if (fs::exists(dyn_display, ec)) {
            display_path = dyn_display;
        } else if (fs::exists("/run/tinexus/display", ec)) {
            display_path = "/run/tinexus/display";
        }

        if (!display_path.empty()) {
            std::ifstream df(display_path);
            std::string line;
            std::string w_str, h_str;
            while (std::getline(df, line)) {
                auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                std::string k = line.substr(0, eq);
                std::string v = line.substr(eq + 1);
                while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();

                if (k == "connector") info.connector_name = v;
                else if (k == "width") w_str = v;
                else if (k == "height") h_str = v;
                else if (k == "refresh_hz") info.refresh_rate = v + " Hz";
            }
            if (!w_str.empty() && !h_str.empty()) {
                info.resolution = w_str + "x" + h_str;
                info.connected = true;
            }
        }
    }

    // 2. Offline / Standalone Fallback: Discover via DRM/sysfs if compositor state not present
    if (!info.connected && fs::exists(base_drm)) {
        for (const auto& entry : fs::directory_iterator(base_drm)) {
            std::string name = entry.path().filename().string();
            // Match cardX-ConnectorName (e.g. card1-eDP-1, card0-Virtual-1, card0-HDMI-A-1)
            if (name.find("card") != std::string::npos && name.find('-') != std::string::npos) {
                fs::path status_path = entry.path() / "status";
                if (fs::exists(status_path)) {
                    std::ifstream sf(status_path);
                    std::string status;
                    if (sf >> status && status == "connected") {
                        auto dash = name.find('-');
                        info.connector_name = name.substr(dash + 1);
                        info.connected = true;

                        fs::path modes_path = entry.path() / "modes";
                        if (fs::exists(modes_path)) {
                            std::ifstream mf(modes_path);
                            std::string first_mode;
                            if (mf >> first_mode && !first_mode.empty()) {
                                info.resolution = first_mode;
                            }
                        }

                        // Parse refresh rate from connector binary EDID if available
                        fs::path edid_path = entry.path() / "edid";
                        if (fs::exists(edid_path)) {
                            std::ifstream ef(edid_path, std::ios::binary);
                            std::vector<uint8_t> edid_bytes((std::istreambuf_iterator<char>(ef)),
                                                             std::istreambuf_iterator<char>());
                            // EDID Detailed Timing Descriptor 1 starts at byte 54
                            if (edid_bytes.size() >= 72) {
                                uint32_t pclk_10khz = static_cast<uint32_t>(edid_bytes[54]) |
                                                      (static_cast<uint32_t>(edid_bytes[55]) << 8);
                                if (pclk_10khz > 0) {
                                    uint32_t ha = static_cast<uint32_t>(edid_bytes[56]) |
                                                  ((static_cast<uint32_t>(edid_bytes[58]) >> 4) << 8);
                                    uint32_t hblank = static_cast<uint32_t>(edid_bytes[57]) |
                                                      ((static_cast<uint32_t>(edid_bytes[58]) & 0x0F) << 8);
                                    uint32_t va = static_cast<uint32_t>(edid_bytes[59]) |
                                                  ((static_cast<uint32_t>(edid_bytes[61]) >> 4) << 8);
                                    uint32_t vblank = static_cast<uint32_t>(edid_bytes[60]) |
                                                      ((static_cast<uint32_t>(edid_bytes[61]) & 0x0F) << 8);
                                    uint32_t htotal = ha + hblank;
                                    uint32_t vtotal = va + vblank;
                                    if (htotal > 0 && vtotal > 0) {
                                        double edid_hz = (static_cast<double>(pclk_10khz) * 10000.0) /
                                                         (static_cast<double>(htotal) * vtotal);
                                        char hz_buf[32];
                                        std::snprintf(hz_buf, sizeof(hz_buf), "%.2f Hz", edid_hz);
                                        info.refresh_rate = hz_buf;
                                    }
                                }
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    // Format human-readable resolution: replace 'x' with ' × '
    std::string res_formatted = info.resolution;
    auto x_pos = res_formatted.find('x');
    if (x_pos != std::string::npos) {
        res_formatted.replace(x_pos, 1, " × ");
    }

    info.formatted_line = res_formatted + " @ " + info.refresh_rate + "  •  " + get_renderer_backend_string();
    return info;
}

} // namespace tinexus::hardware
