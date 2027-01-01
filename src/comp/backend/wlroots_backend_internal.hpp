// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "comp/backend/backend.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include "common/DBusNames.hpp"
#include "common/DesktopEntryFilter.hpp"
#include "common/DesktopEntryResolver.hpp"
#include "common/DisplayUtils.hpp"
#include "common/GraphicsProbe.hpp"
#include "common/WindowThumbShm.hpp"
#include "common/WindowPreviewShm.hpp"
#include "comp/output/output.hpp"
#include "comp/output/output_manager.hpp"
#include "comp/output/display_config_store.hpp"
#include "comp/GestureLogic.hpp"
#include <array>
#include <atomic>
#include <deque>
#include <vector>
#include <memory>
#include <filesystem>
#include <fstream>
#include <sstream>

extern "C" {
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/util/log.h>
#include <wlr/types/wlr_shm.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/egl.h>
#include <drm_fourcc.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pixman.h>
#include <wlr/render/allocator.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#define namespace wl_namespace
#include <wlr/types/wlr_layer_shell_v1.h>
#define static
#include <wlr/types/wlr_scene.h>
#undef static
#include <wlr/types/wlr_xdg_shell.h>
#undef namespace
#include <wlr/xcursor.h>
#include <wlr/util/edges.h>
#include <xkbcommon/xkbcommon.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_foreign_registry.h>
#include <wlr/types/wlr_xdg_foreign_v2.h>
#include <wlr/xwayland/server.h>
#define class c_class
#include <wlr/xwayland/xwayland.h>
#undef class
#include <wlr/backend/libinput.h>
#include <wlr/types/wlr_switch.h>
#include <libinput.h>
}

#include "comp/LockStateMachine.hpp"
#include "comp/input/seat_manager.hpp"
#include "comp/input/shortcut_engine.hpp"
#include "comp/cursor/cursor_manager.hpp"
#include "comp/focus/focus_manager.hpp"
#include "comp/server/server.hpp"
#include "comp/window/window_state.hpp"
#include "comp/window/alttab_snapshot.hpp"
#include "comp/window/resize_hit_test.hpp"
#include "comp/window/decoration_manager.hpp"
#include "comp/window/decoration_assets.hpp"
#include "comp/animation/animation_manager.hpp"
#include "comp/animation/diffusion_geometry.hpp"
#include "comp/animation/launch_id.hpp"
#include "comp/render/frame_scheduler.hpp"
#include "comp/render/diffusion_gl_warp.hpp"
#include "comp/workspace/workspace_manager.hpp"
#include "comp/surface/blur_manager.hpp"
#include "comp/surface/surface_manager.hpp"
#include "common/AppId.hpp"
#include "common/AppearanceUtils.hpp"
#include "common/LockKeyState.hpp"
#include "common/SplashRenderer.hpp"
#include "common/TinexusLogo.hpp"
#include <linux/input-event-codes.h>
#include <unistd.h>
#include <cstdlib>
#include <cstdarg>
#include <csignal>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <systemd/sd-bus.h>
#include <systemd/sd-journal.h>
#include <systemd/sd-login.h>
#include <syslog.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <thread>
#include <utility>
#include <unordered_map>

namespace tinexus::comp {

using tinexus::common::get_canonical_app_id;
using tinexus::common::is_single_instance_app;

class WlrootsBackend : public Backend, public IWindowActionHandler, public IOutputCompositeDelegate {
public:
    explicit WlrootsBackend(struct wl_display* display);

    ~WlrootsBackend() override;

    static void ensure_own_logind_session_active() noexcept;

    bool initialize() override;

    bool start() override;

    void stop() override;

    void blank_outputs_for_shutdown() noexcept override;

    void shutdown() override;

    struct wl_display* display() override;

    BackendType type() const noexcept override;

    void sync_locked_flag() noexcept;

    void set_locked(bool locked) noexcept override;

    bool is_locked() const noexcept override;
    bool is_greeter_mode() const noexcept override;

    static void append_lock_log_file(log::Level lvl, std::string_view msg) noexcept;

    template <typename... Args>
    static void log_lock_ctl(log::Level lvl, std::format_string<Args...> fmt, Args&&... args) noexcept {
        std::string msg = std::format(fmt, std::forward<Args>(args)...);
        log::write_log(lvl, msg);
        const int prio = (lvl == log::Level::Error) ? LOG_ERR
                       : (lvl == log::Level::Warn)  ? LOG_WARNING : LOG_INFO;
        ::sd_journal_print(prio, "%s", msg.c_str());
        append_lock_log_file(lvl, msg);
    }

    static std::string canonicalize_exe_path(const std::string& p) noexcept;

    void resolve_lock_binary_path() noexcept;

    void update_lock_cover_geometry() noexcept;

    bool verify_lock_peer(int client_fd, pid_t& out_pid) const noexcept;

    struct LockCtlClientConn {
        int fd{-1};
        struct wl_event_source* src{nullptr};
        WlrootsBackend* backend{nullptr};
        std::string buf{};
        bool subscribed_keys{false};
    };

    void close_lock_ctl_client(LockCtlClientConn* conn) noexcept;

    static void send_lock_ctl_reply(int fd, std::string_view msg) noexcept;

    static int handle_lock_ctl_client_fd(int fd, uint32_t mask, void* data);

    static int handle_lock_ctl_accept(int listen_fd, uint32_t mask, void* data);

    void setup_lock_ctl_socket() noexcept;

    void clear_lock_process_monitors() noexcept;

    void finish_unlock_transition() noexcept;

    void schedule_lock_respawn(int delay_ms = 150) noexcept;

    void handle_lock_process_exited(pid_t pid, int status) noexcept;

    static int handle_lock_pidfd(int /*fd*/, uint32_t /*mask*/, void* data);

    static int handle_lock_reap_poll(void* data);

    static int handle_lock_respawn_timer(void* data);

    static int handle_lock_unlock_timeout(void* data);

    bool spawn_tracked_lock_client() noexcept;

    bool request_lock() noexcept override;

    void cleanup_lock_control() noexcept;

    // ── IOutputCompositeDelegate ──────────────────────────────────────────────
    void mark_all_outputs_overlay_dirty(bool schedule_frame = false);

    void mark_output_overlay_dirty(struct wlr_output* output, bool schedule_frame = false);

    void mark_layer_namespace_outputs_dirty(const char* ns_a, const char* ns_b, bool schedule_frame = true);

    void update_snap_preview(SnapMode new_snap, struct wlr_output* out);

    void query_output_composite_info(struct wlr_output* output,
                                     OutputCompositeInfo& out_info) override;

    struct wlr_scene* get_overlay_scene() const noexcept override;

    bool has_active_overlay_animations() const override;

    bool can_use_gpu_previews() const noexcept;

    // Two-sided handshake: GPU path is only considered active once compositor has opened
    // the SHM slot table AND shell has acknowledged switching to GPU preview mode.
    bool is_live_preview_gpu_active() const noexcept override;

    void log_preview_mode_status(const char* reason) const noexcept;

    void set_preview_slots_shm_name(const std::string& shm_name) noexcept override;

    void on_shell_client_disconnected(uint32_t owner_pid) noexcept override;

    void on_preview_client_ack(bool live_gpu_active, uint32_t session_id) noexcept override;

    void maybe_retry_gpu_preview_after_backoff(int64_t now_ms) noexcept;

    static void send_surface_tree_frame_done(struct wlr_surface* root, const struct timespec* now) noexcept;

    void render_output_lock_surfaces(struct wlr_output* output,
                                     struct wlr_render_pass* pass,
                                     int32_t fb_w,
                                     int32_t fb_h) override;

    bool render_output_live_previews(struct wlr_output* output,
                                     struct wlr_renderer* renderer,
                                     struct wlr_buffer* dst_buffer,
                                     const struct timespec& now) override;

    bool is_session_active() const noexcept override;

    void on_output_config_applied(struct wlr_output* output, uint8_t flags) override;

    void reset_global_anim_clock() noexcept override;

    bool step_global_animations(const struct timespec& now, double first_frame_dt) override;

    void step_overlay_animations(double dt) override;

    void update_dock_icon_position(const std::string& app_id,
                                   int32_t x, int32_t y, int32_t w, int32_t h) noexcept override;

    void update_dock_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                 float corner_radius, bool visible) noexcept override;

    void update_launcher_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                     float corner_radius, bool visible) noexcept override;

    void update_surface_blur_regions(
        const tinexus::ipcd::protocol::SurfaceBlurRegionPayload& payload) noexcept override;

    void update_shell_blur_opacity(float opacity, bool app_grid_active) noexcept override;

    std::string get_thumb_shm_name() const noexcept override;

    void refresh_window_thumbnails(bool force) noexcept override;


