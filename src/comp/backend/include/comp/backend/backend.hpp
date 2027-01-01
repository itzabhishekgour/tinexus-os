// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_BACKEND_HPP
#define TINEXUS_COMP_BACKEND_HPP

#include <string>
#include <memory>
#include "comp/window/window_state.hpp"
#include "ipcd/protocol/display_protocol.hpp"

struct wl_display;

namespace tinexus::comp {

enum class BackendType {
    Headless,
    Wlroots,
    X11
};

class Backend {
public:
    virtual ~Backend() = default;

    virtual bool initialize() = 0;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual void blank_outputs_for_shutdown() noexcept {}
    virtual void reload_runtime_settings() noexcept {}
    virtual void shutdown() = 0;
    virtual void close_active_window() noexcept = 0;
    virtual bool try_close_active_window() noexcept { close_active_window(); return true; }
    virtual void sync_focus_for_workspace(uint32_t /*workspace_id*/) noexcept {}
    virtual void snap_active_window(SnapMode mode) noexcept {}
    virtual void maximize_active_window() noexcept {}
    virtual void restore_active_window() noexcept {}
    virtual void fullscreen_active_window() noexcept {}
    virtual void focus_app(const std::string& app_id) noexcept {}
    virtual void notify_app_launching(const std::string& app_id) noexcept {}
    virtual void notify_app_launching_on_workspace(const std::string& /*app_id*/, uint32_t /*target_workspace_id*/) noexcept {}
    virtual void cycle_focus(bool reverse = false) noexcept {}
    virtual void select_alttab_index(uint8_t /*index*/, bool /*commit*/) noexcept {}
    virtual bool restore_window_by_app_id(const std::string& app_id) noexcept { return false; }
    virtual bool minimize_window_by_app_id(const std::string& app_id) noexcept { return false; }
    virtual void show_desktop_minimize() noexcept {}
    virtual void show_desktop_restore() noexcept {}
    virtual bool move_window_to_workspace(uint64_t /*window_id*/, uint32_t /*target_workspace_id*/) noexcept { return false; }
    virtual bool close_window_by_id(uint64_t /*window_id*/) noexcept { return false; }
    virtual bool focus_window_by_id(uint64_t /*window_id*/) noexcept { return false; }
    virtual void fill_workspace_windows_payload(tinexus::ipcd::protocol::WorkspaceWindowsPayload& /*out*/) const noexcept {}
    virtual std::string get_thumb_shm_name() const noexcept { return {}; }
    virtual void refresh_window_thumbnails(bool /*force*/) noexcept {}
    virtual void set_preview_slots_shm_name(const std::string& /*shm_name*/) noexcept {}
    virtual void on_preview_client_ack(bool /*live_gpu_active*/, uint32_t /*session_id*/) noexcept {}
    virtual void on_shell_client_disconnected(uint32_t /*owner_pid*/) noexcept {}
    [[nodiscard]] virtual bool is_live_preview_gpu_active() const noexcept { return false; }
    virtual bool has_app(const std::string& app_id) const noexcept { return false; }
    virtual bool toggle_launcher() noexcept { return false; }
    virtual void update_dock_icon_position(const std::string& app_id, int32_t x, int32_t y,
                                           int32_t w, int32_t h) noexcept {}
    virtual void update_dock_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                         float corner_radius, bool visible) noexcept {}
    virtual void update_launcher_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                             float corner_radius, bool visible) noexcept {}
    virtual void update_shell_blur_opacity(float opacity, bool app_grid_active) noexcept {}
    virtual void update_surface_blur_regions(
        const tinexus::ipcd::protocol::SurfaceBlurRegionPayload& /*payload*/) noexcept {}
    virtual void synthesize_paste() noexcept {}
    virtual bool apply_display_config(const std::string& connector,
                                      int32_t width,
                                      int32_t height,
                                      int32_t refresh_mhz,
                                      float scale,
                                      bool vrr_enabled,
                                      bool night_light,
                                      uint8_t flags,
                                      uint16_t night_light_temp = 4000) noexcept {
        return false;
    }
    virtual bool apply_display_projection(uint8_t /*mode*/,
                                          const std::string& /*preferred_external*/ = {}) noexcept {
        return false;
    }
    virtual bool apply_display_layout(const tinexus::ipcd::protocol::DisplayLayoutApplyPayload& /*layout*/) noexcept {
        return false;
    }
    virtual bool keep_display_changes() noexcept { return false; }
    virtual bool revert_display_changes() noexcept { return false; }
    virtual bool identify_displays() noexcept { return false; }

    virtual struct wl_display* display() = 0;
    [[nodiscard]] virtual BackendType type() const noexcept = 0;

    // Session lock state — must be implemented by concrete backends
    virtual void set_locked(bool locked) noexcept = 0;
    [[nodiscard]] virtual bool is_locked() const noexcept = 0;
    [[nodiscard]] virtual bool is_greeter_mode() const noexcept { return false; }
    virtual bool request_lock() noexcept { return false; }

    // Test environment screendump & cursor automation
    virtual bool dump_screenshot(const std::string& path) { return false; }
    virtual bool dump_output_frame(const std::string& /*connector*/, const std::string& /*path*/) { return false; }
    virtual bool dump_layout_state(const std::string& /*path*/) { return false; }
    virtual bool move_window_for_test(const std::string& /*app_id*/, int32_t /*x*/, int32_t /*y*/) { return false; }
    virtual bool headless_add_output_for_test(uint32_t /*width*/, uint32_t /*height*/) { return false; }
    virtual bool headless_remove_output_for_test(const std::string& /*connector*/) { return false; }
    virtual void warp_cursor(double x, double y) {}
    virtual void simulate_click(uint32_t button, uint32_t state) {}
    virtual bool inject_key_for_test(uint32_t /*keycode*/, uint32_t /*state*/) { return false; }
};


// Factory function
std::unique_ptr<Backend> create_wlroots_backend(struct wl_display* display);

} // namespace tinexus::comp

#endif // TINEXUS_COMP_BACKEND_HPP
