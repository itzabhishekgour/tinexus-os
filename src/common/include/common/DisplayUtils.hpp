// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>

namespace tinexus::hardware {

struct DisplayInfo {
    std::string connector_name{"unknown"};
    std::string resolution{"unknown"};
    std::string refresh_rate{"unknown"};
    std::string formatted_line;
    bool connected{false};
};

class DisplayUtils {
public:
    /**
     * @brief Discovers the primary connected DRM display and its native resolution from /sys/class/drm.
     */
    static DisplayInfo get_primary_display(const std::string& base_drm = "/sys/class/drm");

    /**
     * @brief Returns the dynamically queried compositor and wlroots version string.
     */
    static std::string get_compositor_version_string();

    /**
     * @brief Returns the active renderer display backend string (e.g. "OpenGL ES 2 (wlroots 0.19.2)").
     */
    static std::string get_renderer_backend_string();

    /**
     * @brief Sanitizes a raw GL_RENDERER / Mesa GPU string into a clean marketing name.
     */
    static std::string sanitize_gpu_name(const std::string& raw_renderer);

    /**
     * @brief Returns the clean hardware GPU name(s) for user-facing About / Settings views.
     */
    static std::string get_gpu_hardware_string();

    /**
     * @brief Reads PRETTY_NAME from /etc/os-release (falling back to build-time platform name + version).
     */
    static std::string get_os_pretty_name(const std::string& os_release_path = "/etc/os-release");
};

} // namespace tinexus::hardware