private:
    struct ToplevelWrapper;

    static bool is_xdg_surface_initialized(struct wlr_xdg_surface* base) noexcept;

    static uint32_t xdg_shell_version(struct wlr_xdg_toplevel* toplevel) noexcept;
    struct wl_display* m_display{nullptr};
    struct wlr_backend* m_wlr_backend{nullptr};
    struct wlr_renderer* m_wlr_renderer{nullptr};
    struct wlr_allocator* m_wlr_allocator{nullptr};
    struct wlr_compositor* m_wlr_compositor{nullptr};
    struct wlr_shm* m_wlr_shm{nullptr};
    struct wlr_data_device_manager* m_data_device_manager{nullptr};
    struct wlr_data_control_manager_v1* m_data_control_manager{nullptr};
    struct wlr_primary_selection_v1_device_manager* m_primary_selection_manager{nullptr};
    struct wlr_screencopy_manager_v1* m_screencopy_manager{nullptr};
    struct wlr_ext_image_copy_capture_manager_v1* m_ext_image_copy_capture_mgr{nullptr};
    struct wlr_ext_output_image_capture_source_manager_v1* m_ext_output_capture_src_mgr{nullptr};
    struct wlr_ext_foreign_toplevel_list_v1* m_ext_foreign_toplevel_list{nullptr};
    struct wlr_linux_dmabuf_v1* m_linux_dmabuf{nullptr};

    struct wlr_output_layout* m_output_layout{nullptr};
    struct wlr_seat* m_seat{nullptr};
    struct wlr_cursor* m_cursor{nullptr};
    static constexpr std::array<uint32_t, 6> kCursorSizeSteps{24, 30, 36, 48, 72, 96};
    std::array<struct wlr_xcursor_manager*, 6> m_cursor_size_mgrs{};
    struct wlr_xcursor_manager* m_cursor_mgr{nullptr};
    size_t m_cursor_size_idx{0};
    float m_cursor_scale{1.0f};
    std::string m_current_cursor_name{"default"};
    std::string m_applied_cursor_name{};
    size_t m_applied_cursor_size_idx{999};
    struct wlr_surface* m_applied_client_cursor{nullptr};
    bool m_applied_busy_cursor{false};
    struct wlr_surface* m_client_cursor_surface{nullptr};
    int32_t m_client_cursor_hx{0};
    int32_t m_client_cursor_hy{0};
    struct wl_listener m_request_cursor_listener{};
    struct wl_listener m_client_cursor_destroy_listener{};
    struct wl_event_source* m_cursor_shake_timer{nullptr};
    double m_shake_last_x{0.0};
    double m_shake_last_y{0.0};
    bool m_shake_has_prev{false};
    int m_shake_dir{0};
    double m_shake_seg_dist{0.0};
    double m_shake_seg_dy{0.0};
    double m_shake_opp_accum{0.0};
    int64_t m_shake_seg_start_ms{0};
    int64_t m_shake_last_motion_ms{0};
    std::deque<int64_t> m_shake_reversals;
    int64_t m_last_shake_ms{0};
    bool m_shake_magnify_target{false};

    struct PendingLaunch {
        std::string canonical_app_id;
        std::vector<std::string> aliases;
        int64_t deadline_ms{0};
        uint32_t target_workspace_id{0};
    };
    std::vector<PendingLaunch> m_pending_launches;

    struct PendingMaxDiffusion {
        uint64_t window_id{0};
        struct wlr_scene_tree* real_scene_tree{nullptr};
        struct wlr_output* out{nullptr};
        WorkArea wa{};
        WorkArea client_wa{};
        bool is_xwayland{false};
        int64_t deadline_ms{0};
    };
    std::unordered_map<uint64_t, PendingMaxDiffusion> m_pending_max_diffusions;
    struct wl_event_source* m_pending_max_diffusion_timer{nullptr};

    DiffusionGlWarpRenderer m_diffusion_gl_warp;

    struct DiffusionAnimState {
        uint64_t window_id{0};
        struct wlr_scene_tree* diffusion_tree{nullptr};
        struct wlr_buffer* snapshot_buf{nullptr};
        struct wlr_texture* snapshot_tex{nullptr};
        struct wlr_scene_buffer* warp_scene_buf{nullptr};
        struct wlr_scene_buffer* fade_scene_buf{nullptr};
        std::array<struct wlr_buffer*, 3> warp_buffers{nullptr, nullptr, nullptr};
        std::vector<struct wlr_scene_buffer*> strips;
        DiffusionRect win_rect{};
        DiffusionRect canvas_rect{};
        DiffusionPadding pad{};
        double logo_x{0.0};
        double logo_y{0.0};
        double neck_half_w{kDefaultDiffusionNeckHalfWidth};
        double output_w{0.0};
        double last_t{0.0};
        double snap_scale{1.0};
        int32_t snap_px_w{0};
        int32_t snap_px_h{0};
        int32_t warp_px_w{0};
        int32_t warp_px_h{0};
        size_t strip_count{kDefaultDiffusionStripCount};
        size_t mesh_rows{kDefaultDiffusionMeshRows};
        size_t warp_buf_idx{0};
        uint64_t frame_count{0};
        int64_t warp_us_sum{0};
        int64_t warp_us_max{0};
        struct wlr_scene_tree* real_scene_tree{nullptr};
        bool use_gl_warp{false};
        bool is_fade{false};
        bool is_xwayland{false};
        bool is_close{false};
        bool log_ticks{false};
        bool cleaned_up{false};
    };
    struct PendingCloseSnapshot {
        struct wlr_buffer* snapshot_buf{nullptr};
        struct wlr_scene_tree* parent_tree{nullptr};
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        double logo_x{0.0};
        double logo_y{0.0};
        double output_w{0.0};
        double snap_scale{1.0};
        int32_t snap_px_w{0};
        int32_t snap_px_h{0};
        bool is_xwayland{false};
        int64_t captured_ms{0};
    };
    std::unordered_map<uint64_t, std::unique_ptr<DiffusionAnimState>> m_active_diffusions;
    std::unordered_map<uint64_t, PendingCloseSnapshot> m_pending_close_snapshots;
    uint64_t m_next_close_diffusion_id{1};
    struct wl_event_source* m_launch_cursor_timer{nullptr};
    struct wl_event_source* m_paste_timer{nullptr};
    bool m_paste_pending{false};
    int m_paste_attempts{0};
    struct wlr_layer_shell_v1* m_layer_shell{nullptr};
    struct wlr_xdg_shell* m_xdg_shell{nullptr};
    struct wlr_xwayland* m_xwayland{nullptr};
    bool m_xwayland_is_ready{false};
    std::vector<struct wlr_box> m_last_xwayland_workareas;
    struct wl_listener m_xwayland_ready{};
    struct wl_listener m_xwayland_new_surface{};
    struct wl_listener m_xwayland_destroy{};
    struct wl_listener m_xwayland_server_start{};
    struct wl_listener m_xwayland_server_destroy{};

    struct wlr_scene* m_scene{nullptr};
    struct wlr_scene_output_layout* m_scene_output_layout{nullptr};
    // Overlay scene for composited glass layers (Dock, TopBar, Launcher, Lock)
    struct wlr_scene* m_overlay_scene{nullptr};
    struct wlr_scene_output_layout* m_overlay_scene_layout{nullptr};
    struct wlr_fractional_scale_manager_v1* m_fractional_scale_mgr{nullptr};
    struct wlr_presentation* m_presentation{nullptr};
    struct wlr_scene_tree* m_scene_tree_background{nullptr};
    struct wlr_scene_tree* m_scene_tree_bottom{nullptr};
    struct wlr_scene_tree* m_scene_tree_normal{nullptr};
    struct wlr_scene_tree* m_scene_tree_top{nullptr};
    struct wlr_scene_tree* m_scene_tree_popup{nullptr};
    struct wlr_scene_tree* m_scene_tree_fullscreen{nullptr};
    struct wlr_scene_tree* m_scene_tree_overlay{nullptr};
    struct wlr_scene_tree* m_drag_icons_tree{nullptr};
    struct wlr_foreign_toplevel_manager_v1* m_foreign_toplevel_mgr{nullptr};
    struct wlr_xdg_foreign_registry* m_foreign_registry{nullptr};
    struct wlr_xdg_foreign_v2* m_foreign_v2{nullptr};
    struct wlr_xdg_wm_dialog_v1* m_xdg_wm_dialog{nullptr};
    struct wl_listener m_xdg_new_dialog{};
    // Dynamic output-layout spanning background rect synchronized across hotplug/unplug
    struct wlr_scene_rect* m_bg_rect{nullptr};
    // Per-output KMS splash handover curtains held above m_scene->tree until greeter/shell maps.
    struct SplashCurtainEntry {
        struct wlr_scene_tree* tree{nullptr};
        struct wlr_scene_rect* bg_rect{nullptr};
        struct wlr_scene_buffer* logo_node{nullptr};
        struct wlr_buffer* logo_buf{nullptr};
        struct wlr_scene_buffer* spinner_node{nullptr};
        int32_t phys_w{0};
        int32_t phys_h{0};
        int32_t log_x{0};
        int32_t log_y{0};
        int32_t log_w{0};
        int32_t log_h{0};
        int32_t spinner_size{0};
        int32_t last_frame_idx{-1};
    };
    std::unordered_map<struct wlr_output*, SplashCurtainEntry> m_splash_curtains;
    std::unordered_map<int, std::vector<struct wlr_buffer*>> m_splash_spinner_cache;
    struct wl_event_source* m_splash_curtain_timer{nullptr};
    struct wl_event_source* m_splash_anim_timer{nullptr};
    bool m_splash_curtain_dismissed{false};
    bool m_splash_curtain_fading{false};
    bool m_splash_process_signaled{false};
    double m_splash_curtain_opacity{1.0};
    float m_splash_last_spinner_opacity{-1.0f};
    uint64_t m_splash_curtain_start_ms{0};
    uint64_t m_splash_curtain_last_step_ms{0};
    uint64_t m_splash_curtain_frame_count{0};
    uint64_t m_splash_curtain_sum_dt_ms{0};
    uint64_t m_splash_curtain_min_dt_ms{0};
    uint64_t m_splash_curtain_max_dt_ms{0};
    struct wl_event_source* m_idle_timer{nullptr};
    struct timespec m_last_input_time{0, 0};
    int32_t m_screen_timeout_min{5};
    int32_t m_sleep_after_min{15};
    int32_t m_power_profile_idx{1};
    bool m_lock_on_sleep{true};
    bool m_reduced_motion{false};
    bool m_dpms_blanked{false};
    bool m_sleep_triggered{false};
    uint32_t m_idle_tick_counter{0};
    std::filesystem::file_time_type m_last_settings_mtime{};
    bool m_has_settings_mtime{false};
    struct SwitchWrapper {
        struct wlr_switch* sw{nullptr};
        WlrootsBackend* backend{nullptr};
        struct wl_listener toggle{};
        struct wl_listener destroy{};
    };
    std::vector<std::unique_ptr<SwitchWrapper>> m_switches;
    bool m_shutting_down{false};
    std::shared_ptr<bool> m_alive_token{std::make_shared<bool>(true)};
    pid_t m_seatd_pid{-1};

    struct wl_listener m_new_output_listener{};
    struct wl_listener m_new_input_listener{};
    struct wl_listener m_cursor_motion_listener{};
    struct wl_listener m_cursor_motion_absolute_listener{};
    struct wl_listener m_cursor_button_listener{};
    struct wl_listener m_cursor_axis_listener{};
    struct wl_listener m_cursor_frame_listener{};
    struct wl_listener m_cursor_swipe_begin_listener{};
    struct wl_listener m_cursor_swipe_update_listener{};
    struct wl_listener m_cursor_swipe_end_listener{};
    struct wlr_pointer_gestures_v1* m_pointer_gestures{nullptr};
    enum class SwipeAxis : uint8_t { Undecided = 0, Horizontal = 1, Vertical = 2 };
    bool m_active_swipe_gesture{false};
    uint32_t m_swipe_fingers{0};
    SwipeAxis m_swipe_axis{SwipeAxis::Undecided};
    bool m_swipe_started_in_appgrid{false};
    bool m_swipe_vertical_triggered{false};
    bool m_swipe_ws_engaged{false};
    double m_swipe_accum_dx{0.0};
    double m_swipe_accum_dy{0.0};
    tinexus::comp::ShowDesktopSnapshot m_show_desktop{};
    struct wl_listener m_new_layer_surface_listener{};
    struct wl_listener m_new_xdg_surface_listener{};
    struct wl_listener m_new_xdg_popup_listener{};
    struct wl_listener m_request_set_selection_listener{};
    struct wl_listener m_request_set_primary_selection_listener{};
    struct wl_listener m_request_start_drag_listener{};
    struct wl_listener m_start_drag_listener{};
    struct wl_listener m_drag_destroy_listener{};
    bool m_drag_source_set_cursor{false};
    struct wlr_session* m_wlr_session{nullptr};
    struct wl_listener m_session_active_listener{};
    sd_bus* m_sys_bus{nullptr};
    sd_bus_slot* m_prepare_sleep_slot{nullptr};
    struct wl_event_source* m_sys_bus_src{nullptr};
    bool m_suppress_workspace_focus_sync{false};
    bool m_pending_wake_restore{false};
    uint8_t m_projection_mode{static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend)};
    std::string m_projection_external{}; // Target connector when projection_mode == Single (built-in or external)
    std::string m_primary_connector{};
    bool m_has_custom_positions{false};
    DisplayConfigStore m_display_store{};
    LegacyDisplaySettings m_legacy_display_settings{};
    DisplayLayoutProfile m_display_snapshot{};
    DisplayLayoutProfile m_display_pending_profile{};
    bool m_display_confirm_pending{false};
    uint8_t m_display_revert_secs{0};
    struct wl_event_source* m_display_revert_timer{nullptr};
    struct wl_event_source* m_display_identify_timer{nullptr};
    struct wlr_output_manager_v1* m_output_mgr{nullptr};
    struct wl_listener m_output_mgr_apply_listener{};
    struct wl_listener m_output_mgr_test_listener{};

    static bool is_builtin_connector(const struct wlr_output* o) noexcept;

    bool is_output_enabled_by_projection(const struct wlr_output* o) const noexcept;

    void layout_attach_output_at(struct wlr_output* o, int32_t x, int32_t y);

    void wake_outputs_from_sleep_or_dpms(const char* reason) noexcept;

    static int handle_sys_bus_fd(int /*fd*/, uint32_t /*mask*/, void* data);

    static int handle_prepare_for_sleep(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/);

    static void handle_session_active(struct wl_listener* listener, void* /*data*/);

    struct wlr_session_lock_manager_v1* m_session_lock_mgr{nullptr};
    struct wlr_session_lock_v1* m_current_lock{nullptr};
    struct wl_listener m_new_session_lock_listener{};
    struct wl_listener m_session_lock_new_surface_listener{};
    struct wl_listener m_session_lock_unlock_listener{};
    struct wl_listener m_session_lock_destroy_listener{};

    std::vector<std::unique_ptr<TinexusOutput>> m_outputs;
    std::unordered_map<std::string, WorkArea> m_last_logged_work_areas;
    struct XwaylandWrapper;
    struct XwaylandUnmanagedWrapper;
    ToplevelWrapper* m_active_toplevel{nullptr};
    XwaylandWrapper* m_active_xwayland{nullptr};
    XwaylandWrapper* m_grab_xwayland{nullptr};
    struct wlr_surface* m_lock_surface{nullptr};
    struct wl_listener m_lock_surface_destroy_listener{};

    void set_lock_surface(struct wlr_surface* surface) noexcept;

    struct KeyboardWrapper {
        struct wl_listener modifiers{};
        struct wl_listener key{};
        struct wl_listener destroy{};
        struct wlr_keyboard* keyboard{nullptr};
        WlrootsBackend* backend{nullptr};
        bool numpad_known{false};
        bool has_numpad{true};
    };
    std::vector<std::unique_ptr<KeyboardWrapper>> m_keyboards;
    struct wlr_keyboard* m_baseline_keyboard{nullptr};

    // Canonical seat lock-key state (synced across hotplug, multi-keyboard, VT switch, lock/unlock)
    tinexus::common::lockkeys::NumLockStartupPolicy m_num_lock_policy{
        tinexus::common::lockkeys::NumLockStartupPolicy::Last};
    bool m_num_lock_startup_initialized{false};
    bool m_caps_locked{false};
    bool m_num_locked{true};
    bool m_scroll_locked{false};
    bool m_has_numpad{true}; // conservative: if unsure, show "Num Lock is off"
    bool m_syncing_lock_mods{false};

    struct PointerWrapper {
        struct wl_listener destroy{};
        struct wlr_input_device* device;
        WlrootsBackend* backend;
    };
    std::vector<std::unique_ptr<PointerWrapper>> m_pointers;

    // Session lock state — when true, ALL global shortcuts are suppressed
    // and keyboard input goes exclusively to the lock client
    bool m_is_locked{false};
    bool m_greeter_mode{false};
    bool m_greeter_locked{false};
    bool m_ext_session_locked{false};
    size_t m_ext_lock_respawn_attempts{0};
    LockStateMachine m_lock_sm{};
    struct wlr_scene_rect* m_lock_cover_rect{nullptr};
    std::string m_lock_bin_path{};
    std::string m_lock_ctl_sock_path{};
    int m_lock_ctl_listen_fd{-1};
    struct wl_event_source* m_lock_ctl_listen_src{nullptr};
    int m_lock_pidfd{-1};
    struct wl_event_source* m_lock_pidfd_src{nullptr};
    struct wl_event_source* m_lock_reap_poll_timer{nullptr};
    struct wl_event_source* m_lock_respawn_timer{nullptr};
    struct wl_event_source* m_lock_unlock_timeout_timer{nullptr};
    std::vector<std::unique_ptr<LockCtlClientConn>> m_lock_ctl_clients{};
    bool m_dark_mode{true};
    bool m_super_tap_candidate{false};
    struct timespec m_last_global_anim_time{0, 0};

    // Tracks the Wayland socket name so child processes inherit WAYLAND_DISPLAY
    std::string m_wayland_socket{};

    enum class CursorMode { Passthrough, Move, Resize };
    CursorMode m_cursor_mode{CursorMode::Passthrough};
    ToplevelWrapper* m_grabbed_toplevel{nullptr};
    double m_grab_x{0.0};
    double m_grab_y{0.0};
    int m_grab_geo_x{0};
    int m_grab_geo_y{0};
    struct wlr_box m_grab_geobox{};
    uint32_t m_grab_edges{0};
    SnapMode m_pending_snap{SnapMode::None};

    // Dock icon geometry cache (keyed by canonical app_id)
    struct DockIconTarget { int32_t x{0}, y{0}, w{0}, h{0}; };
    std::unordered_map<std::string, DockIconTarget> m_dock_icons;
    bool    m_has_dock_blur_rect{false};
    bool    m_dock_blur_visible{false};
    int32_t m_dock_blur_x{0}, m_dock_blur_y{0}, m_dock_blur_w{0}, m_dock_blur_h{0};
    float   m_dock_blur_radius{22.0f};
    bool    m_has_launcher_blur_rect{false};
    bool    m_launcher_blur_visible{false};
    int32_t m_launcher_blur_x{0}, m_launcher_blur_y{0}, m_launcher_blur_w{0}, m_launcher_blur_h{0};
    float   m_launcher_blur_radius{28.0f};
    bool    m_shell_appgrid_blur_active{false};
    float   m_shell_appgrid_blur_opacity{1.0f};
    struct SurfaceBlurRect {
        int32_t x{0}, y{0}, w{0}, h{0};
        float   corner_radius{0.0f};
        float   opacity{1.0f};
    };
    struct SurfaceBlurState {
        bool visible{false};
        std::vector<SurfaceBlurRect> rects;
    };
    struct SurfaceBlurRegions {
        SurfaceBlurState active;
        SurfaceBlurState pending;
        bool has_active{false};
        bool has_pending{false};
    };
    std::unordered_map<std::string, SurfaceBlurRegions> m_surface_blur_regions;

    struct ThumbSlotEntry {
        uint32_t slot_index{0};
        uint32_t revision{0};
        int64_t  last_capture_ms{0};
        uint32_t last_surface_seq{0};
    };
    tinexus::common::shm::WindowThumbShmWriter m_thumb_shm;
    tinexus::common::shm::WindowPreviewShmReader m_preview_shm_reader;
    std::unordered_map<uint64_t, int64_t> m_preview_last_frame_done_ms;
    bool m_preview_shell_acked_gpu{false};
    bool m_live_preview_sw_fallback{false};
    bool m_preview_hq_filter{true};
    bool m_preview_timer_was_active{false};
    bool m_preview_timer_was_alttab{false};
    uint32_t m_preview_slow_frames{0};
    uint32_t m_preview_fast_frames{0};
    uint32_t m_preview_backoff_exp{0};
    int64_t m_preview_retry_after_ms{0};
    std::unordered_map<uint64_t, ThumbSlotEntry> m_thumb_slots;
    std::array<uint64_t, tinexus::common::shm::kMaxThumbSlots> m_thumb_slot_owners{};
    struct wlr_buffer* m_thumb_scratch_buf{nullptr};
    std::vector<uint8_t> m_thumb_pixel_buf;
    struct wl_event_source* m_thumb_timer{nullptr};
    struct wl_event_source* m_pending_close_timer{nullptr};
    struct wl_event_source* m_ws_windows_sync_timer{nullptr};
    bool m_ws_windows_sync_pending{false};
    uint64_t m_pending_close_window_id{0};
    bool m_thumb_slow_mode{false};
    size_t m_thumb_rr_cursor{0};
    uint32_t m_alttab_total_eligible{0};

    static int64_t monotonic_us_now() noexcept;

    static bool alttab_bench_enabled() noexcept;

    void cancel_pending_close() noexcept;

    struct WindowWrapperBase;

    WindowWrapperBase* find_wrapper_by_id(uint64_t win_id) const noexcept;

    void maybe_focus_pending_close_dialog(WindowWrapperBase* dialog_wrapper,
                                          struct wlr_xdg_toplevel* xdg_parent,
                                          struct wlr_xwayland_surface* xw_parent) noexcept;

    void schedule_workspace_windows_notify() noexcept;

    static int handle_ws_windows_sync_timer(void* data);

    static int handle_pending_close_timer(void* data);

    static int64_t monotonic_ms_now() noexcept;

    static bool is_dock_layer_namespace(const char* ns) noexcept;

    static bool is_transient_menu_namespace(const char* ns) noexcept;

    void dismiss_transient_layer_menus() noexcept;

    void sync_dock_layer_visibility() noexcept;

    uint32_t get_thumb_rev(uint64_t win_id) const noexcept;

    void release_window_thumbnail(uint64_t win_id) noexcept;

    void update_thumb_timer_state() noexcept;

    static int handle_thumb_timer(void* data);

    // Snap preview spring state (0=hidden → 1=fully shown)
    SpringState m_snap_preview_spring;
    SnapMode m_snap_preview_mode{SnapMode::None};
    struct wlr_output* m_snap_preview_output{nullptr};
    struct wl_listener m_snap_preview_output_destroy_listener{};

    void set_snap_preview_output(struct wlr_output* out) noexcept;
    bool m_snap_preview_visible{false};
    bool m_snap_preview_animating{false};
    uint32_t m_cascade_index{0};

    std::pair<int32_t, int32_t> compute_cascade_position(struct wlr_output* out,
                                                         int32_t win_w,
                                                         int32_t win_h,
                                                         uint32_t ws_id,
                                                         const void* self_ptr);

    static void scale_client_tree_recursive(struct wlr_scene_tree* tree, double scale_x, double scale_y, double opacity);

    static void apply_window_visual_transform_xy(struct wlr_scene_tree* scene_tree,
                                               TinexusWindowFrame* frame,
                                               double scale_x,
                                               double scale_y,
                                               double opacity);

    static void apply_window_visual_transform(struct wlr_scene_tree* scene_tree,
                                            TinexusWindowFrame* frame,
                                            double scale,
                                            double opacity);

    static void apply_geom_morph_visual(ToplevelWrapper* wrapper, const WindowBox& box, double opacity);

    static void apply_geom_morph_visual(XwaylandWrapper* wrapper, const WindowBox& box, double opacity);

    struct LayerSurfaceWrapper {
        struct wlr_layer_surface_v1* layer_surface{nullptr};
        struct wlr_scene_layer_surface_v1* scene_layer{nullptr};
        struct wlr_output* tracked_output{nullptr};
        struct wl_listener destroy{};
        struct wl_listener commit{};
        struct wl_listener map{};
        struct wl_listener unmap{};
        struct wl_listener output_destroy{};
        WlrootsBackend* backend{nullptr};
        uint32_t surface_id{0};
        int32_t last_exclusive_zone{-999};
        enum zwlr_layer_shell_v1_layer last_layer{ZWLR_LAYER_SHELL_V1_LAYER_TOP};
    };

    static void set_layer_surface_output(LayerSurfaceWrapper* w, struct wlr_output* out) noexcept;

    template <typename WrapperT>
    static void set_wrapper_assigned_output(WrapperT* w, struct wlr_output* out) noexcept {
        if (!w) return;
        if (w->tracked_assigned_output == out &&
            w->state_machine.geometry().assigned_output == out) {
            return;
        }
        if (w->assigned_output_destroy.link.next) {
            wl_list_remove(&w->assigned_output_destroy.link);
            w->assigned_output_destroy.link.next = nullptr;
        }
        w->tracked_assigned_output = out;
        w->state_machine.set_assigned_output(out);
        if (out) {
            w->assigned_output_destroy.notify = [](struct wl_listener* l, void*) {
                WrapperT* wrap = wl_container_of(l, wrap, assigned_output_destroy);
                if (wrap->assigned_output_destroy.link.next) {
                    wl_list_remove(&wrap->assigned_output_destroy.link);
                    wrap->assigned_output_destroy.link.next = nullptr;
                }
                wrap->tracked_assigned_output = nullptr;
                wrap->state_machine.set_assigned_output(nullptr);
            };
            wl_signal_add(&out->events.destroy, &w->assigned_output_destroy);
        }
    }

    struct wlr_scene_tree* scene_tree_for_layer(enum zwlr_layer_shell_v1_layer layer) const noexcept;

    enum class WrapperType : uint8_t { NativeToplevel, Xwayland };
    struct WindowWrapperBase {
        WrapperType wrapper_type{WrapperType::NativeToplevel};
        uint64_t stable_id{0};
        inline static std::atomic<uint64_t> s_next_stable_id{1};
        explicit WindowWrapperBase(WrapperType type)
            : wrapper_type(type)
            , stable_id(s_next_stable_id.fetch_add(1, std::memory_order_relaxed)) {}
        virtual ~WindowWrapperBase() = default;
    };

    struct ToplevelWrapper : public WindowWrapperBase {
        ToplevelWrapper() : WindowWrapperBase(WrapperType::NativeToplevel) {}
        struct wlr_xdg_toplevel* toplevel{nullptr};
        struct wlr_scene_tree* scene_tree{nullptr}; // scene node for rendering
        struct wl_listener map{};     // fires when surface first gains a buffer
        struct wl_listener unmap{};   // fires if surface unmaps without destroy
        struct wl_listener commit{};  // fires on every client commit (needed for initial configure in wlroots 0.19)
        struct wl_listener destroy{};
        struct wl_listener request_maximize{};
        struct wl_listener request_fullscreen{};
        struct wl_listener request_minimize{};
        struct wl_listener request_move{};
        struct wl_listener request_resize{};
        struct wl_listener set_app_id{};
        struct wl_listener set_title{};
        struct wl_listener set_parent{};
        struct wlr_xdg_dialog_v1* dialog{nullptr};
        struct wl_listener dialog_set_modal{};
        struct wl_listener dialog_destroy{};
        struct wlr_output* tracked_assigned_output{nullptr};
        struct wl_listener assigned_output_destroy{};
        WlrootsBackend* backend{nullptr};
        TinexusWindowFrame* frame{nullptr};
        uint32_t workspace_id{1};
        uint32_t restore_workspace_id{1};
        uint32_t surface_id{0};

        // Window states
        bool is_maximized{false};
        bool is_fullscreen{false};
        bool was_maximized_before_fullscreen{false};
        WindowStateMachine state_machine;

        // Saved geometry for restoring after maximize/fullscreen
        int32_t saved_x{50};
        int32_t saved_y{100};
        int32_t saved_width{800};
        int32_t saved_height{600};
        int32_t last_notified_w{0};
        int32_t last_notified_h{0};
        bool last_notified_max{false};

        // Fade out on close
        bool is_closing{false};
        bool close_diffusion_triggered{false};
        double opacity{1.0};
        std::chrono::steady_clock::time_point fade_start_time{};
        struct wl_event_source* fade_timer{nullptr};

        // Foreign toplevel management
        struct wlr_foreign_toplevel_handle_v1* foreign_handle{nullptr};
        struct wlr_ext_foreign_toplevel_handle_v1* ext_foreign_handle{nullptr};
        struct wl_listener foreign_request_maximize{};
        struct wl_listener foreign_request_minimize{};
        struct wl_listener foreign_request_activate{};
        struct wl_listener foreign_request_fullscreen{};
        struct wl_listener foreign_request_close{};
    };
    struct PopupWrapper {
        struct wlr_xdg_popup* popup{nullptr};
        struct wlr_scene_tree* scene_tree{nullptr};
        struct wl_listener commit{};
        struct wl_listener destroy{};
        struct wl_listener reposition{};
        WlrootsBackend* backend{nullptr};
    };

    static void safe_remove_listener(struct wl_listener& l) noexcept;

    struct XwaylandWrapper : public WindowWrapperBase {
        XwaylandWrapper() : WindowWrapperBase(WrapperType::Xwayland) {
            wl_list_init(&client_scene_tree_destroy.link);
        }
        struct wlr_xwayland_surface* xsurface{nullptr};
        struct wlr_scene_tree* scene_tree{nullptr};
        struct wlr_scene_tree* client_scene_tree{nullptr};
        struct wl_listener client_scene_tree_destroy{};
        struct wl_listener associate{};
        struct wl_listener dissociate{};
        struct wl_listener map{};
        struct wl_listener unmap{};
        struct wl_listener destroy{};
        struct wl_listener request_configure{};
        struct wl_listener request_move{};
        struct wl_listener request_resize{};
        struct wl_listener request_maximize{};
        struct wl_listener request_minimize{};
        struct wl_listener request_fullscreen{};
        struct wl_listener request_activate{};
        struct wl_listener set_title{};
        struct wl_listener set_class{};
        struct wlr_output* tracked_assigned_output{nullptr};
        struct wl_listener assigned_output_destroy{};
        WlrootsBackend* backend{nullptr};
        TinexusWindowFrame* frame{nullptr};
        uint32_t workspace_id{1};
        uint32_t restore_workspace_id{1};
        uint32_t surface_id{0};
        WindowStateMachine state_machine;
        bool is_maximized{false};
        bool is_fullscreen{false};
        bool was_maximized_before_fullscreen{false};
        int32_t saved_x{50};
        int32_t saved_y{100};
        int32_t saved_width{800};
        int32_t saved_height{600};
        int32_t last_notified_w{0};
        int32_t last_notified_h{0};
        bool last_notified_max{false};
        bool is_closing{false};
        bool close_diffusion_triggered{false};
        double opacity{1.0};

        // Foreign toplevel management
        struct wlr_foreign_toplevel_handle_v1* foreign_handle{nullptr};
        struct wlr_ext_foreign_toplevel_handle_v1* ext_foreign_handle{nullptr};
        struct wl_listener foreign_request_maximize{};
        struct wl_listener foreign_request_minimize{};
        struct wl_listener foreign_request_activate{};
        struct wl_listener foreign_request_fullscreen{};
        struct wl_listener foreign_request_close{};
    };

    struct XwaylandUnmanagedWrapper {
        XwaylandUnmanagedWrapper() {
            wl_list_init(&scene_tree_destroy.link);
        }
        struct wlr_xwayland_surface* xsurface{nullptr};
        struct wlr_scene_tree* scene_tree{nullptr};
        struct wl_listener scene_tree_destroy{};
        struct wl_listener associate{};
        struct wl_listener dissociate{};
        struct wl_listener map{};
        struct wl_listener unmap{};
        struct wl_listener destroy{};
        struct wl_listener request_configure{};
        struct wl_listener set_geometry{};
        WlrootsBackend* backend{nullptr};
    };

    std::vector<std::unique_ptr<ToplevelWrapper>> m_toplevels;
    std::vector<std::unique_ptr<XwaylandWrapper>> m_xwayland_surfaces;
    std::vector<std::unique_ptr<XwaylandUnmanagedWrapper>> m_xwayland_unmanaged;
    std::vector<WindowWrapperBase*> m_focus_mru;
    std::vector<WindowWrapperBase*> m_alttab_snapshot;
    size_t m_alttab_index{0};
    bool m_in_alttab{false};
    std::vector<LayerSurfaceWrapper*> m_layer_surfaces;
    std::vector<PopupWrapper*> m_popups;

    bool capture_window_thumbnail(WindowWrapperBase* base, bool force,
                                  int64_t min_interval_ms = 180,
                                  int64_t* out_duration_us = nullptr) noexcept;

    bool capture_alttab_thumbnails_budgeted(tinexus::ipcd::protocol::AltTabThumbRevsPayload& out_revs) noexcept;

    bool capture_all_eligible_thumbnails(bool force) noexcept;

    struct SessionLockSurfaceWrapper {
        SessionLockSurfaceWrapper() {
            wl_list_init(&scene_tree_destroy.link);
        }
        struct wlr_session_lock_surface_v1* lock_surface{nullptr};
        struct wlr_scene_tree* scene_tree{nullptr};
        struct wl_listener scene_tree_destroy{};
        struct wl_listener destroy{};
        struct wl_listener commit{};
        WlrootsBackend* backend{nullptr};
    };
    std::vector<std::unique_ptr<SessionLockSurfaceWrapper>> m_lock_surfaces;

    static void handle_new_session_lock(struct wl_listener* listener, void* data);

    static void handle_session_lock_new_surface(struct wl_listener* listener, void* data);

    static void handle_session_lock_unlock(struct wl_listener* listener, void* /*data*/);

    static void handle_session_lock_destroy(struct wl_listener* listener, void* /*data*/);

    struct wlr_output* resolve_output_for_layer_surface(struct wlr_layer_surface_v1* layer_surface = nullptr) const;

    static void handle_new_layer_surface(struct wl_listener* listener, void* data);

    ToplevelWrapper* find_toplevel_from_node(struct wlr_scene_node* node);

    XwaylandWrapper* find_xwayland_from_node(struct wlr_scene_node* node);

    struct wlr_output* get_output_for_xwayland(XwaylandWrapper* wrapper);

    static void write_user_runtime_env_atomic(const std::vector<std::string>& lines);

    static void clear_user_runtime_env_keys(const std::vector<std::string>& keys_to_drop);

    void propagate_display_env(const char* display_name);

    void touch_focus_mru(WindowWrapperBase* w) noexcept;

    void remove_focus_mru(WindowWrapperBase* w) noexcept;

    bool is_window_eligible_for_alttab(WindowWrapperBase* base) const noexcept;

    uint32_t resolve_wrapper_workspace_id(WindowWrapperBase* base) const noexcept;

    void focus_wrapper_any(WindowWrapperBase* base) noexcept;

    void activate_wrapper_common(WindowWrapperBase* base) noexcept;

    void broadcast_alttab_state(bool visible) noexcept;

    void cycle_focus(bool reverse = false) noexcept override;

    void select_alttab_index(uint8_t index, bool commit) noexcept override;

    void focus_xwayland(XwaylandWrapper* wrapper);

    void xwayland_set_minimized(XwaylandWrapper* wrapper, bool minimized,
                                bool focus_on_restore = true,
                                bool from_show_desktop = false,
                                bool suppress_fallback_focus = false);

    void set_layer_surfaces_enabled(bool enabled);

    ToplevelWrapper* find_wrapper_for_xdg_toplevel(const struct wlr_xdg_toplevel* t) const noexcept;

    static bool is_toplevel_mapped_live(const ToplevelWrapper* w) noexcept;

    static bool is_toplevel_modal(const ToplevelWrapper* w) noexcept;

    bool has_mapped_live_parent(const ToplevelWrapper* w) const noexcept;

    std::vector<ToplevelWrapper*> collect_descendants(const ToplevelWrapper* root,
                                                      bool modal_only,
                                                      bool include_minimized) const;

    ToplevelWrapper* find_blocking_modal_descendant(const ToplevelWrapper* root) const;

    ToplevelWrapper* find_root_ancestor(ToplevelWrapper* w) const noexcept;

    void raise_active_detached_diffusions() noexcept;

    void raise_family_above(ToplevelWrapper* anchor);

    static void detach_xdg_dialog(ToplevelWrapper* w) noexcept;

    void attach_xdg_dialog(ToplevelWrapper* w, struct wlr_xdg_dialog_v1* dlg) noexcept;

    static void handle_xdg_new_dialog(struct wl_listener* l, void* data);

    void focus_toplevel(ToplevelWrapper* wrapper);

    bool wrapper_matches_app_id(const WindowWrapperBase* base,
                                const std::string& app_id) const noexcept;

    WindowWrapperBase* find_best_window_by_app_id(const std::string& app_id) const noexcept;

    void focus_app(const std::string& app_id) noexcept override;

    bool has_app(const std::string& app_id) const noexcept override;

    bool restore_window_by_app_id(const std::string& app_id) noexcept override;

    WindowWrapperBase* find_window_by_stable_id(uint64_t id) const noexcept;

    static bool is_wrapper_minimized(const WindowWrapperBase* base) noexcept;

    static bool is_wrapper_fullscreen(const WindowWrapperBase* base) noexcept;

    bool is_wrapper_mapped_and_eligible(WindowWrapperBase* base, uint32_t active_ws) const noexcept;

    void show_desktop_minimize() noexcept override;

    void show_desktop_restore() noexcept override;

    bool minimize_window_by_app_id(const std::string& app_id) noexcept override;

    void fill_workspace_windows_payload(tinexus::ipcd::protocol::WorkspaceWindowsPayload& out) const noexcept override;

    bool move_window_to_workspace(uint64_t window_id, uint32_t target_workspace_id) noexcept override;

    bool close_window_by_id(uint64_t window_id) noexcept override;

    bool focus_window_by_id(uint64_t window_id) noexcept override;

    void snap_active_window(SnapMode mode) noexcept override;

    void maximize_active_window() noexcept override;

    void restore_active_window() noexcept override;

    void fullscreen_active_window() noexcept override;

    bool toggle_launcher() noexcept override;

    void warp_cursor(double x, double y) override;

    void simulate_click(uint32_t button, uint32_t state) override;

    bool dump_screenshot(const std::string& path) override;

    using OutputWorkAreaInfo = WorkArea;

    struct wlr_output* get_primary_output() const;

    struct wlr_output* get_preferred_spawn_output() const;

    void update_background_fill();

    struct TouchpadPreferences {
        bool tap_to_click{true};
        bool natural_scroll{true};
        bool disable_while_typing{true};
    };

    static TouchpadPreferences load_touchpad_preferences();

    static void configure_pointer_device(struct wlr_input_device* device);

    void schedule_all_outputs_frame() noexcept;

    static std::vector<uint8_t> extract_unpremultiplied_logo_rgba(int& out_w, int& out_h);

    static void signal_boot_splash_handover() noexcept;

    int compute_splash_frame_interval_ms() const noexcept;

    static int handle_splash_anim_timer(void* data);

    void ensure_splash_anim_timer() noexcept;

    static int handle_splash_failsafe_timeout(void* data);

    void remove_splash_curtain_for_output(struct wlr_output* wlr_out) noexcept;

    void destroy_splash_curtains() noexcept;

    std::vector<struct wlr_buffer*>* ensure_spinner_cache(int spinner_size);

    void ensure_splash_curtains();

    void dismiss_splash_curtain(const char* reason) noexcept;

    void reload_runtime_settings() noexcept override;

    static bool is_system_on_battery() noexcept;

    bool trigger_session_lock_if_enabled() noexcept;

    static bool request_logind_suspend() noexcept;

    void note_user_activity() noexcept;

    static int handle_idle_timer(void* data);

    void setup_switch(struct wlr_input_device* device);

    void update_workspace_viewport();

    void publish_display_telemetry() const;

    void finish_apply_display_config(struct wlr_output* target,
                                     bool vrr_enabled,
                                     bool night_light,
                                     uint16_t night_light_temp,
                                     bool ok) noexcept;

    bool apply_display_config(const std::string& connector,
                              int32_t width,
                              int32_t height,
                              int32_t refresh_mhz,
                              float scale,
                              bool vrr_enabled,
                              bool night_light,
                              uint8_t flags,
                              uint16_t night_light_temp = 4000) noexcept override;

    bool apply_display_projection(uint8_t mode,
                                  const std::string& preferred_external = {}) noexcept override {
        try {
            using tinexus::ipcd::protocol::DisplayProjectionMode;
            if (!m_output_layout || m_outputs.empty()) return false;
            bool was_legacy_builtin = false;
            DisplayProjectionMode norm_mode =
                tinexus::ipcd::protocol::normalize_projection_mode_value(mode, &was_legacy_builtin);
            if (m_outputs.size() <= 1) {
                norm_mode = DisplayProjectionMode::Extend;
            }
            mode = static_cast<uint8_t>(norm_mode);

            m_projection_mode = mode;
            m_projection_external = preferred_external;

            if (norm_mode == DisplayProjectionMode::Single) {
                auto connector_exists = [&](const std::string& name) {
                    if (name.empty()) return false;
                    for (const auto& o_ptr : m_outputs) {
                        if (o_ptr && o_ptr->get_wlr_output() && o_ptr->get_wlr_output()->name &&
                            name == o_ptr->get_wlr_output()->name) {
                            return true;
                        }
                    }
                    return false;
                };
                if (was_legacy_builtin) {
                    m_projection_external.clear();
                    for (const auto& o_ptr : m_outputs) {
                        if (o_ptr && o_ptr->get_wlr_output() && is_builtin_connector(o_ptr->get_wlr_output()) &&
                            o_ptr->get_wlr_output()->name) {
                            m_projection_external = o_ptr->get_wlr_output()->name;
                            break;
                        }
                    }
                    if (m_projection_external.empty() && m_outputs.front() &&
                        m_outputs.front()->get_wlr_output() && m_outputs.front()->get_wlr_output()->name) {
                        m_projection_external = m_outputs.front()->get_wlr_output()->name;
                    }
                } else if (!connector_exists(m_projection_external)) {
                    // Keep the currently sole-enabled output if present; otherwise prefer external, then first.
                    size_t enabled_cnt = 0;
                    std::string sole_enabled;
                    for (const auto& o_ptr : m_outputs) {
                        if (o_ptr && o_ptr->get_wlr_output() && o_ptr->get_wlr_output()->enabled &&
                            o_ptr->get_wlr_output()->name) {
                            sole_enabled = o_ptr->get_wlr_output()->name;
                            ++enabled_cnt;
                        }
                    }
                    if (enabled_cnt == 1) {
                        m_projection_external = sole_enabled;
                    } else {
                        m_projection_external.clear();
                        for (const auto& o_ptr : m_outputs) {
                            if (o_ptr && o_ptr->get_wlr_output() && !is_builtin_connector(o_ptr->get_wlr_output()) &&
                                o_ptr->get_wlr_output()->name) {
                                m_projection_external = o_ptr->get_wlr_output()->name;
                                break;
                            }
                        }
                        if (m_projection_external.empty() && m_outputs.front() &&
                            m_outputs.front()->get_wlr_output() && m_outputs.front()->get_wlr_output()->name) {
                            m_projection_external = m_outputs.front()->get_wlr_output()->name;
                        }
                    }
                }
            } else {
                m_projection_external.clear();
            }

            // Build ordered output list (built-in / primary first, external after)
            std::vector<TinexusOutput*> ordered;
            for (const auto& o_ptr : m_outputs) {
                if (o_ptr && o_ptr->get_wlr_output() && is_builtin_connector(o_ptr->get_wlr_output())) {
                    ordered.push_back(o_ptr.get());
                }
            }
            for (const auto& o_ptr : m_outputs) {
                if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                if (std::find(ordered.begin(), ordered.end(), o_ptr.get()) == ordered.end()) {
                    ordered.push_back(o_ptr.get());
                }
            }

            int32_t next_x = 0;
            TinexusOutput* mirror_src = nullptr;
            if (mode == 1 && !ordered.empty()) {
                struct wlr_output* prim_o = get_primary_output();
                for (TinexusOutput* op : ordered) {
                    if (op && op->get_wlr_output() == prim_o) { mirror_src = op; break; }
                }
                if (!mirror_src) mirror_src = ordered.front();
            }
            for (TinexusOutput* out_ptr : ordered) {
                struct wlr_output* o = out_ptr->get_wlr_output();
                const bool should_enable = is_output_enabled_by_projection(o);
                if (should_enable) {
                    if (!o->enabled) {
                        out_ptr->enable();
                    }
                    int32_t eff_w = 0, eff_h = 0;
                    wlr_output_effective_resolution(o, &eff_w, &eff_h);
                    if (eff_w <= 0) {
                        eff_w = o->width > 0 ? static_cast<int32_t>(std::lround(o->width / std::max(1.0f, o->scale))) : 1920;
                    }
                    const int32_t pos_x = (mode == 1) ? 0 : next_x;
                    layout_attach_output_at(o, pos_x, 0);
                    out_ptr->set_mirror_source((mode == 1 && out_ptr != mirror_src) ? mirror_src : nullptr);
                    if (mode != 1) {
                        next_x += eff_w;
                    }
                    out_ptr->invalidate_backdrop_cache();
                } else {
                    out_ptr->set_mirror_source(nullptr);
                    if (wlr_output_layout_get(m_output_layout, o)) {
                        wlr_output_layout_remove(m_output_layout, o);
                    }
                    if (o->enabled) {
                        out_ptr->disable();
                    }
                }
            }

            // Hard safety invariant: never leave all connected outputs disabled.
            bool any_enabled_after = false;
            for (TinexusOutput* out_ptr : ordered) {
                if (out_ptr && out_ptr->get_wlr_output() && out_ptr->get_wlr_output()->enabled) {
                    any_enabled_after = true;
                    break;
                }
            }
            if (!any_enabled_after && !ordered.empty() && ordered.front() && ordered.front()->get_wlr_output()) {
                TinexusOutput* safe = ordered.front();
                struct wlr_output* so = safe->get_wlr_output();
                log::warn("[DisplayProjection] Safety fallback: re-enabling '{}' so at least one display stays active",
                          so->name ? so->name : "unknown");
                safe->enable();
                layout_attach_output_at(so, 0, 0);
                m_projection_mode = static_cast<uint8_t>(DisplayProjectionMode::Extend);
                m_projection_external.clear();
            }

            struct wlr_output* primary = get_primary_output();
            if (primary) {
                for (auto* layer_w : m_layer_surfaces) {
                    if (!layer_w || !layer_w->layer_surface) continue;
                    if (!layer_w->layer_surface->output || !layer_w->layer_surface->output->enabled ||
                        !wlr_output_layout_get(m_output_layout, layer_w->layer_surface->output)) {
                        set_layer_surface_output(layer_w, primary);
                    }
                }
                for (TinexusOutput* out_ptr : ordered) {
                    if (out_ptr && out_ptr->get_wlr_output() && out_ptr->get_wlr_output()->enabled) {
                        rearrange_layers(out_ptr->get_wlr_output());
                    }
                }
                WorkArea wa = get_output_work_area(primary);
                OutputGeometry out_geom = get_output_geometry(primary);
                for (auto& top : m_toplevels) {
                    if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
                    struct wlr_output* assigned = static_cast<struct wlr_output*>(top->state_machine.geometry().assigned_output);
                    bool needs_rehome = !assigned || !assigned->enabled || !wlr_output_layout_get(m_output_layout, assigned);
                    if (mode == 1 && assigned && assigned != primary) {
                        needs_rehome = true;
                    }
                    if (needs_rehome) {
                        set_wrapper_assigned_output(top.get(), primary);
                        if (top->is_fullscreen) {
                            WindowBox fb = out_geom.full_box();
                            wlr_scene_node_set_position(&top->scene_tree->node, fb.x, fb.y);
                            if (is_xdg_surface_initialized(top->toplevel->base)) {
                                wlr_xdg_toplevel_set_size(top->toplevel, std::max(0, fb.width), std::max(0, fb.height));
                                wlr_xdg_surface_schedule_configure(top->toplevel->base);
                            }
                        } else if (top->is_maximized) {
                            wlr_scene_node_set_position(&top->scene_tree->node, wa.x, wa.y);
                            if (is_xdg_surface_initialized(top->toplevel->base)) {
                                wlr_xdg_toplevel_set_size(top->toplevel, std::max(0, wa.width), std::max(0, wa.height));
                                wlr_xdg_surface_schedule_configure(top->toplevel->base);
                            }
                            top->state_machine.update_work_area(wa);
                        } else if (wa.width > 0 && wa.height > 0) {
                            int32_t cw = std::max(100, top->toplevel->base->current.geometry.width);
                            int32_t ch = std::max(100, top->toplevel->base->current.geometry.height);
                            int32_t nx = std::clamp(top->scene_tree->node.x, wa.x, wa.x + std::max(0, wa.width - cw));
                            int32_t ny = std::clamp(top->scene_tree->node.y, wa.y, wa.y + std::max(0, wa.height - ch));
                            wlr_scene_node_set_position(&top->scene_tree->node, nx, ny);
                            top->state_machine.update_floating_geometry(nx, ny, cw, ch);
                        }
                        if (top->toplevel->base->surface) {
                            wlr_fractional_scale_v1_notify_scale(top->toplevel->base->surface, primary->scale);
                        }
                    }
                }
                for (auto& xw : m_xwayland_surfaces) {
                    if (!xw || !xw->xsurface || !xw->scene_tree) continue;
                    struct wlr_output* assigned = static_cast<struct wlr_output*>(xw->state_machine.geometry().assigned_output);
                    bool needs_rehome = !assigned || !assigned->enabled || !wlr_output_layout_get(m_output_layout, assigned);
                    if (needs_rehome && wa.width > 0 && wa.height > 0) {
                        set_wrapper_assigned_output(xw.get(), primary);
                        int32_t cw = xw->xsurface->width > 0 ? xw->xsurface->width : 800;
                        int32_t ch = xw->xsurface->height > 0 ? xw->xsurface->height : 600;
                        int32_t nx = std::clamp(xw->scene_tree->node.x, wa.x, wa.x + std::max(0, wa.width - cw));
                        int32_t ny = std::clamp(xw->scene_tree->node.y, wa.y, wa.y + std::max(0, wa.height - ch));
                        wlr_scene_node_set_position(&xw->scene_tree->node, nx, ny);
                        wlr_xwayland_surface_configure(xw->xsurface, nx, ny, cw, ch);
                    }
                }
                if (m_cursor) {
                    wlr_cursor_warp_closest(m_cursor, nullptr, m_cursor->x, m_cursor->y);
                }
            }

            update_background_fill();
            update_workspace_viewport();
            publish_display_telemetry();
            update_lock_cover_geometry();
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[DisplayProjection] Applied projection mode={} ({} connected outputs)",
                      static_cast<int>(m_projection_mode), m_outputs.size());
            return true;
        } catch (const std::exception& e) {
            log::warn("[DisplayProjection] Exception in apply_display_projection: {}", e.what());
            return false;
        } catch (...) {
            log::warn("[DisplayProjection] Unknown exception in apply_display_projection");
            return false;
        }
    }

    TinexusOutput* find_output_wrapper(const std::string& connector) const noexcept;

    DisplayLayoutProfile capture_current_layout_profile() const;

    void sync_output_manager_heads() const noexcept;

    static bool test_or_apply_output_mgr_config(WlrootsBackend* self,
                                                struct wlr_output_configuration_v1* cfg,
                                                bool test_only) noexcept;

    static void handle_output_mgr_test(struct wl_listener* listener, void* data);

    static void handle_output_mgr_apply(struct wl_listener* listener, void* data);

    bool apply_profile_immediate(const DisplayLayoutProfile& prof, std::string* err_out = nullptr) noexcept;

    static int handle_display_revert_timer(void* data);

    bool apply_display_layout(const tinexus::ipcd::protocol::DisplayLayoutApplyPayload& layout) noexcept override;

    bool keep_display_changes() noexcept override;

    bool revert_display_changes() noexcept override;

    static int handle_display_identify_timeout(void* data);

    bool identify_displays() noexcept override;

    void position_launcher_toplevel(ToplevelWrapper* wrapper, int32_t width_hint = 640);

    void unconstrain_popup(struct wlr_xdg_popup* popup) const;

    void restore_top_window_focus();

    void on_output_destroyed(TinexusOutput* dead_out);

    struct wlr_output* get_output_for_toplevel(ToplevelWrapper* wrapper) const;

    OutputGeometry get_output_geometry(struct wlr_output* out) const;

    WorkArea get_output_work_area(struct wlr_output* out) const;

    static WorkArea adjust_work_area_for_frame(const WorkArea& wa, bool has_frame) noexcept;

    void update_xwayland_workareas();

    void elevate_window_node(struct wlr_scene_tree* scene_tree);

    void restore_window_node(struct wlr_scene_tree* scene_tree, uint32_t workspace_id);

    bool has_exclusive_overlay_surface(struct wlr_surface* exclude = nullptr) const noexcept;

    static bool is_trusted_overlay_exclusive_client(pid_t pid) noexcept;
    void rearrange_layers(struct wlr_output* out);

    void recalculate_output_work_area(struct wlr_output* out);

    void setup_foreign_toplevel_for_native(ToplevelWrapper* wrapper);

    void setup_foreign_toplevel_for_xwayland(XwaylandWrapper* wrapper);

    void cleanup_foreign_toplevel_native(ToplevelWrapper* wrapper);

    void cleanup_foreign_toplevel_xwayland(XwaylandWrapper* wrapper);

    void toplevel_set_maximized(ToplevelWrapper* wrapper, bool maximize, bool animate = true);

    void xwayland_set_maximized(XwaylandWrapper* wrapper, bool maximize, bool animate = true);

    void xwayland_set_fullscreen(XwaylandWrapper* wrapper, bool fullscreen);

    void xwayland_set_snap(XwaylandWrapper* wrapper, SnapMode mode);

    void toplevel_set_snap(ToplevelWrapper* wrapper, SnapMode mode);

    void toplevel_restore_snap(ToplevelWrapper* wrapper, bool animate = true);

    void toplevel_set_minimized(ToplevelWrapper* wrapper, bool minimize,
                                bool sync_family = true,
                                bool focus_on_restore = true,
                                bool from_show_desktop = false,
                                bool suppress_fallback_focus = false);

    static void set_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy, void *user_data);

    static void apply_window_tree_opacity(ToplevelWrapper* wrapper, double opacity);

    void close_toplevel_with_fade(ToplevelWrapper* wrapper) noexcept;

    void close_xwayland_with_fade(XwaylandWrapper* wrapper) noexcept;

    void close_active_window() noexcept override;

    bool try_close_active_window() noexcept override;

    void sync_focus_for_workspace(uint32_t ws_id) noexcept override;

    SnapMode detect_snap_zone(double cx, double cy, struct wlr_output* out) const;

    void toplevel_set_fullscreen(ToplevelWrapper* wrapper, bool fullscreen);

    void begin_interactive_move(ToplevelWrapper* wrapper);

    void begin_interactive_resize(ToplevelWrapper* wrapper, uint32_t edges);

    static void handle_toplevel_request_move(struct wl_listener* listener, void* data);

    static void handle_toplevel_request_resize(struct wl_listener* listener, void* data);

    void begin_xwayland_interactive_move(XwaylandWrapper* wrapper);

    void begin_xwayland_interactive_resize(XwaylandWrapper* wrapper, uint32_t edges);

    // IWindowActionHandler implementation for TinexusDecorationManager
    void request_move(void* wrapper) override;

    void request_resize(void* wrapper, uint32_t edges) override;

    void request_maximize(void* wrapper, bool maximize) override;

    void request_minimize(void* wrapper, bool minimize) override;

    void request_close(void* wrapper) override;

    bool is_window_maximized(void* wrapper) const override;

    void on_decoration_mode_changed(struct wlr_xdg_toplevel* toplevel) override;

    void attach_ssd_frame(ToplevelWrapper* wrapper);

    void detach_ssd_frame(ToplevelWrapper* wrapper);

    void attach_xwayland_ssd_frame(XwaylandWrapper* wrapper);

    void detach_xwayland_ssd_frame(XwaylandWrapper* wrapper);

    void ensure_decoration_mode(ToplevelWrapper* wrapper);

    static void handle_toplevel_set_app_id(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_set_title(struct wl_listener* listener, void* /*data*/);

    static void handle_new_xdg_toplevel(struct wl_listener* listener, void* data);

    static void handle_popup_commit(struct wl_listener* listener, void* /*data*/);

    static void handle_popup_reposition(struct wl_listener* listener, void* /*data*/);

    static void handle_popup_destroy(struct wl_listener* listener, void* /*data*/);

    static void handle_new_xdg_popup(struct wl_listener* listener, void* data);

    static void handle_toplevel_map(struct wl_listener* listener, void* /*data*/);


    static void handle_toplevel_unmap(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_commit(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_set_parent(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_request_maximize(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_request_fullscreen(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_request_minimize(struct wl_listener* listener, void* /*data*/);

    static void handle_toplevel_destroy(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_server_start(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_server_destroy(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_destroy_event(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_ready(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_associate(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_dissociate(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_map(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_unmap(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_request_configure(struct wl_listener* listener, void* data);

    static void handle_xwayland_request_move(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_request_resize(struct wl_listener* listener, void* data);

    static void handle_xwayland_request_maximize(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_request_fullscreen(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_request_minimize(struct wl_listener* listener, void* data);

    static void handle_xwayland_request_activate(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_set_title(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_set_class(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_destroy(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_associate(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_dissociate(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_map(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_unmap(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_request_configure(struct wl_listener* listener, void* data);

    static void handle_unmanaged_set_geometry(struct wl_listener* listener, void* /*data*/);

    static void handle_unmanaged_destroy(struct wl_listener* listener, void* /*data*/);

    static void handle_xwayland_new_surface(struct wl_listener* listener, void* data);

    static void handle_new_output(struct wl_listener* listener, void* data);

    static void handle_new_input(struct wl_listener* listener, void* data);

    void init_lock_key_startup_state() noexcept;

    static std::pair<bool, bool> probe_device_numpad(struct wlr_input_device* device) noexcept;

    void recompute_has_numpad() noexcept;

    void read_keyboard_lock_mods(struct wlr_keyboard* kb,
                                 bool& out_caps, bool& out_num, bool& out_scroll) const noexcept;

    void apply_lock_state_to_keyboard(struct wlr_keyboard* kb, bool notify_seat) noexcept;

    void sync_all_keyboards_lock_state(struct wlr_keyboard* exclude_kb) noexcept;

    void broadcast_lock_key_state() noexcept;

    void setup_keyboard(struct wlr_input_device* device);

    static void handle_keyboard_modifiers(struct wl_listener* listener, void* data);

    static void handle_keyboard_key(struct wl_listener* listener, void* data);

    void setup_pointer(struct wlr_input_device* device);

    static void handle_pointer_destroy(struct wl_listener* listener, void* data);

    static void handle_keyboard_destroy(struct wl_listener* listener, void* data);

    struct wlr_xcursor_manager* active_cursor_mgr() const noexcept;

    static int64_t monotonic_ms() noexcept;

    void set_cursor_shape_xcursor(const char* name) noexcept;

    const char* resolve_busy_cursor_name() const noexcept;

    void invalidate_client_cursor() noexcept;

    bool is_surface_layer_shell(struct wlr_surface* surface) const noexcept;

    static std::string extract_canonical_launch_id_impl(const std::string& raw);

    void prune_expired_launches_locked(int64_t now_ms) noexcept;

    static int handle_paste_timer(void* data);

    void synthesize_paste() noexcept override;

    static int handle_launch_cursor_timer(void* data);

    void notify_app_launching_impl(const std::string& app_id, uint32_t target_workspace_id) noexcept;

    void notify_app_launching(const std::string& app_id) noexcept override;

    void notify_app_launching_on_workspace(const std::string& app_id, uint32_t target_workspace_id) noexcept override;

    [[nodiscard]] bool has_active_diffusion(uint64_t window_id) const noexcept;

    [[nodiscard]] bool has_pending_max_diffusion(uint64_t window_id) const noexcept;

    static int handle_pending_max_diffusion_timer(void* data);

    void defer_maximized_diffusion(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const WorkArea& wa,
        const WorkArea& client_wa,
        bool is_xwayland) noexcept;

    void maybe_trigger_pending_max_diffusion(uint64_t window_id, int32_t cur_w, int32_t cur_h, bool force_timeout) noexcept;

    [[nodiscard]] uint32_t take_pending_launch_workspace(const std::string& mapped_app_id) noexcept;

    [[nodiscard]] bool matches_pending_launch(const std::string& mapped_app_id) noexcept;

    [[nodiscard]] std::pair<double, double> compute_output_logo_anchor(struct wlr_output* out) const noexcept;

    static void collect_diffusion_scene_drawables(
        struct wlr_scene_tree* tree,
        int32_t offset_x,
        int32_t offset_y,
        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>>& out_items,
        bool ignore_root_enabled = false,
        bool include_unmapped_surfaces = false);

    static void get_scene_tree_max_buffer_size(
        struct wlr_scene_tree* tree,
        int32_t& out_w,
        int32_t& out_h) noexcept;

    struct wlr_buffer* capture_window_diffusion_snapshot(
        struct wlr_scene_tree* real_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        int32_t geom_x,
        int32_t geom_y,
        double output_scale,
        bool log_debug,
        bool fill_if_smaller,
        double& out_snap_scale,
        int32_t& out_px_w,
        int32_t& out_px_h,
        bool include_unmapped_surfaces = false,
        bool ignore_root_enabled = false) noexcept;

    bool init_strip_fallback_nodes(DiffusionAnimState& st) noexcept;

    void release_gl_warp_resources(DiffusionAnimState& st) noexcept;

    [[nodiscard]] size_t active_warp_diffusion_count() const noexcept;

    bool init_fade_node(DiffusionAnimState& st) noexcept;

    void apply_diffusion_frame_to_nodes(DiffusionAnimState& st, double t, double elapsed_ms) noexcept;

    static void count_scene_nodes_and_buffers(
        struct wlr_scene_tree* tree,
        size_t& out_nodes,
        size_t& out_buffers) noexcept;

    void cleanup_diffusion_state(uint64_t window_id, bool restore_real) noexcept;

    void cancel_all_diffusion_animations() noexcept;

    uint64_t make_close_diffusion_anim_id() noexcept;

    void prune_stale_pending_close_snapshots(int64_t now_ms) noexcept;

    void discard_pending_close_snapshot(uint64_t window_id) noexcept;

    [[nodiscard]] bool is_toplevel_eligible_for_close_diffusion(const ToplevelWrapper* wrapper) const noexcept;

    [[nodiscard]] bool is_xwayland_eligible_for_close_diffusion(const XwaylandWrapper* wrapper) const noexcept;

    bool compute_toplevel_diffusion_geometry(
        ToplevelWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad,
        int32_t& out_geom_x,
        int32_t& out_geom_y) noexcept;

    bool compute_xwayland_diffusion_geometry(
        XwaylandWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad) noexcept;

    void cache_pending_close_snapshot_for_toplevel(ToplevelWrapper* wrapper) noexcept;

    void cache_pending_close_snapshot_for_xwayland(XwaylandWrapper* wrapper) noexcept;

    bool start_diffusion_close_from_snapshot(
        struct wlr_buffer* snapshot_buf,
        struct wlr_scene_tree* parent_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        double logo_x,
        double logo_y,
        double output_w,
        double snap_scale,
        int32_t px_w,
        int32_t px_h,
        bool is_xwayland,
        double start_t) noexcept;

    void try_start_close_diffusion_for_toplevel(ToplevelWrapper* wrapper) noexcept;

    void try_start_close_diffusion_for_xwayland(XwaylandWrapper* wrapper) noexcept;

    void resolve_minimize_tray_anchor(
        const std::string& app_id,
        struct wlr_output* out,
        double& out_x,
        double& out_y,
        double& out_neck_half_w) const noexcept;

    bool start_diffusion_tray_from_snapshot(
        uint64_t anim_id,
        struct wlr_buffer* snapshot_buf,
        struct wlr_scene_tree* real_scene_tree,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        double anchor_x,
        double anchor_y,
        double neck_half_w,
        double output_w,
        double snap_scale,
        int32_t px_w,
        int32_t px_h,
        bool is_xwayland,
        bool is_minimize,
        double start_t) noexcept;

    bool try_start_tray_diffusion_for_toplevel(ToplevelWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept;

    bool try_start_tray_diffusion_for_xwayland(XwaylandWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept;

    bool init_gl_warp_resources(DiffusionAnimState& st) noexcept;

    bool start_diffusion_open_animation(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        int32_t geom_x,
        int32_t geom_y,
        bool is_xwayland,
        bool fill_if_smaller = false) noexcept;

    void clear_pending_launch_for_app(const std::string& mapped_app_id) noexcept;

    const char* resize_cursor_name_for_edges(uint32_t edges) const noexcept;

    void set_cursor_for_resize_edges(uint32_t edges) noexcept;

    void apply_active_cursor_visual() noexcept;

    const char* resolve_dnd_cursor_name() const noexcept;

    static void handle_seat_request_cursor(struct wl_listener* listener, void* data);

    static int handle_cursor_shake_timer(void* data);

    void update_cursor_shake_detector(double new_x, double new_y) noexcept;

    bool is_fullscreen_space_active_on_cursor(double cx, double cy) noexcept;

    bool is_point_blocked_by_overlay(double cx, double cy, bool skip_top_tree) const noexcept;

    bool is_node_occluding_non_window(struct wlr_scene_node* node) const noexcept;

    WindowWrapperBase* find_window_wrapper_from_node(struct wlr_scene_node* node) const noexcept;

    uint32_t detect_resize_edges(double cx, double cy, uint32_t active_ws,
                                 struct wlr_scene_node* topmost_node,
                                 WindowWrapperBase*& out_wrapper) const noexcept;

    static void handle_cursor_motion(struct wl_listener* listener, void* data);

    static void handle_cursor_motion_absolute(struct wl_listener* listener, void* data);

    /// Clamp window movement below TopBar and detect window-top or cursor-top snap zones uniformly.
    void resolve_move_drag(int raw_x, int raw_y, struct wlr_output* out,
                           int& out_x, int& out_y, SnapMode& out_snap) const;

    void process_cursor_motion(uint32_t time);

    static void handle_cursor_button(struct wl_listener* listener, void* data);

    static void handle_cursor_axis(struct wl_listener* listener, void* data);

    static void handle_cursor_frame(struct wl_listener* listener, void* data);

    static void handle_cursor_swipe_begin(struct wl_listener* listener, void* data);

    static void handle_cursor_swipe_update(struct wl_listener* listener, void* data);

    static void handle_cursor_swipe_end(struct wl_listener* listener, void* data);

    static void handle_request_set_selection(struct wl_listener* listener, void* data);

    static void handle_request_set_primary_selection(struct wl_listener* listener, void* data);

    static void handle_request_start_drag(struct wl_listener* listener, void* data);

    static void handle_start_drag(struct wl_listener* listener, void* data);
};

} // namespace tinexus::comp
