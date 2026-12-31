// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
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

namespace {
static bool g_wlr_init_verbose = false;

void wlroots_log_callback(enum wlr_log_importance importance, const char *fmt, va_list args) {
    char buf[1024];
    va_list args_copy;
    va_copy(args_copy, args);
    vsnprintf(buf, sizeof(buf), fmt, args_copy);
    va_end(args_copy);

    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
    }

    switch (importance) {
        case WLR_ERROR:
            tinexus::log::error("[wlr] {}", buf);
            break;
        case WLR_INFO:
            tinexus::log::info("[wlr] {}", buf);
            break;
        case WLR_DEBUG:
        default:
            if (g_wlr_init_verbose) {
                tinexus::log::info("[wlr-init] {}", buf);
            } else {
                tinexus::log::debug("[wlr] {}", buf);
            }
            break;
    }
}
} // namespace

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

    void trigger_session_lock_if_enabled() noexcept;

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


void WlrootsBackend::write_user_runtime_env_atomic(const std::vector<std::string>& lines) {
        if (!tinexus::common::RuntimePaths::ensure_runtime_dir()) {
            return;
        }
        const std::string env_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
        const std::string tmp_path = env_path + ".tmp";
        int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0) return;

        std::string payload;
        for (const auto& l : lines) {
            payload += l;
            payload += '\n';
        }
        size_t written = 0;
        bool ok = true;
        while (written < payload.size()) {
            ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            written += static_cast<size_t>(n);
        }
        if (ok) {
            ::fchmod(fd, 0600);
            ::fsync(fd);
        }
        ::close(fd);
        std::error_code ec;
        if (ok) {
            std::filesystem::rename(tmp_path, env_path, ec);
            if (ec) {
                std::filesystem::remove(tmp_path, ec);
            }
        } else {
            std::filesystem::remove(tmp_path, ec);
        }
    }

void WlrootsBackend::clear_user_runtime_env_keys(const std::vector<std::string>& keys_to_drop) {
        const std::string env_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
        std::error_code ec;
        if (!std::filesystem::exists(env_path, ec)) return;
        std::vector<std::string> lines;
        std::ifstream in(env_path);
        if (!in.is_open()) return;
        std::string line;
        bool changed = false;
        while (std::getline(in, line)) {
            bool drop = false;
            for (const auto& k : keys_to_drop) {
                if (line.rfind(k + "=", 0) == 0) {
                    drop = true;
                    changed = true;
                    break;
                }
            }
            if (!drop) lines.push_back(line);
        }
        in.close();
        if (changed) {
            write_user_runtime_env_atomic(lines);
        }
    }

void WlrootsBackend::propagate_display_env(const char* display_name) {
        if (!display_name || !*display_name) return;
        setenv("DISPLAY", display_name, 1);
        log::info("[XWayland] DISPLAY set to '{}' in compositor process.", display_name);

        // 1. Atomically update per-user $XDG_RUNTIME_DIR/tinexus/env (mode 0600)
        try {
            tinexus::common::RuntimePaths::ensure_runtime_dir();
            const std::string user_env = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
            std::vector<std::string> lines;
            std::ifstream in(user_env);
            if (in.is_open()) {
                std::string line;
                while (std::getline(in, line)) {
                    if (line.rfind("DISPLAY=", 0) != 0) {
                        lines.push_back(line);
                    }
                }
                in.close();
            }
            lines.push_back(std::string("DISPLAY=") + display_name);
            write_user_runtime_env_atomic(lines);
            log::info("[XWayland] Propagated DISPLAY='{}' to {}", display_name, user_env);
        } catch (const std::exception& e) {
            log::warn("[XWayland] Failed to write DISPLAY to user runtime env: {}", e.what());
        }

        // 2. Propagate to systemd user manager via sd_bus SetEnvironment
        sd_bus* bus = nullptr;
        int r = sd_bus_open_user(&bus);
        if (r >= 0 && bus) {
            sd_bus_message* m = nullptr;
            r = sd_bus_message_new_method_call(
                bus, &m,
                "org.freedesktop.systemd1",
                "/org/freedesktop/systemd1",
                "org.freedesktop.systemd1.Manager",
                "SetEnvironment");
            if (r >= 0 && m) {
                r = sd_bus_message_open_container(m, 'a', "s");
                if (r >= 0) {
                    std::string disp_entry = std::string("DISPLAY=") + display_name;
                    sd_bus_message_append(m, "s", disp_entry.c_str());
                    sd_bus_message_close_container(m);
                    sd_bus_error error = SD_BUS_ERROR_NULL;
                    r = sd_bus_call(bus, m, 0, &error, nullptr);
                    if (r < 0) {
                        log::warn("[XWayland] sd_bus SetEnvironment error: {}",
                                  error.message ? error.message : "unknown");
                    } else {
                        log::info("[XWayland] Successfully set DISPLAY in systemd user manager via sd_bus.");
                    }
                    sd_bus_error_free(&error);
                }
                sd_bus_message_unref(m);
            }
            sd_bus_unref(bus);
        } else {
            log::warn("[XWayland] sd_bus_open_user returned {} (user session bus not available)", r);
        }
    }

void WlrootsBackend::warp_cursor(double x, double y) {
        if (m_cursor) {
            wlr_cursor_warp(m_cursor, nullptr, x, y);
            process_cursor_motion(0);
            log::info("[Cursor] Warped cursor to ({}, {})", x, y);
        }
    }

void WlrootsBackend::simulate_click(uint32_t button, uint32_t state) {
        if (m_cursor) {
            struct wlr_pointer_button_event ev{};
            ev.time_msec = 0;
            ev.button = button;
            ev.state = static_cast<enum wl_pointer_button_state>(state);
            handle_cursor_button(&m_cursor_button_listener, &ev);
        }
    }

bool WlrootsBackend::dump_screenshot(const std::string& path) {
        if (m_outputs.empty()) {
            log::error("[Backend] No outputs available for screenshot");
            return false;
        }
        auto* out = m_outputs.front()->get_wlr_output();
        if (!out) {
            log::error("[Backend] Output pointer is null");
            return false;
        }

        struct wlr_scene_output* scene_output = wlr_scene_get_scene_output(m_scene, out);
        if (!scene_output) {
            log::error("[Backend] Scene output pointer is null");
            return false;
        }

        struct wlr_output_state state;
        wlr_output_state_init(&state);
        if (!wlr_scene_output_build_state(scene_output, &state, nullptr)) {
            log::error("[Backend] Failed to build scene output state");
            wlr_output_state_finish(&state);
            return false;
        }

        if (!state.buffer) {
            log::error("[Backend] Output state buffer is null after build_state");
            wlr_output_state_finish(&state);
            return false;
        }

        int w = out->width;
        int h = out->height;
        const uint8_t* raw_pixels = nullptr;
        size_t stride_bytes = 0;
        bool need_end_access = false;

        if (m_wlr_renderer && wlr_renderer_is_pixman(m_wlr_renderer)) {
            pixman_image_t* img = wlr_pixman_renderer_get_buffer_image(m_wlr_renderer, state.buffer);
            if (img) {
                raw_pixels = reinterpret_cast<const uint8_t*>(pixman_image_get_data(img));
                w = pixman_image_get_width(img);
                h = pixman_image_get_height(img);
                stride_bytes = static_cast<size_t>(pixman_image_get_stride(img));
                log::info("[Backend] Captured screenshot via pixman image: {}x{}, stride={}", w, h, stride_bytes);
            }
        }

        if (!raw_pixels) {
            void* data = nullptr;
            uint32_t fmt = 0;
            size_t s = 0;
            if (wlr_buffer_begin_data_ptr_access(state.buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &fmt, &s)) {
                raw_pixels = static_cast<const uint8_t*>(data);
                stride_bytes = s;
                w = state.buffer->width;
                h = state.buffer->height;
                need_end_access = true;
                log::info("[Backend] Captured screenshot via data ptr: {}x{}, stride={}", w, h, stride_bytes);
            }
        }

        if (!raw_pixels) {
            log::error("[Backend] Failed to obtain raw pixel pointer for screenshot");
            wlr_output_state_finish(&state);
            return false;
        }

        std::ofstream ppm(path, std::ios::binary);
        if (!ppm.is_open()) {
            log::error("[Backend] Failed to open '{}' for writing screenshot", path);
            if (need_end_access) wlr_buffer_end_data_ptr_access(state.buffer);
            wlr_output_state_finish(&state);
            return false;
        }

        ppm << "P6\n" << w << " " << h << "\n255\n";
        for (int y = 0; y < h; ++y) {
            const uint32_t* row = reinterpret_cast<const uint32_t*>(raw_pixels + (y * stride_bytes));
            for (int x = 0; x < w; ++x) {
                uint32_t px = row[x];
                uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFF);
                uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFF);
                uint8_t b = static_cast<uint8_t>(px & 0xFF);
                ppm.put(static_cast<char>(r));
                ppm.put(static_cast<char>(g));
                ppm.put(static_cast<char>(b));
            }
        }
        ppm.close();

        if (need_end_access) {
            wlr_buffer_end_data_ptr_access(state.buffer);
        }

        wlr_output_commit_state(out, &state);
        wlr_output_state_finish(&state);

        log::info("[Backend] Successfully saved screenshot to '{}' ({}x{})", path, w, h);
        return true;
    }

WlrootsBackend::TouchpadPreferences WlrootsBackend::load_touchpad_preferences() {
        TouchpadPreferences prefs;
        std::vector<std::filesystem::path> candidates;
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
            candidates.emplace_back(std::filesystem::path(xdg) / "tinexus" / "settings.toml");
        }
        if (const char* home = std::getenv("HOME"); home && *home) {
            candidates.emplace_back(std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml");
        }
        candidates.emplace_back("/etc/tinexus/settings.toml");

        auto parse_bool = [](const std::string& val, bool& out) {
            if (val == "true" || val == "1" || val == "yes") {
                out = true;
                return true;
            }
            if (val == "false" || val == "0" || val == "no") {
                out = false;
                return true;
            }
            return false;
        };

        for (const auto& path : candidates) {
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) continue;
            std::ifstream in(path);
            if (!in.is_open()) continue;
            std::string line;
            while (std::getline(in, line)) {
                const auto hash = line.find('#');
                if (hash != std::string::npos) line.erase(hash);
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                auto trim = [](std::string s) {
                    const size_t a = s.find_first_not_of(" \t\r\n");
                    if (a == std::string::npos) return std::string{};
                    const size_t b = s.find_last_not_of(" \t\r\n");
                    return s.substr(a, b - a + 1);
                };
                const std::string key = trim(line.substr(0, eq));
                const std::string val = trim(line.substr(eq + 1));
                if (key == "tap_to_click") {
                    parse_bool(val, prefs.tap_to_click);
                } else if (key == "natural_scroll") {
                    parse_bool(val, prefs.natural_scroll);
                } else if (key == "disable_while_typing") {
                    parse_bool(val, prefs.disable_while_typing);
                }
            }
            break;
        }
        return prefs;
    }

void WlrootsBackend::configure_pointer_device(struct wlr_input_device* device) {
        if (!device || !wlr_input_device_is_libinput(device)) {
            return;
        }
        struct libinput_device* li_dev = wlr_libinput_get_device_handle(device);
        if (!li_dev) {
            return;
        }
        const int finger_count = libinput_device_config_tap_get_finger_count(li_dev);
        if (finger_count <= 0) {
            return; // External mice and trackballs are left untouched.
        }

        const TouchpadPreferences prefs = load_touchpad_preferences();
        const enum libinput_config_status tap_st = libinput_device_config_tap_set_enabled(
            li_dev, prefs.tap_to_click ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
        const enum libinput_config_status map_st = libinput_device_config_tap_set_button_map(
            li_dev, LIBINPUT_CONFIG_TAP_MAP_LRM);
        const enum libinput_config_status drag_st = libinput_device_config_tap_set_drag_enabled(
            li_dev, LIBINPUT_CONFIG_DRAG_ENABLED);

        bool nat_applied = false;
        if (libinput_device_config_scroll_has_natural_scroll(li_dev)) {
            const enum libinput_config_status nat_st =
                libinput_device_config_scroll_set_natural_scroll_enabled(li_dev, prefs.natural_scroll ? 1 : 0);
            nat_applied = (nat_st == LIBINPUT_CONFIG_STATUS_SUCCESS);
        }

        const bool dwt_avail = libinput_device_config_dwt_is_available(li_dev) != 0;
        enum libinput_config_status dwt_st = LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
        if (dwt_avail) {
            dwt_st = libinput_device_config_dwt_set_enabled(
                li_dev, prefs.disable_while_typing ? LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED);
        }

        const char* dev_name = libinput_device_get_name(li_dev);
        log::info("[Input] Touchpad '{}' ({} fingers): tap={} (status={}), map=LRM (status={}), drag=enabled (status={}), natural_scroll={} (applied={}), dwt={} (avail={}, status={})",
                  dev_name ? dev_name : "unknown",
                  finger_count,
                  prefs.tap_to_click ? "enabled" : "disabled",
                  static_cast<int>(tap_st),
                  static_cast<int>(map_st),
                  static_cast<int>(drag_st),
                  prefs.natural_scroll ? "enabled" : "disabled",
                  nat_applied ? "yes" : "no",
                  prefs.disable_while_typing ? "enabled" : "disabled",
                  dwt_avail ? "yes" : "no",
                  static_cast<int>(dwt_st));
    }

void WlrootsBackend::setup_foreign_toplevel_for_native(ToplevelWrapper* wrapper) {
        if (!wrapper) return;
        if (m_ext_foreign_toplevel_list && !wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->toplevel ? wrapper->toplevel->title : nullptr;
            ext_st.app_id = wrapper->toplevel ? wrapper->toplevel->app_id : nullptr;
            wrapper->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(m_ext_foreign_toplevel_list, &ext_st);
        }
        if (!m_foreign_toplevel_mgr || wrapper->foreign_handle) return;
        wrapper->foreign_handle = wlr_foreign_toplevel_handle_v1_create(m_foreign_toplevel_mgr);
        if (!wrapper->foreign_handle) return;

        if (wrapper->toplevel->title) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->toplevel->title);
        }
        if (wrapper->toplevel->app_id) {
            wlr_foreign_toplevel_handle_v1_set_app_id(wrapper->foreign_handle, wrapper->toplevel->app_id);
        }

        struct wlr_output* out = get_output_for_toplevel(wrapper);
        if (out) {
            wlr_foreign_toplevel_handle_v1_output_enter(wrapper->foreign_handle, out);
        }

        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, wrapper->is_maximized);
        wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, wrapper->is_fullscreen);
        wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle,
            wrapper->state_machine.state() == WindowState::Minimized);
        wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, m_active_toplevel == wrapper);

        wrapper->foreign_request_maximize.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_maximize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_maximized_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_maximized(w, ev ? ev->maximized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_maximize, &wrapper->foreign_request_maximize);

        wrapper->foreign_request_minimize.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_minimize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_minimized_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_minimized(w, ev ? ev->minimized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_minimize, &wrapper->foreign_request_minimize);

        wrapper->foreign_request_activate.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_activate);
            if (w && w->backend) w->backend->activate_wrapper_common(w);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_activate, &wrapper->foreign_request_activate);

        wrapper->foreign_request_fullscreen.notify = [](struct wl_listener* l, void* data) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_fullscreen);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data);
            if (w && w->backend) w->backend->toplevel_set_fullscreen(w, ev ? ev->fullscreen : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_fullscreen, &wrapper->foreign_request_fullscreen);

        wrapper->foreign_request_close.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* w = wl_container_of(l, w, foreign_request_close);
            if (!w || !w->toplevel || !w->backend) return;
            if (ToplevelWrapper* modal = w->backend->find_blocking_modal_descendant(w)) {
                log::info("[XDGDialog] Blocked foreign close request on parent with active modal child");
                w->backend->focus_toplevel(modal);
                return;
            }
            wlr_xdg_toplevel_send_close(w->toplevel);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_close, &wrapper->foreign_request_close);
    }

void WlrootsBackend::setup_foreign_toplevel_for_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper) return;
        if (m_ext_foreign_toplevel_list && !wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->xsurface ? wrapper->xsurface->title : nullptr;
            ext_st.app_id = wrapper->xsurface ? wrapper->xsurface->c_class : nullptr;
            wrapper->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(m_ext_foreign_toplevel_list, &ext_st);
        }
        if (!m_foreign_toplevel_mgr || wrapper->foreign_handle) return;
        wrapper->foreign_handle = wlr_foreign_toplevel_handle_v1_create(m_foreign_toplevel_mgr);
        if (!wrapper->foreign_handle) return;

        if (wrapper->xsurface->title) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->xsurface->title);
        }
        if (wrapper->xsurface->c_class) {
            wlr_foreign_toplevel_handle_v1_set_app_id(wrapper->foreign_handle, wrapper->xsurface->c_class);
        }

        struct wlr_output* out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
        if (out) {
            wlr_foreign_toplevel_handle_v1_output_enter(wrapper->foreign_handle, out);
        }

        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, wrapper->is_maximized);
        wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, wrapper->is_fullscreen);
        wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle,
            wrapper->state_machine.state() == WindowState::Minimized);
        wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, m_active_xwayland == wrapper);

        wrapper->foreign_request_maximize.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_maximize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_maximized_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_maximized(w, ev ? ev->maximized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_maximize, &wrapper->foreign_request_maximize);

        wrapper->foreign_request_minimize.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_minimize);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_minimized_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_minimized(w, ev ? ev->minimized : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_minimize, &wrapper->foreign_request_minimize);

        wrapper->foreign_request_activate.notify = [](struct wl_listener* l, void* /*data*/) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_activate);
            if (w && w->backend) w->backend->activate_wrapper_common(w);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_activate, &wrapper->foreign_request_activate);

        wrapper->foreign_request_fullscreen.notify = [](struct wl_listener* l, void* data) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_fullscreen);
            auto* ev = static_cast<struct wlr_foreign_toplevel_handle_v1_fullscreen_event*>(data);
            if (w && w->backend) w->backend->xwayland_set_fullscreen(w, ev ? ev->fullscreen : true);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_fullscreen, &wrapper->foreign_request_fullscreen);

        wrapper->foreign_request_close.notify = [](struct wl_listener* l, void* /*data*/) {
            XwaylandWrapper* w = wl_container_of(l, w, foreign_request_close);
            if (w && w->xsurface) wlr_xwayland_surface_close(w->xsurface);
        };
        wl_signal_add(&wrapper->foreign_handle->events.request_close, &wrapper->foreign_request_close);
    }

void WlrootsBackend::cleanup_foreign_toplevel_native(ToplevelWrapper* wrapper) {
        if (!wrapper) return;
        if (wrapper->ext_foreign_handle) {
            wlr_ext_foreign_toplevel_handle_v1_destroy(wrapper->ext_foreign_handle);
            wrapper->ext_foreign_handle = nullptr;
        }
        if (!wrapper->foreign_handle) return;
        if (wrapper->foreign_request_maximize.link.next) { wl_list_remove(&wrapper->foreign_request_maximize.link); wrapper->foreign_request_maximize.link.next = nullptr; }
        if (wrapper->foreign_request_minimize.link.next) { wl_list_remove(&wrapper->foreign_request_minimize.link); wrapper->foreign_request_minimize.link.next = nullptr; }
        if (wrapper->foreign_request_activate.link.next) { wl_list_remove(&wrapper->foreign_request_activate.link); wrapper->foreign_request_activate.link.next = nullptr; }
        if (wrapper->foreign_request_fullscreen.link.next) { wl_list_remove(&wrapper->foreign_request_fullscreen.link); wrapper->foreign_request_fullscreen.link.next = nullptr; }
        if (wrapper->foreign_request_close.link.next) { wl_list_remove(&wrapper->foreign_request_close.link); wrapper->foreign_request_close.link.next = nullptr; }
        wlr_foreign_toplevel_handle_v1_destroy(wrapper->foreign_handle);
        wrapper->foreign_handle = nullptr;
    }

void WlrootsBackend::cleanup_foreign_toplevel_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper) return;
        if (wrapper->ext_foreign_handle) {
            wlr_ext_foreign_toplevel_handle_v1_destroy(wrapper->ext_foreign_handle);
            wrapper->ext_foreign_handle = nullptr;
        }
        if (!wrapper->foreign_handle) return;
        if (wrapper->foreign_request_maximize.link.next) { wl_list_remove(&wrapper->foreign_request_maximize.link); wrapper->foreign_request_maximize.link.next = nullptr; }
        if (wrapper->foreign_request_minimize.link.next) { wl_list_remove(&wrapper->foreign_request_minimize.link); wrapper->foreign_request_minimize.link.next = nullptr; }
        if (wrapper->foreign_request_activate.link.next) { wl_list_remove(&wrapper->foreign_request_activate.link); wrapper->foreign_request_activate.link.next = nullptr; }
        if (wrapper->foreign_request_fullscreen.link.next) { wl_list_remove(&wrapper->foreign_request_fullscreen.link); wrapper->foreign_request_fullscreen.link.next = nullptr; }
        if (wrapper->foreign_request_close.link.next) { wl_list_remove(&wrapper->foreign_request_close.link); wrapper->foreign_request_close.link.next = nullptr; }
        wlr_foreign_toplevel_handle_v1_destroy(wrapper->foreign_handle);
        wrapper->foreign_handle = nullptr;
    }


std::pair<int32_t, int32_t> WlrootsBackend::compute_cascade_position(struct wlr_output* out,
                                                         int32_t win_w,
                                                         int32_t win_h,
                                                         uint32_t ws_id,
                                                         const void* self_ptr) {
        WorkArea wa = get_output_work_area(out);
        if (wa.width <= 0 || wa.height <= 0) {
            wa = WorkArea{0, 32, 1920, 1048};
        }
        const int32_t eff_w = std::max<int32_t>(120, win_w);
        const int32_t eff_h = std::max<int32_t>(100, win_h);
        const int32_t min_x = wa.x;
        const int32_t min_y = wa.y;
        const int32_t max_x = wa.x + std::max<int32_t>(0, wa.width - eff_w);
        const int32_t max_y = wa.y + std::max<int32_t>(0, wa.height - eff_h);

        auto collides_existing = [this, ws_id, self_ptr](int32_t px, int32_t py) -> bool {
            for (const auto& t : m_toplevels) {
                if (!t || t.get() == self_ptr || !t->scene_tree || !t->toplevel || !t->toplevel->base || !t->toplevel->base->surface) continue;
                if (!t->toplevel->base->surface->mapped || t->is_closing || t->is_maximized || t->is_fullscreen) continue;
                if (t->workspace_id != ws_id || t->state_machine.state() == WindowState::Minimized) continue;
                if (std::abs(t->scene_tree->node.x - px) < 28 && std::abs(t->scene_tree->node.y - py) < 28) {
                    return true;
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (!xw || xw.get() == self_ptr || !xw->scene_tree || !xw->xsurface || !xw->xsurface->surface) continue;
                if (!xw->xsurface->surface->mapped || xw->is_closing || xw->is_maximized || xw->is_fullscreen) continue;
                if (xw->workspace_id != ws_id || xw->state_machine.state() == WindowState::Minimized) continue;
                if (std::abs(xw->scene_tree->node.x - px) < 28 && std::abs(xw->scene_tree->node.y - py) < 28) {
                    return true;
                }
            }
            return false;
        };

        int visible_floating = 0;
        for (const auto& t : m_toplevels) {
            if (!t || t.get() == self_ptr || !t->toplevel || !t->toplevel->base || !t->toplevel->base->surface) continue;
            if (!t->toplevel->base->surface->mapped || t->is_closing || t->is_maximized || t->is_fullscreen) continue;
            if (t->workspace_id == ws_id && t->state_machine.state() != WindowState::Minimized) {
                ++visible_floating;
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || xw.get() == self_ptr || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped || xw->is_closing || xw->is_maximized || xw->is_fullscreen) continue;
            if (xw->workspace_id == ws_id && xw->state_machine.state() != WindowState::Minimized) {
                ++visible_floating;
            }
        }
        if (visible_floating == 0) {
            m_cascade_index = 0;
        }

        const int32_t mx = std::min<int32_t>(24, std::max<int32_t>(0, (max_x - min_x) / 8));
        const int32_t my = std::min<int32_t>(20, std::max<int32_t>(0, (max_y - min_y) / 8));
        const int32_t left_x   = std::clamp(wa.x + mx, min_x, max_x);
        const int32_t right_x  = std::clamp(max_x - mx, min_x, max_x);
        const int32_t top_y    = std::clamp(wa.y + my, min_y, max_y);
        const int32_t bottom_y = std::clamp(max_y - my, min_y, max_y);
        const int32_t center_x = std::clamp(wa.x + std::max<int32_t>(0, (wa.width - eff_w) / 2), min_x, max_x);
        const int32_t center_y = std::clamp(wa.y + std::max<int32_t>(0, (wa.height - eff_h) / 2), min_y, max_y);

        // 5-zone smart desktop placement: Top-Left -> Bottom-Left -> Top-Right -> Bottom-Right -> Center
        const std::array<std::pair<int32_t, int32_t>, 5> zones = {{
            {left_x,   top_y},
            {left_x,   bottom_y},
            {right_x,  top_y},
            {right_x,  bottom_y},
            {center_x, center_y}
        }};

        const uint32_t seq = m_cascade_index++;
        const uint32_t start_slot = seq % 5;
        for (uint32_t offset = 0; offset < 5; ++offset) {
            const auto [zx, zy] = zones[(start_slot + offset) % 5];
            if (!collides_existing(zx, zy)) {
                return {zx, zy};
            }
        }

        // All 5 primary zones are occupied: cascade cleanly from Center with bounded collision nudges
        constexpr int32_t kStepX = 36;
        constexpr int32_t kStepY = 32;
        const int32_t ring = static_cast<int32_t>((seq / 5) + 1);
        int32_t cand_x = std::clamp(center_x + ((ring % 3) - 1) * kStepX, min_x, max_x);
        int32_t cand_y = std::clamp(center_y + ((ring % 4) - 1) * kStepY, min_y, max_y);
        const int32_t span_x = std::max<int32_t>(1, right_x - left_x);
        const int32_t span_y = std::max<int32_t>(1, bottom_y - top_y);
        for (int nudge = 0; nudge < 8 && collides_existing(cand_x, cand_y); ++nudge) {
            cand_x = left_x + ((cand_x - left_x + kStepX) % span_x);
            cand_y = top_y + ((cand_y - top_y + kStepY) % span_y);
            cand_x = std::clamp(cand_x, min_x, max_x);
            cand_y = std::clamp(cand_y, min_y, max_y);
        }
        return {cand_x, cand_y};
    }

void WlrootsBackend::scale_client_tree_recursive(struct wlr_scene_tree* tree, double scale_x, double scale_y, double opacity) {
        if (!tree) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            if (node->type == WLR_SCENE_NODE_TREE) {
                struct wlr_scene_tree* sub_tree = wlr_scene_tree_from_node(node);
                scale_client_tree_recursive(sub_tree, scale_x, scale_y, opacity);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                struct wlr_scene_buffer* buf = wlr_scene_buffer_from_node(node);
                wlr_scene_buffer_set_opacity(buf, static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
                struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf);
                if (ssurf && ssurf->surface && ssurf->surface->mapped) {
                    int ow = ssurf->surface->current.width;
                    int oh = ssurf->surface->current.height;
                    if (ow <= 0 || oh <= 0) {
                        struct wlr_xdg_surface* xdg_surf = wlr_xdg_surface_try_from_wlr_surface(ssurf->surface);
                        if (xdg_surf && xdg_surf->current.geometry.width > 0 && xdg_surf->current.geometry.height > 0) {
                            ow = xdg_surf->current.geometry.width;
                            oh = xdg_surf->current.geometry.height;
                        }
                    }
                    struct wlr_subsurface* sub = wlr_subsurface_try_from_wlr_surface(ssurf->surface);
                    if (scale_x >= 0.9999 && scale_x <= 1.0001 &&
                        scale_y >= 0.9999 && scale_y <= 1.0001) {
                        wlr_scene_buffer_set_dest_size(buf, 0, 0);
                        if (sub) {
                            wlr_scene_node_set_position(node, sub->current.x, sub->current.y);
                        }
                    } else {
                        const double sx = std::clamp(scale_x, 0.05, 4.0);
                        const double sy = std::clamp(scale_y, 0.05, 4.0);
                        if (ow > 0 && oh > 0) {
                            wlr_scene_buffer_set_dest_size(
                                buf,
                                std::max(1, static_cast<int>(std::lround(ow * sx))),
                                std::max(1, static_cast<int>(std::lround(oh * sy))));
                        }
                        if (sub) {
                            wlr_scene_node_set_position(
                                node,
                                static_cast<int>(std::lround(sub->current.x * sx)),
                                static_cast<int>(std::lround(sub->current.y * sy)));
                        }
                    }
                }
            }
        }
    }

void WlrootsBackend::apply_window_visual_transform_xy(struct wlr_scene_tree* scene_tree,
                                               TinexusWindowFrame* frame,
                                               double scale_x,
                                               double scale_y,
                                               double opacity) {
        if (!scene_tree) return;
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (frame) {
            frame->set_visual_transform_xy(scale_x, scale_y, op);
        }
        struct wlr_scene_tree* client_root = (frame && frame->client_tree) ? frame->client_tree : scene_tree;
        scale_client_tree_recursive(client_root, scale_x, scale_y, op);
    }

void WlrootsBackend::apply_window_visual_transform(struct wlr_scene_tree* scene_tree,
                                            TinexusWindowFrame* frame,
                                            double scale,
                                            double opacity) {
        apply_window_visual_transform_xy(scene_tree, frame, scale, scale, opacity);
    }

void WlrootsBackend::apply_geom_morph_visual(ToplevelWrapper* wrapper, const WindowBox& box, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        int32_t comm_w = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.width : 0;
        int32_t comm_h = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.height : 0;
        if (comm_w <= 0) comm_w = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
        if (comm_h <= 0) comm_h = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
        const int32_t frame_dw = (wrapper->frame && !wrapper->is_fullscreen) ? 2 : 0;
        const int32_t frame_dh = (wrapper->frame && !wrapper->is_fullscreen) ? 30 : 0;
        const int32_t target_cw = std::max(1, box.width - frame_dw);
        const int32_t target_ch = std::max(1, box.height - frame_dh);
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (wrapper->frame) {
            wrapper->frame->set_morph_size(target_cw, target_ch, op);
        }
        const double sx = static_cast<double>(target_cw) / static_cast<double>(std::max(1, comm_w));
        const double sy = static_cast<double>(target_ch) / static_cast<double>(std::max(1, comm_h));
        struct wlr_scene_tree* client_root = (wrapper->frame && wrapper->frame->client_tree)
            ? wrapper->frame->client_tree : wrapper->scene_tree;
        scale_client_tree_recursive(client_root, sx, sy, opacity);
    }

void WlrootsBackend::apply_geom_morph_visual(XwaylandWrapper* wrapper, const WindowBox& box, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        int32_t comm_w = (wrapper->xsurface && wrapper->xsurface->width > 0) ? wrapper->xsurface->width : 0;
        int32_t comm_h = (wrapper->xsurface && wrapper->xsurface->height > 0) ? wrapper->xsurface->height : 0;
        if (comm_w <= 0) comm_w = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
        if (comm_h <= 0) comm_h = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
        const int32_t frame_dw = (wrapper->frame && !wrapper->is_fullscreen) ? 2 : 0;
        const int32_t frame_dh = (wrapper->frame && !wrapper->is_fullscreen) ? 30 : 0;
        const int32_t target_cw = std::max(1, box.width - frame_dw);
        const int32_t target_ch = std::max(1, box.height - frame_dh);
        const float op = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
        if (wrapper->frame) {
            wrapper->frame->set_morph_size(target_cw, target_ch, op);
        }
        const double sx = static_cast<double>(target_cw) / static_cast<double>(std::max(1, comm_w));
        const double sy = static_cast<double>(target_ch) / static_cast<double>(std::max(1, comm_h));
        struct wlr_scene_tree* client_root = (wrapper->frame && wrapper->frame->client_tree)
            ? wrapper->frame->client_tree : wrapper->scene_tree;
        scale_client_tree_recursive(client_root, sx, sy, opacity);
    }

std::vector<uint8_t> WlrootsBackend::extract_unpremultiplied_logo_rgba(int& out_w, int& out_h) {
        out_w = 0;
        out_h = 0;
        const auto logo = tinexus::logo::get_logo(256);
        if (!logo.is_valid()) {
            return {};
        }
        out_w = static_cast<int>(logo.width);
        out_h = static_cast<int>(logo.height);
        std::vector<uint8_t> rgba(logo.pixels->size() * 4u, 0);
        for (size_t i = 0; i < logo.pixels->size(); ++i) {
            const uint32_t px = (*logo.pixels)[i];
            const uint8_t a = static_cast<uint8_t>((px >> 24) & 0xFFu);
            uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
            uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
            uint8_t b = static_cast<uint8_t>(px & 0xFFu);
            if (a > 0 && a < 255) {
                r = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(r) * 255u) / a));
                g = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(g) * 255u) / a));
                b = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(b) * 255u) / a));
            }
            rgba[i * 4u + 0] = r;
            rgba[i * 4u + 1] = g;
            rgba[i * 4u + 2] = b;
            rgba[i * 4u + 3] = a;
        }
        return rgba;
    }

void WlrootsBackend::signal_boot_splash_handover() noexcept {
        for (const char* pid_path : {"/run/tinexus-splash.pid", "/run/tinexus-splash/splash.pid"}) {
            std::ifstream pf(pid_path);
            if (!pf.is_open()) continue;
            pid_t pid = 0;
            if (!(pf >> pid) || pid <= 1) continue;
            std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
            std::string comm_name;
            if (comm.is_open() && std::getline(comm, comm_name)) {
                if (comm_name.rfind("tinexus-splash", 0) == 0) {
                    if (::kill(pid, SIGTERM) == 0) {
                        log::info("[Splash] Sent SIGTERM handover to early boot splash (pid={})", pid);
                    }
                }
            }
        }
    }

int WlrootsBackend::compute_splash_frame_interval_ms() const noexcept {
        int32_t max_refresh_mhz = 0;
        for (const auto& [wlr_out, entry] : m_splash_curtains) {
            (void)entry;
            if (wlr_out && wlr_out->enabled && wlr_out->refresh > max_refresh_mhz) {
                max_refresh_mhz = wlr_out->refresh;
            }
        }
        if (max_refresh_mhz <= 0) {
            max_refresh_mhz = 60000; // Default 60 Hz when driver reports unknown refresh
        }
        const int interval = static_cast<int>(std::ceil(1000000.0 / static_cast<double>(max_refresh_mhz)));
        return std::clamp(interval, 4, 50);
    }

int WlrootsBackend::handle_splash_anim_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down || self->m_splash_curtain_dismissed || self->m_splash_curtains.empty()) {
            return 0;
        }
        const uint64_t now_ms = tinexus::common::splash::monotonic_ms();
        if (self->m_splash_curtain_start_ms == 0) {
            self->m_splash_curtain_start_ms = now_ms;
        }
        uint64_t delta_ms = 0;
        if (self->m_splash_curtain_last_step_ms != 0 && now_ms > self->m_splash_curtain_last_step_ms) {
            delta_ms = now_ms - self->m_splash_curtain_last_step_ms;
            if (delta_ms <= 500u) {
                self->m_splash_curtain_frame_count++;
                self->m_splash_curtain_sum_dt_ms += delta_ms;
                if (delta_ms > self->m_splash_curtain_max_dt_ms) {
                    self->m_splash_curtain_max_dt_ms = delta_ms;
                }
                if (self->m_splash_curtain_min_dt_ms == 0 || delta_ms < self->m_splash_curtain_min_dt_ms) {
                    self->m_splash_curtain_min_dt_ms = delta_ms;
                }
            }
        }
        self->m_splash_curtain_last_step_ms = now_ms;

        if (self->m_splash_curtain_fading) {
            const double step_dt = std::clamp(static_cast<double>(delta_ms) / 1000.0, 0.0, 0.05);
            self->m_splash_curtain_opacity = std::max(
                0.0, self->m_splash_curtain_opacity - (step_dt / tinexus::common::splash::kFadeOutSeconds));
            if (self->m_splash_curtain_opacity <= 0.01) {
                const uint64_t avg_ms = self->m_splash_curtain_frame_count > 0
                    ? (self->m_splash_curtain_sum_dt_ms / self->m_splash_curtain_frame_count)
                    : 0;
                log::info("[Splash] Per-output boot curtain fade complete (frames={}, dt_ms min/avg/max={}/{}/{})",
                          self->m_splash_curtain_frame_count,
                          self->m_splash_curtain_min_dt_ms,
                          avg_ms,
                          self->m_splash_curtain_max_dt_ms);
                self->destroy_splash_curtains();
                self->m_splash_curtain_dismissed = true;
                self->schedule_all_outputs_frame();
                return 0;
            }
        }

        const float elapsed_s = static_cast<float>(now_ms - self->m_splash_curtain_start_ms) / 1000.0f;
        const float fade_in = tinexus::common::splash::fade_in_alpha(elapsed_s);
        const float cur_opacity = static_cast<float>(std::clamp(self->m_splash_curtain_opacity, 0.0, 1.0));
        const float spinner_opacity = fade_in * cur_opacity;
        const int frame_idx = tinexus::common::splash::spinner_frame_index_from_mono_ms(now_ms);
        const float bg_rgba[4] = {
            tinexus::common::splash::kBgRf * cur_opacity,
            tinexus::common::splash::kBgGf * cur_opacity,
            tinexus::common::splash::kBgBf * cur_opacity,
            cur_opacity,
        };

        bool visual_changed = self->m_splash_curtain_fading ||
                              (std::fabs(spinner_opacity - self->m_splash_last_spinner_opacity) > 0.001f);
        self->m_splash_last_spinner_opacity = spinner_opacity;

        for (auto& [wlr_out, entry] : self->m_splash_curtains) {
            (void)wlr_out;
            if (entry.bg_rect && self->m_splash_curtain_fading) {
                wlr_scene_rect_set_color(entry.bg_rect, bg_rgba);
            }
            if (entry.logo_node && self->m_splash_curtain_fading) {
                wlr_scene_buffer_set_opacity(entry.logo_node, cur_opacity);
            }
            if (entry.spinner_node) {
                if (entry.last_frame_idx != frame_idx) {
                    const auto it = self->m_splash_spinner_cache.find(entry.spinner_size);
                    if (it != self->m_splash_spinner_cache.end() &&
                        frame_idx >= 0 &&
                        static_cast<size_t>(frame_idx) < it->second.size() &&
                        it->second[static_cast<size_t>(frame_idx)]) {
                        wlr_scene_buffer_set_buffer(entry.spinner_node, it->second[static_cast<size_t>(frame_idx)]);
                        entry.last_frame_idx = frame_idx;
                        visual_changed = true;
                    }
                }
                wlr_scene_buffer_set_opacity(entry.spinner_node, spinner_opacity);
            }
        }

        if (visual_changed) {
            self->schedule_all_outputs_frame();
        }

        if (self->m_splash_anim_timer) {
            wl_event_source_timer_update(self->m_splash_anim_timer, self->compute_splash_frame_interval_ms());
        }
        return 0;
    }

void WlrootsBackend::ensure_splash_anim_timer() noexcept {
        if (!m_display || m_splash_curtain_dismissed || m_splash_curtains.empty()) {
            return;
        }
        if (!m_splash_anim_timer) {
            if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                m_splash_anim_timer = wl_event_loop_add_timer(loop, handle_splash_anim_timer, this);
            }
        }
        if (m_splash_anim_timer) {
            wl_event_source_timer_update(m_splash_anim_timer, compute_splash_frame_interval_ms());
        }
    }

int WlrootsBackend::handle_splash_failsafe_timeout(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (self) {
            self->dismiss_splash_curtain("failsafe-timer");
        }
        return 0;
    }

void WlrootsBackend::remove_splash_curtain_for_output(struct wlr_output* wlr_out) noexcept {
        auto it = m_splash_curtains.find(wlr_out);
        if (it == m_splash_curtains.end()) return;
        if (it->second.tree) {
            wlr_scene_node_destroy(&it->second.tree->node);
        }
        if (it->second.logo_buf) {
            wlr_buffer_drop(it->second.logo_buf);
        }
        m_splash_curtains.erase(it);
    }

void WlrootsBackend::destroy_splash_curtains() noexcept {
        m_splash_curtain_fading = false;
        m_splash_last_spinner_opacity = -1.0f;
        if (m_splash_anim_timer) {
            wl_event_source_remove(m_splash_anim_timer);
            m_splash_anim_timer = nullptr;
        }
        if (m_splash_curtain_timer) {
            wl_event_source_remove(m_splash_curtain_timer);
            m_splash_curtain_timer = nullptr;
        }
        for (auto& [wlr_out, entry] : m_splash_curtains) {
            (void)wlr_out;
            if (entry.tree) {
                wlr_scene_node_destroy(&entry.tree->node);
            }
            if (entry.logo_buf) {
                wlr_buffer_drop(entry.logo_buf);
            }
        }
        m_splash_curtains.clear();
        for (auto& [sz, frames] : m_splash_spinner_cache) {
            (void)sz;
            for (struct wlr_buffer* b : frames) {
                if (b) wlr_buffer_drop(b);
            }
        }
        m_splash_spinner_cache.clear();
    }

std::vector<struct wlr_buffer*>* WlrootsBackend::ensure_spinner_cache(int spinner_size) {
        auto it = m_splash_spinner_cache.find(spinner_size);
        if (it != m_splash_spinner_cache.end() &&
            it->second.size() == static_cast<size_t>(tinexus::common::splash::kSpinnerFrameCount)) {
            return &it->second;
        }
        std::vector<struct wlr_buffer*> frames;
        frames.reserve(static_cast<size_t>(tinexus::common::splash::kSpinnerFrameCount));
        for (int f = 0; f < tinexus::common::splash::kSpinnerFrameCount; ++f) {
            auto argb = tinexus::common::splash::render_spinner_frame_argb(spinner_size, f);
            struct wlr_buffer* buf = create_argb_buffer(spinner_size, spinner_size, std::move(argb));
            if (!buf) {
                for (struct wlr_buffer* b : frames) {
                    if (b) wlr_buffer_drop(b);
                }
                return nullptr;
            }
            frames.push_back(buf);
        }
        auto [ins_it, ok] = m_splash_spinner_cache.emplace(spinner_size, std::move(frames));
        (void)ok;
        return &ins_it->second;
    }

void WlrootsBackend::ensure_splash_curtains() {
        if (m_shutting_down || m_splash_curtain_dismissed || !m_scene || !m_output_layout) {
            return;
        }

        // Remove curtains for any disconnected outputs first.
        for (auto it = m_splash_curtains.begin(); it != m_splash_curtains.end(); ) {
            bool alive = false;
            for (const auto& out : m_outputs) {
                if (out && out->get_wlr_output() == it->first) {
                    alive = true;
                    break;
                }
            }
            if (!alive) {
                if (it->second.tree) wlr_scene_node_destroy(&it->second.tree->node);
                if (it->second.logo_buf) wlr_buffer_drop(it->second.logo_buf);
                it = m_splash_curtains.erase(it);
            } else {
                ++it;
            }
        }

        const uint64_t now_ms = tinexus::common::splash::monotonic_ms();
        if (m_splash_curtain_start_ms == 0) {
            m_splash_curtain_start_ms = now_ms;
        }
        const int cur_frame = tinexus::common::splash::spinner_frame_index_from_mono_ms(now_ms);
        const float cur_opacity = static_cast<float>(std::clamp(m_splash_curtain_opacity, 0.0, 1.0));
        const float spin_opacity = tinexus::common::splash::fade_in_alpha(
            static_cast<float>(now_ms - m_splash_curtain_start_ms) / 1000.0f) * cur_opacity;

        int logo_raw_w = 0, logo_raw_h = 0;
        std::vector<uint8_t> logo_rgba;
        bool logo_loaded = false;
        bool any_created = false;

        for (const auto& out : m_outputs) {
            if (!out) continue;
            struct wlr_output* wlr_out = out->get_wlr_output();
            if (!wlr_out || !wlr_out->enabled) continue;

            struct wlr_box box{};
            wlr_output_layout_get_box(m_output_layout, wlr_out, &box);
            if (box.width <= 0 || box.height <= 0) continue;

            int phys_w = 0, phys_h = 0;
            wlr_output_transformed_resolution(wlr_out, &phys_w, &phys_h);
            if (phys_w <= 0 || phys_h <= 0) {
                phys_w = box.width;
                phys_h = box.height;
            }

            auto existing = m_splash_curtains.find(wlr_out);
            if (existing != m_splash_curtains.end() &&
                existing->second.phys_w == phys_w &&
                existing->second.phys_h == phys_h &&
                existing->second.log_w == box.width &&
                existing->second.log_h == box.height) {
                if (existing->second.log_x != box.x || existing->second.log_y != box.y) {
                    existing->second.log_x = box.x;
                    existing->second.log_y = box.y;
                    wlr_scene_node_set_position(&existing->second.tree->node, box.x, box.y);
                }
                wlr_scene_node_raise_to_top(&existing->second.tree->node);
                continue;
            }

            remove_splash_curtain_for_output(wlr_out);

            const auto m = tinexus::common::splash::compute_splash_metrics(phys_w, phys_h);
            const double sx = static_cast<double>(box.width) / static_cast<double>(phys_w);
            const double sy = static_cast<double>(box.height) / static_cast<double>(phys_h);

            struct wlr_scene_tree* tree = wlr_scene_tree_create(&m_scene->tree);
            if (!tree) continue;

            const float bg_rgba[4] = {
                tinexus::common::splash::kBgRf * cur_opacity,
                tinexus::common::splash::kBgGf * cur_opacity,
                tinexus::common::splash::kBgBf * cur_opacity,
                cur_opacity,
            };
            struct wlr_scene_rect* bg_rect = wlr_scene_rect_create(tree, box.width, box.height, bg_rgba);
            if (!bg_rect) {
                wlr_scene_node_destroy(&tree->node);
                continue;
            }
            wlr_scene_node_set_position(&bg_rect->node, 0, 0);

            if (!logo_loaded) {
                logo_rgba = extract_unpremultiplied_logo_rgba(logo_raw_w, logo_raw_h);
                logo_loaded = true;
            }

            struct wlr_buffer* logo_buf = nullptr;
            struct wlr_scene_buffer* logo_node = nullptr;
            if (!logo_rgba.empty() && logo_raw_w > 0 && logo_raw_h > 0) {
                auto logo_argb = tinexus::common::splash::render_logo_premultiplied_argb(
                    logo_rgba.data(), logo_raw_w, logo_raw_h, m.logo_size);
                logo_buf = create_argb_buffer(m.logo_size, m.logo_size, std::move(logo_argb));
                if (logo_buf) {
                    logo_node = wlr_scene_buffer_create(tree, logo_buf);
                    if (logo_node) {
                        const int logo_lw = std::max(1, static_cast<int>(std::lround(m.logo_size * sx)));
                        const int logo_lh = std::max(1, static_cast<int>(std::lround(m.logo_size * sy)));
                        const int logo_lx = static_cast<int>(std::lround(m.logo_x * sx));
                        const int logo_ly = static_cast<int>(std::lround(m.logo_y * sy));
                        wlr_scene_buffer_set_dest_size(logo_node, logo_lw, logo_lh);
                        wlr_scene_node_set_position(&logo_node->node, logo_lx, logo_ly);
                        wlr_scene_buffer_set_opacity(logo_node, cur_opacity);
                    } else {
                        wlr_buffer_drop(logo_buf);
                        logo_buf = nullptr;
                    }
                }
            }

            struct wlr_scene_buffer* spinner_node = nullptr;
            if (auto* frames = ensure_spinner_cache(m.spinner_size); frames && !frames->empty()) {
                spinner_node = wlr_scene_buffer_create(tree, (*frames)[static_cast<size_t>(cur_frame)]);
                if (spinner_node) {
                    const int spin_lw = std::max(1, static_cast<int>(std::lround(m.spinner_size * sx)));
                    const int spin_lh = std::max(1, static_cast<int>(std::lround(m.spinner_size * sy)));
                    const int spin_lx = static_cast<int>(std::lround(m.spinner_x * sx));
                    const int spin_ly = static_cast<int>(std::lround(m.spinner_y * sy));
                    wlr_scene_buffer_set_dest_size(spinner_node, spin_lw, spin_lh);
                    wlr_scene_node_set_position(&spinner_node->node, spin_lx, spin_ly);
                    wlr_scene_buffer_set_opacity(spinner_node, spin_opacity);
                }
            }

            wlr_scene_node_set_position(&tree->node, box.x, box.y);
            wlr_scene_node_raise_to_top(&tree->node);

            SplashCurtainEntry entry;
            entry.tree = tree;
            entry.bg_rect = bg_rect;
            entry.logo_node = logo_node;
            entry.logo_buf = logo_buf;
            entry.spinner_node = spinner_node;
            entry.phys_w = phys_w;
            entry.phys_h = phys_h;
            entry.log_x = box.x;
            entry.log_y = box.y;
            entry.log_w = box.width;
            entry.log_h = box.height;
            entry.spinner_size = m.spinner_size;
            entry.last_frame_idx = spinner_node ? cur_frame : -1;
            m_splash_curtains.emplace(wlr_out, entry);
            any_created = true;

            log::info("[Splash] Per-output curtain ready for '{}' phys={}x{} log={}x{}@({},{}) scale={:.2f} logo={} spin={}",
                      wlr_out->name ? wlr_out->name : "unknown",
                      phys_w, phys_h, box.width, box.height, box.x, box.y,
                      m.scale, m.logo_size, m.spinner_size);
        }

        if (m_splash_curtains.empty()) {
            return;
        }

        if (!m_splash_curtain_timer && m_display) {
            if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                m_splash_curtain_timer = wl_event_loop_add_timer(loop, handle_splash_failsafe_timeout, this);
                if (m_splash_curtain_timer) {
                    wl_event_source_timer_update(m_splash_curtain_timer, 5000);
                }
            }
        }

        ensure_splash_anim_timer();
        if (any_created) {
            schedule_all_outputs_frame();
        }
        if (!m_splash_process_signaled) {
            m_splash_process_signaled = true;
            signal_boot_splash_handover();
        }
    }

void WlrootsBackend::dismiss_splash_curtain(const char* reason) noexcept {
        if (m_splash_curtain_dismissed || m_splash_curtain_fading) {
            return;
        }
        if (m_splash_curtains.empty()) {
            m_splash_curtain_dismissed = true;
            return;
        }
        log::info("[Splash] Dismissing per-output boot curtain (reason='{}')", reason ? reason : "unknown");
        m_splash_curtain_fading = true;
        m_splash_curtain_opacity = 1.0;
        m_splash_curtain_last_step_ms = tinexus::common::splash::monotonic_ms();
        ensure_splash_anim_timer();
        schedule_all_outputs_frame();
    }

void WlrootsBackend::position_launcher_toplevel(ToplevelWrapper* wrapper, int32_t width_hint) {
        if (!wrapper || !wrapper->scene_tree) return;
        struct wlr_output* out = get_preferred_spawn_output();
        OutputGeometry out_geom = get_output_geometry(out);
        int32_t lw = width_hint > 0 ? width_hint : 640;
        int32_t logical_w = out_geom.logical_width > 0 ? out_geom.logical_width : 1920;
        int32_t cx = out_geom.global_x + std::max(0, (logical_w - lw) / 2);
        int32_t cy = out_geom.work_y + 32;
        wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
        wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            if (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->surface) {
                wlr_fractional_scale_v1_notify_scale(wrapper->toplevel->base->surface, out->scale);
            }
        }
    }

void WlrootsBackend::unconstrain_popup(struct wlr_xdg_popup* popup) const {
        if (!popup || !is_xdg_surface_initialized(popup->base)) return;
        struct wlr_surface* cur_parent = popup->parent;
        struct wlr_xdg_surface* root_xdg = nullptr;
        while (cur_parent) {
            if (struct wlr_xdg_surface* xdg = wlr_xdg_surface_try_from_wlr_surface(cur_parent)) {
                root_xdg = xdg;
                if (xdg->role == WLR_XDG_SURFACE_ROLE_POPUP && xdg->popup) {
                    cur_parent = xdg->popup->parent;
                    continue;
                }
                break;
            }
            break;
        }

        struct wlr_scene_node* root_node = (root_xdg && root_xdg->data)
            ? &static_cast<struct wlr_scene_tree*>(root_xdg->data)->node : nullptr;
        int root_x = 0, root_y = 0;
        if (!root_node || !wlr_scene_node_coords(root_node, &root_x, &root_y)) {
            if (struct wlr_layer_surface_v1* ls = popup->parent ? wlr_layer_surface_v1_try_from_wlr_surface(popup->parent) : nullptr) {
                if (ls->data) {
                    wlr_scene_node_coords(&static_cast<struct wlr_scene_tree*>(ls->data)->node, &root_x, &root_y);
                }
            }
        }

        struct wlr_output* out = m_output_layout
            ? wlr_output_layout_output_at(m_output_layout, root_x + 1, root_y + 1) : nullptr;
        if (!out) out = get_preferred_spawn_output();
        WorkArea wa = get_output_work_area(out);
        if (wa.width > 0 && wa.height > 0) {
            struct wlr_box constraint_box{
                wa.x - root_x,
                wa.y - root_y,
                wa.width,
                wa.height
            };
            wlr_xdg_popup_unconstrain_from_box(popup, &constraint_box);
        }
    }

void WlrootsBackend::restore_top_window_focus() {
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        if (m_active_toplevel != nullptr && !m_active_toplevel->is_closing &&
            m_active_toplevel->workspace_id == active_ws &&
            m_active_toplevel->state_machine.state() != WindowState::Minimized) {
            if (m_active_toplevel->toplevel && m_active_toplevel->toplevel->base &&
                m_active_toplevel->toplevel->base->surface) {
                FocusManager::instance().set_keyboard_focus(m_active_toplevel->toplevel->base->surface);
                return;
            }
        }
        if (m_active_xwayland != nullptr && !m_active_xwayland->is_closing &&
            m_active_xwayland->workspace_id == active_ws &&
            m_active_xwayland->state_machine.state() != WindowState::Minimized) {
            if (m_active_xwayland->xsurface && m_active_xwayland->xsurface->surface) {
                FocusManager::instance().set_keyboard_focus(m_active_xwayland->xsurface->surface);
                return;
            }
        }
        for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
            if ((*it) && !(*it)->is_closing &&
                (*it)->workspace_id == active_ws &&
                (*it)->state_machine.state() != WindowState::Minimized &&
                (*it)->state_machine.state() != WindowState::Closing) {
                focus_toplevel(it->get());
                return;
            }
        }
        for (auto it = m_xwayland_surfaces.rbegin(); it != m_xwayland_surfaces.rend(); ++it) {
            if ((*it) && !(*it)->is_closing &&
                (*it)->workspace_id == active_ws &&
                (*it)->state_machine.state() != WindowState::Minimized &&
                (*it)->state_machine.state() != WindowState::Closing) {
                focus_xwayland(it->get());
                return;
            }
        }
        FocusManager::instance().set_keyboard_focus(nullptr);
    }

void WlrootsBackend::handle_request_set_selection(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_set_selection_listener);
        auto* event = static_cast<struct wlr_seat_request_set_selection_event*>(data);
        wlr_seat_set_selection(self->m_seat, event->source, event->serial);
        log::info("[Clipboard] Selection set on seat0 (source={}, serial={})",
                  static_cast<void*>(event->source), event->serial);
    }

void WlrootsBackend::handle_request_set_primary_selection(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_set_primary_selection_listener);
        auto* event = static_cast<struct wlr_seat_request_set_primary_selection_event*>(data);
        wlr_seat_set_primary_selection(self->m_seat, event->source, event->serial);
        log::info("[Clipboard] Primary selection set on seat0 (source={}, serial={})",
                  static_cast<void*>(event->source), event->serial);
    }

void WlrootsBackend::handle_request_start_drag(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_start_drag_listener);
        auto* event = static_cast<struct wlr_seat_request_start_drag_event*>(data);
        if (!self || !self->m_seat || !event || !event->drag) return;

        if (wlr_seat_validate_pointer_grab_serial(self->m_seat, event->origin, event->serial)) {
            log::info("[DnD] Starting pointer drag (origin={}, serial={})",
                      static_cast<void*>(event->origin), event->serial);
            wlr_seat_start_pointer_drag(self->m_seat, event->drag, event->serial);
        } else {
            log::warn("[DnD] Ignoring request_start_drag: invalid pointer grab serial {} (origin={})",
                      event->serial, static_cast<void*>(event->origin));
            if (event->drag->source) {
                wlr_data_source_destroy(event->drag->source);
            }
        }
    }

void WlrootsBackend::handle_start_drag(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_start_drag_listener);
        auto* drag = static_cast<struct wlr_drag*>(data);
        if (!self || !drag) return;
        self->m_drag_source_set_cursor = false;
        if (self->m_drag_destroy_listener.link.next) {
            wl_list_remove(&self->m_drag_destroy_listener.link);
            self->m_drag_destroy_listener.link.next = nullptr;
        }
        self->m_drag_destroy_listener.notify = [](struct wl_listener* l, void*) {
            WlrootsBackend* b = wl_container_of(l, b, m_drag_destroy_listener);
            if (b->m_drag_destroy_listener.link.next) {
                wl_list_remove(&b->m_drag_destroy_listener.link);
                b->m_drag_destroy_listener.link.next = nullptr;
            }
            b->m_drag_source_set_cursor = false;
            b->m_current_cursor_name = "default";
            b->apply_active_cursor_visual();
        };
        wl_signal_add(&drag->events.destroy, &self->m_drag_destroy_listener);
        if (drag->icon && self->m_drag_icons_tree) {
            wlr_scene_drag_icon_create(self->m_drag_icons_tree, drag->icon);
            wlr_scene_node_set_position(&self->m_drag_icons_tree->node,
                                        static_cast<int>(std::lround(self->m_cursor->x)),
                                        static_cast<int>(std::lround(self->m_cursor->y)));
            for (auto& out : self->m_outputs) {
                if (out && out->get_wlr_output()) {
                    wlr_output_schedule_frame(out->get_wlr_output());
                }
            }
            log::info("[DnD] Mounted drag icon at ({:.1f}, {:.1f})",
                      self->m_cursor->x, self->m_cursor->y);
        }
    }


struct wlr_xcursor_manager* WlrootsBackend::active_cursor_mgr() const noexcept {
        if (m_cursor_size_idx < m_cursor_size_mgrs.size() && m_cursor_size_mgrs[m_cursor_size_idx]) {
            return m_cursor_size_mgrs[m_cursor_size_idx];
        }
        return m_cursor_mgr;
    }

int64_t WlrootsBackend::monotonic_ms() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000 + (ts.tv_nsec / 1000000);
    }

void WlrootsBackend::set_cursor_shape_xcursor(const char* name) noexcept {
        if (!m_cursor) return;
        const char* resolved = (name && *name) ? name : "default";
        m_current_cursor_name = resolved;
        if (!m_applied_busy_cursor && m_applied_client_cursor == nullptr &&
            m_applied_cursor_size_idx == m_cursor_size_idx &&
            m_applied_cursor_name == m_current_cursor_name) {
            return;
        }
        if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
            if (!wlr_xcursor_manager_get_xcursor(mgr, resolved, m_cursor_scale)) {
                resolved = wlr_xcursor_manager_get_xcursor(mgr, "left_ptr", m_cursor_scale)
                    ? "left_ptr" : "default";
            }
            wlr_cursor_set_xcursor(m_cursor, mgr, resolved);
            m_applied_cursor_name = m_current_cursor_name;
            m_applied_cursor_size_idx = m_cursor_size_idx;
            m_applied_client_cursor = nullptr;
            m_applied_busy_cursor = false;
        }
    }

const char* WlrootsBackend::resolve_busy_cursor_name() const noexcept {
        static constexpr const char* kCandidates[] = {
            "progress", "left_ptr_watch", "watch", "wait"
        };
        if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
            for (const char* cand : kCandidates) {
                if (wlr_xcursor_manager_get_xcursor(mgr, cand, m_cursor_scale)) {
                    return cand;
                }
            }
        }
        return "default";
    }

void WlrootsBackend::invalidate_client_cursor() noexcept {
        if (m_client_cursor_destroy_listener.link.next) {
            wl_list_remove(&m_client_cursor_destroy_listener.link);
            m_client_cursor_destroy_listener.link.next = nullptr;
        }
        m_client_cursor_surface = nullptr;
        m_applied_client_cursor = nullptr;
    }

bool WlrootsBackend::is_surface_layer_shell(struct wlr_surface* surface) const noexcept {
        if (!surface) return false;
        for (const auto* ls : m_layer_surfaces) {
            if (ls && ls->layer_surface && ls->layer_surface->surface == surface) {
                return true;
            }
        }
        return false;
    }

std::string WlrootsBackend::extract_canonical_launch_id_impl(const std::string& raw) {
        return extract_canonical_launch_id(raw);
    }

void WlrootsBackend::prune_expired_launches_locked(int64_t now_ms) noexcept {
        std::erase_if(m_pending_launches, [now_ms](const PendingLaunch& p) {
            return now_ms >= p.deadline_ms;
        });
    }

int WlrootsBackend::handle_paste_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down || !self->m_paste_pending || self->m_is_locked) {
            if (self) self->m_paste_pending = false;
            return 0;
        }
        struct wlr_surface* kf = FocusManager::instance().keyboard_focus();
        if (kf && wlr_layer_surface_v1_try_from_wlr_surface(kf) != nullptr) {
            if (++self->m_paste_attempts < 20 && self->m_paste_timer) {
                wl_event_source_timer_update(self->m_paste_timer, 15);
                return 0;
            }
            self->m_paste_pending = false;
            log::warn("[Clipboard] Aborting Ctrl+V paste synthesis: layer surface still holds keyboard focus.");
            return 0;
        }
        if (!kf) {
            self->restore_top_window_focus();
            kf = FocusManager::instance().keyboard_focus();
            if (!kf) {
                self->m_paste_pending = false;
                log::debug("[Clipboard] No focused target window for Ctrl+V paste synthesis.");
                return 0;
            }
        }
        self->m_paste_pending = false;
        struct wlr_keyboard* kb = wlr_seat_get_keyboard(self->m_seat);
        if (!kb) kb = self->m_baseline_keyboard;
        if (!self->m_seat || !kb) return 0;

        wlr_seat_set_keyboard(self->m_seat, kb);
        FocusManager::instance().reassert_keyboard_focus();

        struct wlr_keyboard_modifiers orig_mods = kb->modifiers;
        struct wlr_keyboard_modifiers paste_mods = orig_mods;
        xkb_mod_index_t ctrl_idx = kb->keymap ? xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CTRL) : XKB_MOD_INVALID;
        const uint32_t ctrl_mask = (ctrl_idx != XKB_MOD_INVALID && ctrl_idx < 32) ? (1u << ctrl_idx) : WLR_MODIFIER_CTRL;
        paste_mods.depressed |= ctrl_mask;

        const uint32_t t_ms = static_cast<uint32_t>(monotonic_ms());
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms, 29 /* KEY_LEFTCTRL */, WL_KEYBOARD_KEY_STATE_PRESSED);
        wlr_seat_keyboard_notify_modifiers(self->m_seat, &paste_mods);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 1, 47 /* KEY_V */, WL_KEYBOARD_KEY_STATE_PRESSED);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 2, 47 /* KEY_V */, WL_KEYBOARD_KEY_STATE_RELEASED);
        wlr_seat_keyboard_notify_key(self->m_seat, t_ms + 3, 29 /* KEY_LEFTCTRL */, WL_KEYBOARD_KEY_STATE_RELEASED);
        wlr_seat_keyboard_notify_modifiers(self->m_seat, &orig_mods);
        log::info("[Clipboard] Synthesized Ctrl+V paste to focused surface={}", static_cast<void*>(kf));
        return 0;
    }

void WlrootsBackend::synthesize_paste() noexcept {
        if (m_shutting_down || m_is_locked || !m_paste_timer) return;
        m_paste_pending = true;
        m_paste_attempts = 0;
        wl_event_source_timer_update(m_paste_timer, 20);
    }

int WlrootsBackend::handle_launch_cursor_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        self->prune_expired_launches_locked(now_ms);
        if (self->m_pending_launches.empty()) {
            self->m_current_cursor_name = "default";
            self->apply_active_cursor_visual();
        } else if (self->m_launch_cursor_timer) {
            int64_t min_rem = 8000;
            for (const auto& p : self->m_pending_launches) {
                min_rem = std::min(min_rem, std::max<int64_t>(50, p.deadline_ms - now_ms));
            }
            wl_event_source_timer_update(self->m_launch_cursor_timer, static_cast<int>(min_rem));
        }
        return 0;
    }

void WlrootsBackend::notify_app_launching_impl(const std::string& app_id, uint32_t target_workspace_id) noexcept {
        if (m_shutting_down) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        const std::string canon = extract_canonical_launch_id_impl(app_id);
        if (canon.empty()) return;
        uint32_t valid_ws = 0;
        if (target_workspace_id > 0) {
            const Workspace* ws = WorkspaceManager::instance().get_workspace(target_workspace_id);
            if (ws && ws->kind == WorkspaceKind::Desktop) {
                valid_ws = target_workspace_id;
            } else {
                log::warn("[Workspace] Ignoring invalid target_workspace_id={} for launching app '{}'",
                          target_workspace_id, canon);
            }
        }
        const int64_t ttl_ms = (valid_ws > 0) ? 12000 : 8000;
        const std::vector<std::string> aliases = resolve_desktop_startup_wm_classes(
            canon, default_desktop_application_dirs());
        bool found = false;
        for (auto& p : m_pending_launches) {
            if (p.canonical_app_id == canon) {
                p.aliases = aliases;
                p.deadline_ms = now_ms + ttl_ms;
                p.target_workspace_id = valid_ws;
                found = true;
                break;
            }
        }
        if (!found) {
            m_pending_launches.push_back({canon, aliases, now_ms + ttl_ms, valid_ws});
        }
        if (m_launch_cursor_timer) {
            wl_event_source_timer_update(m_launch_cursor_timer, static_cast<int>(ttl_ms));
        }
        apply_active_cursor_visual();
    }

void WlrootsBackend::notify_app_launching(const std::string& app_id) noexcept {
        notify_app_launching_impl(app_id, 0);
    }

void WlrootsBackend::notify_app_launching_on_workspace(const std::string& app_id, uint32_t target_workspace_id) noexcept {
        log::info("[Workspace] Registering pending launch for app='{}' -> target_workspace={}",
                  app_id, target_workspace_id);
        notify_app_launching_impl(app_id, target_workspace_id);
    }

[[nodiscard]] uint32_t WlrootsBackend::take_pending_launch_workspace(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return 0;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (m_pending_launches.empty()) return 0;
        const std::string canon = get_canonical_app_id(mapped_app_id);
        if (!canon.empty()) {
            for (const auto& p : m_pending_launches) {
                if (now_ms >= p.deadline_ms || p.target_workspace_id == 0) continue;
                if (pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon)) {
                    return p.target_workspace_id;
                }
            }
        }
        // Fallback when only one workspace-targeted launch is pending (same rule as clear_pending_launch_for_app).
        if (m_pending_launches.size() == 1 && m_pending_launches[0].target_workspace_id > 0 &&
            now_ms < m_pending_launches[0].deadline_ms) {
            return m_pending_launches[0].target_workspace_id;
        }
        return 0;
    }

[[nodiscard]] bool WlrootsBackend::matches_pending_launch(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return false;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (m_pending_launches.empty()) return false;
        const std::string canon = get_canonical_app_id(mapped_app_id);
        if (canon.empty()) {
            log::info("[Diffusion] Unmatched pending launch (empty canonical app_id, pending={})",
                      m_pending_launches.size());
            return false;
        }
        for (const auto& p : m_pending_launches) {
            if (now_ms >= p.deadline_ms) continue;
            if (pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon)) {
                return true;
            }
        }
        log::info("[Diffusion] No exact pending launch match for app_id='{}' (pending={})",
                  canon, m_pending_launches.size());
        return false;
    }

void WlrootsBackend::clear_pending_launch_for_app(const std::string& mapped_app_id) noexcept {
        if (m_pending_launches.empty()) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        const std::string canon = get_canonical_app_id(mapped_app_id);
        const size_t before = m_pending_launches.size();
        if (!canon.empty()) {
            std::erase_if(m_pending_launches, [&canon](const PendingLaunch& p) {
                return pending_launch_matches_exact(p.canonical_app_id, p.aliases, canon);
            });
        }
        if (m_pending_launches.size() == before && m_pending_launches.size() == 1) {
            m_pending_launches.clear();
        }
        if (m_pending_launches.size() != before) {
            if (m_pending_launches.empty() && m_launch_cursor_timer) {
                wl_event_source_timer_update(m_launch_cursor_timer, 0);
            }
            m_current_cursor_name = "default";
            apply_active_cursor_visual();
        }
    }

const char* WlrootsBackend::resize_cursor_name_for_edges(uint32_t edges) const noexcept {
        const bool top = (edges & WLR_EDGE_TOP) != 0;
        const bool bot = (edges & WLR_EDGE_BOTTOM) != 0;
        const bool left = (edges & WLR_EDGE_LEFT) != 0;
        const bool right = (edges & WLR_EDGE_RIGHT) != 0;
        if ((top && left) || (bot && right)) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "nwse-resize", m_cursor_scale)) {
                    return "nwse-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if ((top && right) || (bot && left)) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "nesw-resize", m_cursor_scale)) {
                    return "nesw-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if (left || right) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "ew-resize", m_cursor_scale)) {
                    return "ew-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        if (top || bot) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (wlr_xcursor_manager_get_xcursor(mgr, "ns-resize", m_cursor_scale)) {
                    return "ns-resize";
                }
            }
            return wlr_xcursor_get_resize_name(static_cast<enum wlr_edges>(edges));
        }
        return "default";
    }

void WlrootsBackend::set_cursor_for_resize_edges(uint32_t edges) noexcept {
        set_cursor_shape_xcursor(resize_cursor_name_for_edges(edges));
    }

void WlrootsBackend::apply_active_cursor_visual() noexcept {
        if (!m_cursor) return;
        const int64_t now_ms = monotonic_ms();
        prune_expired_launches_locked(now_ms);
        if (!m_pending_launches.empty() && m_cursor_mode == CursorMode::Passthrough &&
            m_current_cursor_name == "default" && !m_is_locked) {
            if (struct wlr_xcursor_manager* mgr = active_cursor_mgr()) {
                if (!m_applied_busy_cursor || m_applied_cursor_size_idx != m_cursor_size_idx) {
                    wlr_cursor_set_xcursor(m_cursor, mgr, resolve_busy_cursor_name());
                    m_applied_busy_cursor = true;
                    m_applied_cursor_size_idx = m_cursor_size_idx;
                    m_applied_client_cursor = nullptr;
                    m_applied_cursor_name.clear();
                }
                return;
            }
        }
        if (m_cursor_size_idx == 0 && m_cursor_mode == CursorMode::Passthrough &&
            m_current_cursor_name == "default" && m_client_cursor_surface) {
            if (m_applied_client_cursor != m_client_cursor_surface ||
                m_applied_cursor_size_idx != 0 || m_applied_busy_cursor) {
                wlr_cursor_set_surface(m_cursor, m_client_cursor_surface, m_client_cursor_hx, m_client_cursor_hy);
                m_applied_client_cursor = m_client_cursor_surface;
                m_applied_cursor_size_idx = 0;
                m_applied_busy_cursor = false;
                m_applied_cursor_name.clear();
            }
            return;
        }
        set_cursor_shape_xcursor(m_current_cursor_name.c_str());
    }

const char* WlrootsBackend::resolve_dnd_cursor_name() const noexcept {
        if (!m_seat || !m_seat->drag) return "default";
        struct wlr_xcursor_manager* mgr = active_cursor_mgr();
        auto pick_first = [this, mgr](std::initializer_list<const char*> cands, const char* fallback) -> const char* {
            if (!mgr) return fallback;
            for (const char* c : cands) {
                if (wlr_xcursor_manager_get_xcursor(mgr, c, m_cursor_scale)) {
                    return c;
                }
            }
            return fallback;
        };
        if (!m_seat->drag->focus ||
            (m_seat->drag->source && !m_seat->drag->source->accepted)) {
            return pick_first({"not-allowed", "no-drop", "crossed_circle"}, "default");
        }
        if (m_seat->drag->source) {
            if (m_seat->drag->source->current_dnd_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) {
                return pick_first({"copy", "dnd-copy"}, "default");
            }
            if (m_seat->drag->source->current_dnd_action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) {
                return pick_first({"dnd-move", "move"}, "default");
            }
        }
        return "default";
    }

void WlrootsBackend::handle_seat_request_cursor(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_request_cursor_listener);
        auto* event = static_cast<struct wlr_seat_pointer_request_set_cursor_event*>(data);
        if (!self || !self->m_seat || !event) return;
        struct wlr_seat_client* focused = self->m_seat->pointer_state.focused_client;
        const bool is_drag_source_client =
            (self->m_seat->drag != nullptr && self->m_seat->drag->seat_client == event->seat_client);
        if (focused != event->seat_client && !is_drag_source_client) {
            return;
        }
        if (is_drag_source_client && event->surface != nullptr) {
            self->m_drag_source_set_cursor = true;
        }
        if (self->m_client_cursor_destroy_listener.link.next) {
            wl_list_remove(&self->m_client_cursor_destroy_listener.link);
            self->m_client_cursor_destroy_listener.link.next = nullptr;
        }
        self->m_client_cursor_surface = event->surface;
        self->m_client_cursor_hx = event->hotspot_x;
        self->m_client_cursor_hy = event->hotspot_y;
        self->m_applied_client_cursor = nullptr;
        if (self->m_client_cursor_surface) {
            self->m_client_cursor_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_client_cursor_destroy_listener);
                if (b->m_client_cursor_destroy_listener.link.next) {
                    wl_list_remove(&b->m_client_cursor_destroy_listener.link);
                    b->m_client_cursor_destroy_listener.link.next = nullptr;
                }
                b->m_client_cursor_surface = nullptr;
                b->m_applied_client_cursor = nullptr;
            };
            wl_signal_add(&self->m_client_cursor_surface->events.destroy, &self->m_client_cursor_destroy_listener);
        }
        if (self->m_cursor_size_idx > 0 || self->m_shake_magnify_target) {
            self->apply_active_cursor_visual();
        } else if (self->m_cursor_mode == CursorMode::Passthrough &&
                   self->m_current_cursor_name == "default" &&
                   self->m_pending_launches.empty()) {
            if (self->m_client_cursor_surface) {
                wlr_cursor_set_surface(self->m_cursor, self->m_client_cursor_surface,
                                       self->m_client_cursor_hx, self->m_client_cursor_hy);
                self->m_applied_client_cursor = self->m_client_cursor_surface;
                self->m_applied_cursor_size_idx = 0;
                self->m_applied_busy_cursor = false;
                self->m_applied_cursor_name.clear();
            } else {
                self->set_cursor_shape_xcursor("default");
            }
        }
    }

int WlrootsBackend::handle_cursor_shake_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        if (self->m_shake_magnify_target && (now_ms - self->m_last_shake_ms) >= 950) {
            self->m_shake_magnify_target = false;
        }
        const size_t prev_idx = self->m_cursor_size_idx;
        if (self->m_shake_magnify_target) {
            if (self->m_cursor_size_idx + 1 < kCursorSizeSteps.size()) {
                ++self->m_cursor_size_idx;
            }
        } else {
            if (self->m_cursor_size_idx > 0) {
                --self->m_cursor_size_idx;
            }
        }
        if (self->m_cursor_size_idx != prev_idx) {
            if (prev_idx == 0 && self->m_cursor_size_idx > 0) {
                log::info("[Cursor] Shake-to-magnify triggered (size {}px -> {}px)",
                          kCursorSizeSteps[0], kCursorSizeSteps[self->m_cursor_size_idx]);
            } else if (prev_idx > 0 && self->m_cursor_size_idx == 0) {
                log::info("[Cursor] Shake-to-magnify restored to {}px", kCursorSizeSteps[0]);
            }
            self->apply_active_cursor_visual();
        }
        if (self->m_shake_magnify_target || self->m_cursor_size_idx > 0) {
            if (self->m_cursor_shake_timer) {
                wl_event_source_timer_update(self->m_cursor_shake_timer, 24);
            }
        }
        return 0;
    }

void WlrootsBackend::update_cursor_shake_detector(double new_x, double new_y) noexcept {
        if (m_cursor_mode != CursorMode::Passthrough) {
            m_shake_dir = 0;
            m_shake_seg_dist = 0.0;
            m_shake_seg_dy = 0.0;
            m_shake_opp_accum = 0.0;
            m_shake_reversals.clear();
            m_shake_last_x = new_x;
            m_shake_last_y = new_y;
            return;
        }
        const int64_t now_ms = monotonic_ms();
        if (!m_shake_has_prev) {
            m_shake_has_prev = true;
            m_shake_last_x = new_x;
            m_shake_last_y = new_y;
            m_shake_seg_start_ms = now_ms;
            m_shake_last_motion_ms = now_ms;
            return;
        }
        const double dx = new_x - m_shake_last_x;
        const double dy = new_y - m_shake_last_y;
        m_shake_last_x = new_x;
        m_shake_last_y = new_y;

        if ((now_ms - m_shake_last_motion_ms) > 320) {
            m_shake_reversals.clear();
            m_shake_dir = 0;
            m_shake_seg_dist = 0.0;
            m_shake_seg_dy = 0.0;
            m_shake_opp_accum = 0.0;
            m_shake_seg_start_ms = now_ms;
        }
        if (dx == 0.0 && dy == 0.0) {
            return;
        }
        m_shake_last_motion_ms = now_ms;

        const int step_dir = (dx > 0.0) ? 1 : ((dx < 0.0) ? -1 : 0);
        if (step_dir == 0) {
            m_shake_seg_dy += std::abs(dy);
            return;
        }
        if (m_shake_dir == 0) {
            m_shake_dir = step_dir;
            m_shake_seg_dist = std::abs(dx);
            m_shake_seg_dy = std::abs(dy);
            m_shake_opp_accum = 0.0;
            m_shake_seg_start_ms = now_ms;
            return;
        }
        if (step_dir == m_shake_dir) {
            m_shake_seg_dist += std::abs(dx);
            m_shake_seg_dy += std::abs(dy);
            m_shake_opp_accum = 0.0;
            // Sustained unidirectional travel is deliberate panning, not a shake: clear stale reversals.
            if (m_shake_seg_dist > 360.0 || (now_ms - m_shake_seg_start_ms) > 360) {
                m_shake_reversals.clear();
            }
            return;
        }

        // Accumulate opposite-direction sub-pixel reports before committing a reversal so
        // 1000Hz high-polling mice and trackpads integrate smoothly without polluting vertical drift.
        m_shake_opp_accum += std::abs(dx);
        if (m_shake_opp_accum < 3.0) {
            return;
        }

        const double seg_ms = static_cast<double>(std::max<int64_t>(1, now_ms - m_shake_seg_start_ms));
        const double speed = m_shake_seg_dist / seg_ms;
        if (m_shake_seg_dist >= 22.0 && speed >= 0.35 && m_shake_seg_dist > (m_shake_seg_dy * 1.10)) {
            m_shake_reversals.push_back(now_ms);
            while (!m_shake_reversals.empty() && (now_ms - m_shake_reversals.front()) > 450) {
                m_shake_reversals.pop_front();
            }
            if (m_shake_reversals.size() >= 4) {
                const bool already_magnifying = m_shake_magnify_target;
                m_last_shake_ms = now_ms;
                m_shake_magnify_target = true;
                if (!already_magnifying && m_cursor_shake_timer) {
                    wl_event_source_timer_update(m_cursor_shake_timer, 16);
                }
            }
        } else if ((now_ms - m_shake_seg_start_ms) > 300) {
            m_shake_reversals.clear();
        }
        m_shake_dir = step_dir;
        m_shake_seg_dist = m_shake_opp_accum;
        m_shake_seg_dy = std::abs(dy);
        m_shake_opp_accum = 0.0;
        m_shake_seg_start_ms = now_ms;
    }

bool WlrootsBackend::is_fullscreen_space_active_on_cursor(double cx, double cy) noexcept {
        struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, cx, cy);
        if (!out) out = get_primary_output();
        if (!out) return false;
        OutputCompositeInfo info{};
        query_output_composite_info(out, info);
        return info.fullscreen_active;
    }

bool WlrootsBackend::is_point_blocked_by_overlay(double cx, double cy, bool skip_top_tree) const noexcept {
        if (!m_overlay_scene) return false;
        double hx = 0.0, hy = 0.0;
        struct wlr_scene_node* child = nullptr;
        wl_list_for_each_reverse(child, &m_overlay_scene->tree.children, link) {
            if (!child->enabled) continue;
            if (m_drag_icons_tree && child == &m_drag_icons_tree->node) continue;
            if (skip_top_tree && m_scene_tree_top && child == &m_scene_tree_top->node) continue;
            if (wlr_scene_node_at(child, cx - child->x, cy - child->y, &hx, &hy)) {
                return true;
            }
        }
        return false;
    }

bool WlrootsBackend::is_node_occluding_non_window(struct wlr_scene_node* node) const noexcept {
        for (struct wlr_scene_node* cur = node; cur != nullptr;
             cur = (cur->parent ? &cur->parent->node : nullptr)) {
            if ((m_scene_tree_popup && cur == &m_scene_tree_popup->node) ||
                (m_scene_tree_top && cur == &m_scene_tree_top->node) ||
                (m_scene_tree_overlay && cur == &m_scene_tree_overlay->node)) {
                return true;
            }
            if ((m_scene_tree_background && cur == &m_scene_tree_background->node) ||
                (m_scene_tree_bottom && cur == &m_scene_tree_bottom->node)) {
                return false;
            }
        }
        return false;
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_window_wrapper_from_node(struct wlr_scene_node* node) const noexcept {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr;
             cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& t : m_toplevels) {
                if (t && t->scene_tree && &t->scene_tree->node == cur) {
                    return t.get();
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && xw->scene_tree && &xw->scene_tree->node == cur) {
                    return xw.get();
                }
            }
        }
        return nullptr;
    }

uint32_t WlrootsBackend::detect_resize_edges(double cx, double cy, uint32_t active_ws,
                                 struct wlr_scene_node* topmost_node,
                                 WindowWrapperBase*& out_wrapper) const noexcept {
        static_assert(WLR_EDGE_NONE == tinexus::comp::resize_edge::None);
        static_assert(WLR_EDGE_TOP == tinexus::comp::resize_edge::Top);
        static_assert(WLR_EDGE_BOTTOM == tinexus::comp::resize_edge::Bottom);
        static_assert(WLR_EDGE_LEFT == tinexus::comp::resize_edge::Left);
        static_assert(WLR_EDGE_RIGHT == tinexus::comp::resize_edge::Right);

        out_wrapper = nullptr;

        WindowWrapperBase* topmost_owner = find_window_wrapper_from_node(topmost_node);
        const bool topmost_non_window_occluder =
            (topmost_owner == nullptr) && is_node_occluding_non_window(topmost_node);

        // Build front-to-back window list directly from the wlroots scene graph so stacking
        // order (native + XWayland mixed) and maximized/fullscreen occluders are always exact.
        std::vector<tinexus::comp::ResizeHitCandidate> front_to_back;
        front_to_back.reserve(m_toplevels.size() + m_xwayland_surfaces.size());

        auto try_append_node = [&](struct wlr_scene_node* node) {
            if (!node || !node->enabled) return;
            for (const auto& t : m_toplevels) {
                if (!t || !t->toplevel || !t->toplevel->base || !t->scene_tree) continue;
                if (&t->scene_tree->node != node) continue;
                if (t->is_closing || t->workspace_id != active_ws ||
                    t->state_machine.state() == WindowState::Minimized) {
                    return;
                }
                const int32_t gw = t->toplevel->base->current.geometry.width;
                const int32_t gh = t->toplevel->base->current.geometry.height;
                if (gw <= 0 || gh <= 0) return;
                const int32_t total_w = t->frame ? (gw + 2) : gw;
                const int32_t total_h = t->frame ? (gh + 30) : gh;
                front_to_back.push_back({
                    t.get(), t->scene_tree->node.x, t->scene_tree->node.y,
                    total_w, total_h, t->frame != nullptr,
                    !(t->is_fullscreen || t->is_maximized)
                });
                return;
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (!xw || !xw->xsurface || !xw->scene_tree) continue;
                if (&xw->scene_tree->node != node) continue;
                if (xw->is_closing || xw->workspace_id != active_ws ||
                    xw->state_machine.state() == WindowState::Minimized) {
                    return;
                }
                const int32_t gw = xw->xsurface->width;
                const int32_t gh = xw->xsurface->height;
                if (gw <= 0 || gh <= 0) return;
                const int32_t total_w = xw->frame ? (gw + 2) : gw;
                const int32_t total_h = xw->frame ? (gh + 30) : gh;
                front_to_back.push_back({
                    xw.get(), xw->scene_tree->node.x, xw->scene_tree->node.y,
                    total_w, total_h, xw->frame != nullptr,
                    !(xw->is_fullscreen || xw->is_maximized)
                });
                return;
            }
        };

        auto append_tree_front_to_back = [&](struct wlr_scene_tree* tree) {
            if (!tree || !tree->node.enabled) return;
            struct wlr_scene_node* child = nullptr;
            wl_list_for_each_reverse(child, &tree->children, link) {
                try_append_node(child);
            }
        };

        append_tree_front_to_back(m_scene_tree_fullscreen);
        if (struct wlr_scene_tree* ws_tree = WorkspaceManager::instance().get_workspace_scene_tree(active_ws)) {
            append_tree_front_to_back(ws_tree);
        }
        append_tree_front_to_back(m_scene_tree_normal);

        void* hit_ptr = nullptr;
        const uint32_t edges = tinexus::comp::detect_resize_edges_front_to_back(
            front_to_back, cx, cy, topmost_owner, topmost_non_window_occluder, hit_ptr);
        out_wrapper = static_cast<WindowWrapperBase*>(hit_ptr);
        return edges;
    }

void WlrootsBackend::handle_cursor_swipe_begin(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_swipe_begin_listener);
        auto* event = static_cast<struct wlr_pointer_swipe_begin_event*>(data);
        self->note_user_activity();

        log::info("[Gesture] Swipe begin: fingers={}", event->fingers);

        // Intercept 3- or 4-finger swipes unless locked or Alt+Tab is active.
        if ((event->fingers == 3 || event->fingers == 4) &&
            !self->m_is_locked && self->m_alttab_snapshot.empty()) {
            self->m_active_swipe_gesture = true;
            self->m_swipe_fingers = event->fingers;
            self->m_swipe_axis = SwipeAxis::Undecided;
            self->m_swipe_started_in_appgrid = self->m_shell_appgrid_blur_active;
            self->m_swipe_vertical_triggered = false;
            self->m_swipe_ws_engaged = false;
            self->m_swipe_accum_dx = 0.0;
            self->m_swipe_accum_dy = 0.0;
        } else {
            self->m_active_swipe_gesture = false;
            self->m_swipe_fingers = 0;
            if (self->m_pointer_gestures && self->m_seat) {
                wlr_pointer_gestures_v1_send_swipe_begin(self->m_pointer_gestures, self->m_seat,
                                                         event->time_msec, event->fingers);
            }
        }
    }

void WlrootsBackend::handle_cursor_swipe_update(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_swipe_update_listener);
        auto* event = static_cast<struct wlr_pointer_swipe_update_event*>(data);

        if (self->m_active_swipe_gesture) {
            self->m_swipe_accum_dx += event->dx;
            self->m_swipe_accum_dy += event->dy;

            if (self->m_swipe_axis == SwipeAxis::Undecided) {
                const double abs_x = std::abs(self->m_swipe_accum_dx);
                const double abs_y = std::abs(self->m_swipe_accum_dy);
                if (std::max(abs_x, abs_y) >= 10.0) {
                    if (abs_y > abs_x * 1.1) {
                        self->m_swipe_axis = SwipeAxis::Vertical;
                    } else {
                        self->m_swipe_axis = SwipeAxis::Horizontal;
                        if (!self->m_swipe_started_in_appgrid && !self->m_shell_appgrid_blur_active) {
                            self->dismiss_transient_layer_menus();
                            self->m_swipe_ws_engaged = true;
                            WorkspaceManager::instance().begin_gesture_swipe();
                            WorkspaceManager::instance().update_gesture_swipe(self->m_swipe_accum_dx, event->time_msec);
                        }
                    }
                }
                return;
            }

            if (self->m_swipe_axis == SwipeAxis::Vertical) {
                if (!self->m_swipe_vertical_triggered) {
                    const auto act = tinexus::comp::decide_vertical_swipe(
                        self->m_swipe_fingers,
                        self->m_swipe_accum_dy,
                        false,
                        self->m_shell_appgrid_blur_active,
                        !self->m_alttab_snapshot.empty(),
                        self->m_is_locked);
                    if (act == tinexus::comp::VerticalSwipeAction::OpenAppGrid && TinexusServer::instance()) {
                        self->dismiss_transient_layer_menus();
                        TinexusServer::instance()->notify_app_grid_gesture(
                            static_cast<uint8_t>(tinexus::ipcd::protocol::AppGridGestureAction::Open));
                        self->m_swipe_vertical_triggered = true;
                    } else if (act == tinexus::comp::VerticalSwipeAction::CloseAppGrid && TinexusServer::instance()) {
                        TinexusServer::instance()->notify_app_grid_gesture(
                            static_cast<uint8_t>(tinexus::ipcd::protocol::AppGridGestureAction::Close));
                        self->m_swipe_vertical_triggered = true;
                    } else if (act == tinexus::comp::VerticalSwipeAction::ShowDesktop) {
                        self->dismiss_transient_layer_menus();
                        self->show_desktop_minimize();
                        self->m_swipe_vertical_triggered = true;
                    } else if (act == tinexus::comp::VerticalSwipeAction::RestoreDesktop) {
                        self->show_desktop_restore();
                        self->m_swipe_vertical_triggered = true;
                    }
                }
                return;
            }

            if (self->m_swipe_axis == SwipeAxis::Horizontal && self->m_swipe_ws_engaged) {
                WorkspaceManager::instance().update_gesture_swipe(event->dx, event->time_msec);
            }
        } else {
            if (self->m_pointer_gestures && self->m_seat) {
                wlr_pointer_gestures_v1_send_swipe_update(self->m_pointer_gestures, self->m_seat,
                                                          event->time_msec, event->dx, event->dy);
            }
        }
    }

void WlrootsBackend::handle_cursor_swipe_end(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_swipe_end_listener);
        auto* event = static_cast<struct wlr_pointer_swipe_end_event*>(data);

        log::info("[Gesture] Swipe end: cancelled={}", event->cancelled);

        if (self->m_active_swipe_gesture) {
            if (self->m_swipe_axis == SwipeAxis::Horizontal) {
                if (self->m_swipe_ws_engaged) {
                    WorkspaceManager::instance().end_gesture_swipe(event->cancelled);
                } else if (!event->cancelled && (self->m_swipe_started_in_appgrid || self->m_shell_appgrid_blur_active) &&
                           std::abs(self->m_swipe_accum_dx) >= 24.0 && TinexusServer::instance()) {
                    const auto act = (self->m_swipe_accum_dx < 0.0)
                        ? tinexus::ipcd::protocol::AppGridGestureAction::NextCard
                        : tinexus::ipcd::protocol::AppGridGestureAction::PrevCard;
                    TinexusServer::instance()->notify_app_grid_gesture(static_cast<uint8_t>(act));
                }
            } else if (self->m_swipe_axis == SwipeAxis::Vertical && !event->cancelled && !self->m_swipe_vertical_triggered) {
                const auto act = tinexus::comp::decide_vertical_swipe(
                    self->m_swipe_fingers,
                    self->m_swipe_accum_dy,
                    true,
                    self->m_shell_appgrid_blur_active,
                    !self->m_alttab_snapshot.empty(),
                    self->m_is_locked);
                if (act == tinexus::comp::VerticalSwipeAction::OpenAppGrid && TinexusServer::instance()) {
                    self->dismiss_transient_layer_menus();
                    TinexusServer::instance()->notify_app_grid_gesture(
                        static_cast<uint8_t>(tinexus::ipcd::protocol::AppGridGestureAction::Open));
                } else if (act == tinexus::comp::VerticalSwipeAction::CloseAppGrid && TinexusServer::instance()) {
                    TinexusServer::instance()->notify_app_grid_gesture(
                        static_cast<uint8_t>(tinexus::ipcd::protocol::AppGridGestureAction::Close));
                } else if (act == tinexus::comp::VerticalSwipeAction::ShowDesktop) {
                    self->dismiss_transient_layer_menus();
                    self->show_desktop_minimize();
                } else if (act == tinexus::comp::VerticalSwipeAction::RestoreDesktop) {
                    self->show_desktop_restore();
                }
            }
            self->m_active_swipe_gesture = false;
            self->m_swipe_fingers = 0;
            self->m_swipe_axis = SwipeAxis::Undecided;
            self->m_swipe_started_in_appgrid = false;
            self->m_swipe_vertical_triggered = false;
            self->m_swipe_ws_engaged = false;
            self->m_swipe_accum_dx = 0.0;
            self->m_swipe_accum_dy = 0.0;
        } else {
            if (self->m_pointer_gestures && self->m_seat) {
                wlr_pointer_gestures_v1_send_swipe_end(self->m_pointer_gestures, self->m_seat,
                                                       event->time_msec, event->cancelled);
            }
        }
    }


void WlrootsBackend::mark_all_outputs_overlay_dirty(bool schedule_frame) {
        for (auto& out : m_outputs) {
            if (out) {
                out->mark_overlay_dirty(schedule_frame);
            }
        }
    }

void WlrootsBackend::mark_output_overlay_dirty(struct wlr_output* output, bool schedule_frame) {
        if (!output) {
            mark_all_outputs_overlay_dirty(schedule_frame);
            return;
        }
        for (auto& out : m_outputs) {
            if (out && out->get_wlr_output() == output) {
                out->mark_overlay_dirty(schedule_frame);
                return;
            }
        }
    }

void WlrootsBackend::mark_layer_namespace_outputs_dirty(const char* ns_a, const char* ns_b, bool schedule_frame) {
        bool found = false;
        for (const auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->output || !lw->layer_surface->wl_namespace) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if ((ns_a && std::strcmp(ns, ns_a) == 0) || (ns_b && std::strcmp(ns, ns_b) == 0)) {
                mark_output_overlay_dirty(lw->layer_surface->output, schedule_frame);
                found = true;
            }
        }
        if (!found) {
            mark_all_outputs_overlay_dirty(schedule_frame);
        }
    }

void WlrootsBackend::update_snap_preview(SnapMode new_snap, struct wlr_output* out) {
        struct wlr_output* prev_out = m_snap_preview_output;
        if (new_snap != SnapMode::None && out != nullptr) {
            const bool changed = (m_snap_preview_mode != new_snap) ||
                                 (m_snap_preview_output != out) ||
                                 !m_snap_preview_visible;
            if (changed) {
                if (!m_snap_preview_visible && m_snap_preview_spring.value <= 0.001) {
                    m_snap_preview_spring.reset(0.0, 1.0);
                } else {
                    m_snap_preview_spring.target = 1.0;
                }
                m_snap_preview_visible   = true;
                m_snap_preview_mode      = new_snap;
                set_snap_preview_output(out);
                m_snap_preview_animating = true;
                if (prev_out && prev_out != out) {
                    mark_output_overlay_dirty(prev_out, true);
                }
                mark_output_overlay_dirty(out, true);
            }
        } else {
            if (m_snap_preview_visible) {
                m_snap_preview_visible   = false;
                m_snap_preview_spring.target = 0.0;
                m_snap_preview_animating = true;
                mark_output_overlay_dirty(prev_out, true);
            }
        }
    }

void WlrootsBackend::query_output_composite_info(struct wlr_output* output,
                                     OutputCompositeInfo& out_info) {
        out_info = OutputCompositeInfo{};
        out_info.overlay_scene  = m_overlay_scene;
        out_info.top_layer_tree = m_scene_tree_top;

        auto& ws_mgr = WorkspaceManager::instance();
        const bool in_space_transition = ws_mgr.has_active_animation() || ws_mgr.in_gesture();
        const uint32_t active_ws_id = ws_mgr.active_workspace_id();

        // Fullscreen scanout bypass & chrome hiding ONLY apply when settled on the active Space
        if (!in_space_transition) {
            for (const auto& top : m_toplevels) {
                if (top && top->is_fullscreen && top->workspace_id == active_ws_id) {
                    struct wlr_output* top_out = get_output_for_toplevel(top.get());
                    if (top_out == output) { out_info.fullscreen_active = true; break; }
                }
            }
            if (!out_info.fullscreen_active) {
                for (const auto& xw : m_xwayland_surfaces) {
                    if (xw && xw->is_fullscreen && xw->workspace_id == active_ws_id) {
                        struct wlr_output* xw_out = get_output_for_xwayland(xw.get());
                        if (xw_out == output) { out_info.fullscreen_active = true; break; }
                    }
                }
            }
        }

        // Modal / visible overlay check
        out_info.is_locked = m_is_locked;
        if (m_is_locked) {
            out_info.has_modal_overlay   = true;
            out_info.has_visible_overlay = true;
        }
        if (!m_alttab_snapshot.empty()) {
            out_info.has_modal_overlay   = true;
            out_info.has_visible_overlay = true;
        }
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            if (!lw->layer_surface->surface->mapped) continue;
            if (lw->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY) {
                out_info.has_modal_overlay   = true;
                out_info.has_visible_overlay = true;
            } else if (lw->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
                out_info.has_visible_overlay = true;
            }
        }
        if (m_snap_preview_mode != SnapMode::None &&
            (m_snap_preview_visible || m_snap_preview_spring.value > 0.001)) {
            out_info.has_snap_preview = true;
            out_info.has_visible_overlay = true;
        }

        // Build blur_targets from blur-registered layer surfaces & toplevels on this output
        const float scale = output->scale > 0.0f ? output->scale : 1.0f;
        struct wlr_box out_box{};
        wlr_output_layout_get_box(m_output_layout, output, &out_box);

        auto emit_blur_box = [&](int32_t sx, int32_t sy, int32_t rw, int32_t rh,
                                 float corner_r_logical, uint32_t tint_hex, int32_t radius) {
            if (rw <= 0 || rh <= 0) return;
            BlurTargetBox tb{};
            tb.x      = static_cast<int32_t>(std::lround((sx - out_box.x) * scale));
            tb.y      = static_cast<int32_t>(std::lround((sy - out_box.y) * scale));
            tb.width  = static_cast<int32_t>(std::lround(rw * scale));
            tb.height = static_cast<int32_t>(std::lround(rh * scale));
            tb.corner_radius = corner_r_logical * scale;
            const float a = static_cast<float>(tint_hex & 0xFF) / 255.0f;
            const float r = static_cast<float>((tint_hex >> 24) & 0xFF) / 255.0f;
            const float g = static_cast<float>((tint_hex >> 16) & 0xFF) / 255.0f;
            const float b = static_cast<float>((tint_hex >> 8) & 0xFF) / 255.0f;
            // kCompositeFragSrc performs mix(rgb, u_tint.rgb, u_tint.a) expecting straight RGB
            tb.tint_rgba[0] = r;
            tb.tint_rgba[1] = g;
            tb.tint_rgba[2] = b;
            tb.tint_rgba[3] = a;
            tb.vibrancy = BlurManager::instance().config().vibrancy;
            tb.opacity  = 1.0f;
            tb.radius   = radius > 0 ? radius : 24;
            tb.is_snap_preview = false;
            out_info.blur_targets.push_back(tb);
        };

        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            struct wlr_surface* surf = lw->layer_surface->surface;
            if (!surf->mapped) continue;
            if (lw->layer_surface->output != output) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            const std::string ns_str = ns ? ns : "";
            const bool is_blurred = BlurManager::instance().is_surface_blurred(surf) ||
                                    (!BlurManager::instance().is_surface_explicitly_unset(surf) &&
                                     BlurManager::instance().is_namespace_blurred(ns_str));
            if (!is_blurred) continue;

            struct wlr_scene_layer_surface_v1* sl = lw->scene_layer;
            if (!sl || !sl->tree) continue;
            int sx = 0, sy = 0;
            wlr_scene_node_coords(&sl->tree->node, &sx, &sy);
            const int sw = static_cast<int>(surf->current.width);
            const int sh = static_cast<int>(surf->current.height);
            if (sw <= 0 || sh <= 0) continue;

            float cr = 0.0f;
            if (ns && (strcmp(ns, "tinexus-dock") == 0 || strcmp(ns, "dock") == 0)) cr = 22.0f;
            else if (ns && (strcmp(ns, "dock-menu") == 0 || strcmp(ns, "dock-stacks") == 0)) cr = 14.0f;
            else if (ns && (strcmp(ns, "tinexus-launcher") == 0 || strcmp(ns, "launcher") == 0)) cr = 18.0f;
            else if (ns && (strcmp(ns, "tinexus-notifications") == 0 || strcmp(ns, "notifications") == 0)) cr = 16.0f;
            else if (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0 || strcmp(ns, "tinexus-panel") == 0)) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-tray-popup") == 0) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-alttab") == 0) cr = 28.0f;
            else if (ns && strcmp(ns, "tinexus-desktop-menu") == 0) cr = 12.0f;

            const BlurSurfaceState* st = BlurManager::instance().get_surface_state(surf);
            const bool is_tray_popup_ns = (ns && strcmp(ns, "tinexus-tray-popup") == 0);
            const bool is_desktop_menu_ns = (ns && strcmp(ns, "tinexus-desktop-menu") == 0);
            if (is_desktop_menu_ns && lw->layer_surface->current.layer < ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
                // Backdrop-scene layers (BACKGROUND/BOTTOM) would have their own pixels blurred by Pass 2b.
                continue;
            }
            const bool is_dock_ns_tint = (ns && (strcmp(ns, "dock") == 0 || strcmp(ns, "tinexus-dock") == 0));
            const bool is_launcher_ns_tint = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            const bool is_notif_ns_tint = (ns && (strcmp(ns, "notifications") == 0 || strcmp(ns, "tinexus-notifications") == 0));
            const auto ns_blur_it = m_surface_blur_regions.find(ns_str);
            const bool has_ipc_blur_regions = (ns_blur_it != m_surface_blur_regions.end());
            if ((is_tray_popup_ns || is_desktop_menu_ns) && !has_ipc_blur_regions && !(st && st->has_custom_region)) {
                // Full-screen overlay: never blur unless client sent a tight custom region
                continue;
            }
            const bool has_tight_region = has_ipc_blur_regions ||
                                          (st && st->has_custom_region) ||
                                          (is_dock_ns_tint && m_has_dock_blur_rect) ||
                                          (is_launcher_ns_tint && m_has_launcher_blur_rect);
            if (is_notif_ns_tint && !has_tight_region) {
                // Avoid accidental full-screen blur for notifications without a tight region
                continue;
            }
            const bool is_alttab_ns_tint = (ns && strcmp(ns, "tinexus-alttab") == 0);
            const bool clear_qml_owned_tint =
                is_tray_popup_ns || is_desktop_menu_ns || is_alttab_ns_tint ||
                (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0)) ||
                ((is_dock_ns_tint || is_launcher_ns_tint || is_notif_ns_tint) && has_tight_region);

            const uint32_t tint_hex = clear_qml_owned_tint
                ? 0x00000000u
                : (st ? st->tint : BlurManager::instance().config().tint);
            const int32_t radius = st ? st->radius : BlurManager::instance().config().radius;
            if (st && st->corner_radius > 0.0f) {
                cr = st->corner_radius;
            }

            const bool is_launcher_ns = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            const bool launcher_blur_allowed = is_launcher_ns && (
                (m_has_launcher_blur_rect && m_launcher_blur_visible && m_launcher_blur_w > 0 && m_launcher_blur_h > 0) ||
                (!m_has_launcher_blur_rect && st && st->has_custom_region));
            if (is_launcher_ns && m_has_launcher_blur_rect && !launcher_blur_allowed) {
                continue;
            }
            if (launcher_blur_allowed && sw >= out_box.width - 4 && sh >= out_box.height - 4) {
                BlurTargetBox backdrop_tb{};
                backdrop_tb.x = static_cast<int32_t>(std::lround((sx - out_box.x) * scale));
                backdrop_tb.y = static_cast<int32_t>(std::lround((sy - out_box.y) * scale));
                backdrop_tb.width = static_cast<int32_t>(std::lround(sw * scale));
                backdrop_tb.height = static_cast<int32_t>(std::lround(sh * scale));
                backdrop_tb.corner_radius = 0.0f;
                if (m_dark_mode) {
                    backdrop_tb.tint_rgba[0] = 26.0f / 255.0f;
                    backdrop_tb.tint_rgba[1] = 25.0f / 255.0f;
                    backdrop_tb.tint_rgba[2] = 23.0f / 255.0f;
                    backdrop_tb.tint_rgba[3] = 0.24f;
                } else {
                    backdrop_tb.tint_rgba[0] = 248.0f / 255.0f;
                    backdrop_tb.tint_rgba[1] = 247.0f / 255.0f;
                    backdrop_tb.tint_rgba[2] = 243.0f / 255.0f;
                    backdrop_tb.tint_rgba[3] = 0.22f;
                }
                backdrop_tb.vibrancy = 1.08f;
                backdrop_tb.opacity = 1.0f;
                backdrop_tb.radius = 7;
                backdrop_tb.is_snap_preview = false;
                out_info.blur_targets.push_back(backdrop_tb);
            }

            if (has_ipc_blur_regions) {
                const auto& entry = ns_blur_it->second;
                if (!entry.has_active || !entry.active.visible || entry.active.rects.empty()) {
                    continue;
                }
                for (const auto& br : entry.active.rects) {
                    const int rx0 = std::max(0, br.x);
                    const int ry0 = std::max(0, br.y);
                    const int rx1 = std::min(sw, br.x + br.w);
                    const int ry1 = std::min(sh, br.y + br.h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    const float eff_op = std::clamp(br.opacity, 0.0f, 1.0f);
                    if (eff_op <= 0.005f) continue;
                    const float rect_cr = (br.corner_radius >= 0.0f) ? br.corner_radius : cr;
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    if (!out_info.blur_targets.empty()) {
                        out_info.blur_targets.back().opacity = eff_op;
                    }
                }
                continue;
            }

            if (st && st->has_custom_region) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(
                    const_cast<pixman_region32_t*>(&st->region), &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    float rect_cr = cr;
                    if (ns && (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0) &&
                        ry0 == 0 && rw >= (sw - 4) && (rh <= 36 || rh >= (sh - 4))) {
                        rect_cr = 0.0f;
                    } else if (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0)) {
                        rect_cr = (rh <= 64) ? std::min(28.0f, static_cast<float>(rh) * 0.5f) : 18.0f;
                    }
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                }
                continue;
            }

            const bool is_dock_ns = (ns && (strcmp(ns, "dock") == 0 || strcmp(ns, "tinexus-dock") == 0));
            if (is_dock_ns && m_shell_appgrid_blur_active) {
                continue;
            }
            if (is_dock_ns && m_has_dock_blur_rect) {
                if (m_dock_blur_visible && m_dock_blur_w > 0 && m_dock_blur_h > 0) {
                    const int rx0 = std::max(0, m_dock_blur_x);
                    const int ry0 = std::max(0, m_dock_blur_y);
                    const int rx1 = std::min(sw, m_dock_blur_x + m_dock_blur_w);
                    const int ry1 = std::min(sh, m_dock_blur_y + m_dock_blur_h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw > 0 && rh > 0) {
                        const float rect_cr = (m_dock_blur_radius > 0.0f) ? m_dock_blur_radius : cr;
                        emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    }
                }
                continue;
            }

            const bool uses_input_mask = (ns && (strcmp(ns, "dock") == 0 ||
                                                 strcmp(ns, "tinexus-dock") == 0 ||
                                                 strcmp(ns, "tinexus-shell") == 0 ||
                                                 strcmp(ns, "topbar") == 0));
            if (uses_input_mask) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(&surf->input_region, &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw <= 0 || rh <= 0) continue;
                    // Top bar strip uses crisp square corners while notch/flyouts stay rounded
                    float rect_cr = cr;
                    const bool is_shell_ns_blur = (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "topbar") == 0);
                    const bool is_full_appgrid_blur = is_shell_ns_blur && (rh >= sh - 4);
                    if (is_shell_ns_blur &&
                        ry0 == 0 && rw >= (sw - 4) && (rh <= 36 || rh >= (sh - 4))) {
                        rect_cr = 0.0f;
                    }
                    if (is_full_appgrid_blur &&
                        (!m_shell_appgrid_blur_active || m_shell_appgrid_blur_opacity <= 0.001f)) {
                        continue;
                    }
                    emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    if (is_full_appgrid_blur && !out_info.blur_targets.empty()) {
                        out_info.blur_targets.back().opacity = m_shell_appgrid_blur_opacity;
                    }
                }
                continue;
            }

            if (is_launcher_ns) {
                if (m_has_launcher_blur_rect && m_launcher_blur_visible && m_launcher_blur_w > 0 && m_launcher_blur_h > 0) {
                    const int rx0 = std::max(0, m_launcher_blur_x);
                    const int ry0 = std::max(0, m_launcher_blur_y);
                    const int rx1 = std::min(sw, m_launcher_blur_x + m_launcher_blur_w);
                    const int ry1 = std::min(sh, m_launcher_blur_y + m_launcher_blur_h);
                    const int rw  = rx1 - rx0;
                    const int rh  = ry1 - ry0;
                    if (rw > 0 && rh > 0) {
                        const float rect_cr = (m_launcher_blur_radius > 0.0f) ? m_launcher_blur_radius : cr;
                        emit_blur_box(sx + rx0, sy + ry0, rw, rh, rect_cr, tint_hex, radius);
                    }
                }
                continue;
            }

            if (ns && strcmp(ns, "tinexus-alttab") == 0) {
                continue;
            }

            emit_blur_box(sx, sy, sw, sh, cr, tint_hex, radius);
        }

        // Also support org_kde_kwin_blur on mapped non-layer-shell toplevel windows
        for (const auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->toplevel->base->surface) continue;
            struct wlr_surface* surf = top->toplevel->base->surface;
            if (!surf->mapped || !top->scene_tree) continue;
            if (!BlurManager::instance().is_surface_blurred(surf)) continue;
            if (get_output_for_toplevel(top.get()) != output) continue;

            const BlurSurfaceState* st = BlurManager::instance().get_surface_state(surf);
            const uint32_t tint_hex = st ? st->tint : BlurManager::instance().config().tint;
            const int32_t radius = st ? st->radius : BlurManager::instance().config().radius;
            const float cr = (st && st->corner_radius > 0.0f) ? st->corner_radius : 12.0f;
            const int sw = static_cast<int>(surf->current.width);
            const int sh = static_cast<int>(surf->current.height);
            const bool has_decor_offset = (top->frame && !top->is_fullscreen);
            int sx = top->scene_tree->node.x + (has_decor_offset ? 1 : 0);
            int sy = top->scene_tree->node.y + (has_decor_offset ? 29 : 0);

            if (st && st->has_custom_region) {
                int n_rects = 0;
                const pixman_box32_t* rects = pixman_region32_rectangles(
                    const_cast<pixman_region32_t*>(&st->region), &n_rects);
                for (int i = 0; i < n_rects; ++i) {
                    const int rx0 = std::max(0, rects[i].x1);
                    const int ry0 = std::max(0, rects[i].y1);
                    const int rx1 = std::min(sw, rects[i].x2);
                    const int ry1 = std::min(sh, rects[i].y2);
                    emit_blur_box(sx + rx0, sy + ry0, rx1 - rx0, ry1 - ry0, cr, tint_hex, radius);
                }
            } else {
                emit_blur_box(sx, sy, sw, sh, cr, tint_hex, radius);
            }
        }

        // Snap preview composite box (sprung frosted-glass preview on dragged output)
        if (m_snap_preview_mode != SnapMode::None &&
            (m_snap_preview_visible || m_snap_preview_spring.value > 0.001) &&
            m_snap_preview_output == output) {
            OutputGeometry og = get_output_geometry(output);
            WorkArea wa = og.work_area();
            WindowBox sb = WindowStateMachine::compute_snap_box(m_snap_preview_mode, wa);
            const double spring_v = std::clamp(m_snap_preview_spring.value, 0.0, 1.0);
            const int32_t inset = static_cast<int32_t>(std::lround(16.0 - 12.0 * spring_v));
            const int32_t px = sb.x + inset;
            const int32_t py = sb.y + inset;
            const int32_t pw = std::max(1, sb.width - 2 * inset);
            const int32_t ph = std::max(1, sb.height - 2 * inset);
            float sp_opacity = static_cast<float>(spring_v);
            BlurTargetBox prev_box{};
            prev_box.x      = static_cast<int32_t>(std::lround((px - out_box.x) * scale));
            prev_box.y      = static_cast<int32_t>(std::lround((py - out_box.y) * scale));
            prev_box.width  = static_cast<int32_t>(std::lround(pw * scale));
            prev_box.height = static_cast<int32_t>(std::lround(ph * scale));
            prev_box.corner_radius = 12.0f * scale;
            prev_box.tint_rgba[0] = 0.32f * 0.26f * sp_opacity;
            prev_box.tint_rgba[1] = 0.56f * 0.26f * sp_opacity;
            prev_box.tint_rgba[2] = 0.88f * 0.26f * sp_opacity;
            prev_box.tint_rgba[3] = 0.26f * sp_opacity;
            prev_box.vibrancy      = 1.15f;
            prev_box.opacity       = sp_opacity;
            prev_box.radius        = 24;
            prev_box.is_snap_preview = true;
            out_info.snap_preview_box = prev_box;
            out_info.blur_targets.push_back(prev_box);
        }
    }

struct wlr_scene* WlrootsBackend::get_overlay_scene() const noexcept {
        return m_overlay_scene;
    }

bool WlrootsBackend::has_active_overlay_animations() const {
        return m_snap_preview_animating;
    }

bool WlrootsBackend::can_use_gpu_previews() const noexcept {
        return m_wlr_renderer &&
               wlr_renderer_is_gles2(m_wlr_renderer) &&
               BlurManager::instance().is_gles2_ready() &&
               !BlurManager::instance().is_software_gl() &&
               !m_live_preview_sw_fallback &&
               m_preview_shm_reader.is_open();
    }

bool WlrootsBackend::is_live_preview_gpu_active() const noexcept {
        return can_use_gpu_previews() && m_preview_shell_acked_gpu;
    }

void WlrootsBackend::log_preview_mode_status(const char* reason) const noexcept {
        const bool gpu_active = is_live_preview_gpu_active();
        const bool shm_open = m_preview_shm_reader.is_open();
        const bool sw_gl = BlurManager::instance().is_software_gl();
        const std::string ren = BlurManager::instance().gl_renderer_string();
        log::info("[PreviewMode] reason='{}' active_path={} shm_open={} shell_ack={} sw_gl={} sw_fallback={} hq_filter={} renderer='{}'",
                  reason ? reason : "state",
                  gpu_active ? "gpu" : "shm",
                  shm_open,
                  m_preview_shell_acked_gpu,
                  sw_gl,
                  m_live_preview_sw_fallback,
                  m_preview_hq_filter,
                  ren.empty() ? "pixman/none" : ren);
    }

void WlrootsBackend::set_preview_slots_shm_name(const std::string& shm_name) noexcept {
        if (shm_name.empty()) return;
        // Defense in depth: refuse takeover while a different live owner PID still holds the slot table.
        if (m_preview_shm_reader.is_open() && m_preview_shm_reader.shm_name() != shm_name) {
            const uint64_t existing_pid = m_preview_shm_reader.surface_pid();
            if (existing_pid > 0 && ::kill(static_cast<pid_t>(existing_pid), 0) == 0) {
                log::warn("[LivePreview] Refusing preview SHM takeover '{}' while owner pid={} is alive ('{}')",
                          shm_name, existing_pid, m_preview_shm_reader.shm_name());
                return;
            }
        }
        m_preview_shell_acked_gpu = false;
        if (m_preview_shm_reader.open(shm_name)) {
            log::info("[LivePreview] Opened preview slot SHM '{}' (can_use_gpu={})",
                      shm_name, can_use_gpu_previews());
            log_preview_mode_status("shm-opened");
            mark_all_outputs_overlay_dirty(true);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_preview_mode_state(can_use_gpu_previews());
            }
        } else {
            log::warn("[LivePreview] Failed to open preview slot SHM '{}'", shm_name);
            log_preview_mode_status("shm-open-failed");
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_preview_mode_state(false);
            }
        }
        update_thumb_timer_state();
    }

void WlrootsBackend::on_shell_client_disconnected(uint32_t owner_pid) noexcept {
        m_preview_shm_reader.close();
        m_preview_shell_acked_gpu = false;
        m_shell_appgrid_blur_active = false;
        m_shell_appgrid_blur_opacity = 0.0f;
        m_surface_blur_regions.erase("tinexus-shell");
        m_surface_blur_regions.erase("tinexus-alttab");

        if (m_swipe_ws_engaged) {
            WorkspaceManager::instance().end_gesture_swipe(true);
            m_swipe_ws_engaged = false;
        }
        m_active_swipe_gesture = false;
        m_swipe_axis = SwipeAxis::Undecided;
        m_swipe_started_in_appgrid = false;
        m_swipe_vertical_triggered = false;
        m_swipe_accum_dx = 0.0;
        m_swipe_accum_dy = 0.0;

        if (m_seat && m_seat->keyboard_state.focused_surface) {
            struct wl_resource* res = m_seat->keyboard_state.focused_surface->resource;
            if (res && owner_pid != 0) {
                pid_t focused_pid = 0;
                wl_client_get_credentials(wl_resource_get_client(res), &focused_pid, nullptr, nullptr);
                if (focused_pid == static_cast<pid_t>(owner_pid)) {
                    wlr_seat_keyboard_clear_focus(m_seat);
                }
            }
        }

        sync_dock_layer_visibility();
        update_thumb_timer_state();
        mark_all_outputs_overlay_dirty(true);
        log::info("[LivePreview] Shell client disconnected (pid={}) — reset preview SHM, overview/blur state, and gesture/focus grabs",
                  owner_pid);
        log_preview_mode_status("shell-disconnected");
    }

void WlrootsBackend::on_preview_client_ack(bool live_gpu_active, uint32_t session_id) noexcept {
        (void)session_id;
        m_preview_shell_acked_gpu = (live_gpu_active && can_use_gpu_previews());
        log_preview_mode_status(live_gpu_active ? "shell-ack-gpu" : "shell-ack-shm");
        update_thumb_timer_state();
        mark_all_outputs_overlay_dirty(true);
    }

void WlrootsBackend::maybe_retry_gpu_preview_after_backoff(int64_t now_ms) noexcept {
        if (!m_live_preview_sw_fallback || !m_preview_shm_reader.is_open()) return;
        if (!m_wlr_renderer || !wlr_renderer_is_gles2(m_wlr_renderer) ||
            !BlurManager::instance().is_gles2_ready() ||
            BlurManager::instance().is_software_gl()) {
            return;
        }
        if (now_ms < m_preview_retry_after_ms) return;
        m_live_preview_sw_fallback = false;
        m_preview_slow_frames = 0;
        m_preview_fast_frames = 0;
        m_preview_hq_filter = !BlurManager::instance().is_virtual_gl();
        m_preview_shell_acked_gpu = false;
        log::info("[PreviewMode] Backoff elapsed — retrying live GPU preview path (hq_filter={})",
                  m_preview_hq_filter);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_preview_mode_state(can_use_gpu_previews());
        }
        update_thumb_timer_state();
    }

void WlrootsBackend::send_surface_tree_frame_done(struct wlr_surface* root, const struct timespec* now) noexcept {
        if (!root || !now) return;
        wlr_surface_for_each_surface(root,
            [](struct wlr_surface* s, int /*sx*/, int /*sy*/, void* data) {
                if (!s || !s->mapped) return;
                wlr_surface_send_frame_done(s, static_cast<const struct timespec*>(data));
            }, const_cast<struct timespec*>(now));
    }

void WlrootsBackend::render_output_lock_surfaces(struct wlr_output* output,
                                     struct wlr_render_pass* pass,
                                     int32_t fb_w,
                                     int32_t fb_h) {
        if (!output || !pass) return;
        for (const auto& ls : m_lock_surfaces) {
            if (!ls || !ls->lock_surface || !ls->lock_surface->surface) continue;
            if (ls->lock_surface->output != output) continue;
            struct wlr_surface* surf = ls->lock_surface->surface;
            struct wlr_texture* tex = wlr_surface_get_texture(surf);
            if (!tex) continue;
            struct wlr_render_texture_options opts{};
            opts.texture = tex;
            opts.dst_box = {0, 0, fb_w, fb_h};
            opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
            opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
            wlr_render_pass_add_texture(pass, &opts);
        }
    }

bool WlrootsBackend::render_output_live_previews(struct wlr_output* output,
                                     struct wlr_renderer* renderer,
                                     struct wlr_buffer* dst_buffer,
                                     const struct timespec& now) {
        if (!output || !renderer || !dst_buffer) return false;
        if (!is_live_preview_gpu_active() || !m_preview_shm_reader.is_open()) return false;
        if (m_is_locked || m_shutting_down) return false;

        std::vector<tinexus::common::shm::PreviewSlotEntry> slots;
        bool active = false;
        float scene_w = 0.0f;
        float scene_h = 0.0f;
        if (!m_preview_shm_reader.read_snapshot(slots, active, &scene_w, &scene_h) || !active || slots.empty()) {
            return false;
        }

        const int64_t start_us = monotonic_us_now();
        const int64_t now_ms = monotonic_ms_now();
        const float out_scale = (output->scale > 0.0f) ? output->scale : 1.0f;
        // Use the shell's published logical scene dimensions whenever available so scale
        // transitions (100% -> 125% -> 200%) have zero-frame drift before the shell commits.
        const float scale_x = (scene_w > 1.0f && dst_buffer->width > 0)
            ? (static_cast<float>(dst_buffer->width) / scene_w) : out_scale;
        const float scale_y = (scene_h > 1.0f && dst_buffer->height > 0)
            ? (static_cast<float>(dst_buffer->height) / scene_h) : out_scale;
        const float scale_r = 0.5f * (scale_x + scale_y);

        // Multi-output guard: draw Overview/Alt+Tab preview slots strictly on the output
        // that currently hosts the matching mapped layer surface so secondary monitors
        // never display stray floating preview quads without chrome.
        bool output_has_shell = false;
        bool output_has_alttab = false;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface || !lw->layer_surface->surface->mapped) {
                continue;
            }
            if (lw->layer_surface->output != output) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if (!ns) continue;
            if (strcmp(ns, "tinexus-shell") == 0) output_has_shell = true;
            else if (strcmp(ns, "tinexus-alttab") == 0) output_has_alttab = true;
        }
        if (!output_has_shell && !output_has_alttab) {
            return false;
        }

        // Sort strictly ascending by z_order so front cards always draw over back cards.
        std::stable_sort(slots.begin(), slots.end(),
            [](const auto& a, const auto& b) { return a.z_order < b.z_order; });

        struct LiveBufItem {
            struct wlr_texture* borrowed_tex{nullptr};
            struct wlr_buffer* buf{nullptr};
            int32_t lx{0};
            int32_t ly{0};
            int32_t dw{0};
            int32_t dh{0};
            struct wlr_fbox src_box{};
            float opacity{1.0f};
            bool force_opaque{false};
        };
        struct LiveCollectCtx {
            std::vector<LiveBufItem> items;
            int32_t origin_x{0};
            int32_t origin_y{0};
        };

        auto find_window_by_id = [&](uint64_t wid,
                                     struct wlr_surface*& out_root,
                                     struct wlr_scene_tree*& out_tree,
                                     TinexusWindowFrame*& out_ssd_frame,
                                     int32_t& out_w,
                                     int32_t& out_h,
                                     int32_t& out_gx,
                                     int32_t& out_gy,
                                     bool& out_has_explicit_geom) -> bool {
            out_has_explicit_geom = false;
            out_ssd_frame = nullptr;
            for (const auto& w : m_toplevels) {
                if (reinterpret_cast<uint64_t>(w.get()) != wid) continue;
                if (!w || w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) return false;
                if (!w->toplevel->base->surface->mapped) return false;
                if (w->state_machine.state() == WindowState::Minimized) return false;
                out_root = w->toplevel->base->surface;
                out_tree = w->scene_tree;
                const int32_t surf_w = w->toplevel->base->surface->current.width;
                const int32_t surf_h = w->toplevel->base->surface->current.height;
                const int32_t gw = w->toplevel->base->current.geometry.width > 0
                    ? w->toplevel->base->current.geometry.width
                    : (surf_w > 0 ? surf_w : w->saved_width);
                const int32_t gh = w->toplevel->base->current.geometry.height > 0
                    ? w->toplevel->base->current.geometry.height
                    : (surf_h > 0 ? surf_h : w->saved_height);
                const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
                out_w = gw + (has_ssd ? 2 : 0);
                out_h = gh + (has_ssd ? 30 : 0);
                if (has_ssd) {
                    out_ssd_frame = w->frame;
                    out_gx = 0;
                    out_gy = 0;
                    out_has_explicit_geom = (gw > 0 && gh > 0);
                } else if (w->toplevel->base->current.geometry.width > 0 &&
                           w->toplevel->base->current.geometry.height > 0) {
                    out_gx = w->toplevel->base->current.geometry.x;
                    out_gy = w->toplevel->base->current.geometry.y;
                    out_has_explicit_geom = true;
                }
                return out_w > 0 && out_h > 0;
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (reinterpret_cast<uint64_t>(xw.get()) != wid) continue;
                if (!xw || xw->is_closing || !xw->xsurface || !xw->xsurface->surface) return false;
                if (!xw->xsurface->surface->mapped) return false;
                if (xw->state_machine.state() == WindowState::Minimized) return false;
                out_root = xw->xsurface->surface;
                out_tree = xw->scene_tree;
                const bool has_explicit = (xw->xsurface->width > 0 && xw->xsurface->height > 0);
                const int32_t gw = has_explicit ? xw->xsurface->width : xw->saved_width;
                const int32_t gh = has_explicit ? xw->xsurface->height : xw->saved_height;
                const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
                out_w = gw + (has_ssd ? 2 : 0);
                out_h = gh + (has_ssd ? 30 : 0);
                out_ssd_frame = has_ssd ? xw->frame : nullptr;
                out_gx = 0;
                out_gy = 0;
                out_has_explicit_geom = has_explicit;
                return out_w > 0 && out_h > 0;
            }
            return false;
        };

        std::vector<BlurManager::PreviewQuadItem> quads;
        std::vector<struct wlr_texture*> drawn_tex;
        quads.reserve(slots.size() * 4);
        drawn_tex.reserve(slots.size() * 4);
        bool any_drawn = false;

        for (const auto& slot : slots) {
            if (slot.window_id == 0 || slot.w <= 1.0f || slot.h <= 1.0f || slot.opacity <= 0.005f) continue;
            const bool is_alttab_slot = (slot.flags & tinexus::common::shm::kPreviewSlotAltTab) != 0;
            if (is_alttab_slot ? !output_has_alttab : !output_has_shell) continue;

            struct wlr_surface* root_surface = nullptr;
            struct wlr_scene_tree* scene_tree = nullptr;
            TinexusWindowFrame* ssd_frame = nullptr;
            int32_t win_w = 0, win_h = 0, gx = 0, gy = 0;
            bool has_explicit_geom = false;
            if (!find_window_by_id(slot.window_id, root_surface, scene_tree, ssd_frame, win_w, win_h, gx, gy, has_explicit_geom)) {
                continue;
            }

            LiveCollectCtx ctx{};
            auto push_scene_buffer_local = [&](struct wlr_scene_buffer* sb, int32_t lx, int32_t ly) {
                if (!sb || !sb->node.enabled || !sb->buffer) return;
                const int32_t dw = sb->dst_width > 0 ? sb->dst_width : sb->buffer->width;
                const int32_t dh = sb->dst_height > 0 ? sb->dst_height : sb->buffer->height;
                if (dw <= 0 || dh <= 0) return;
                LiveBufItem it{};
                if (struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                    ss && ss->surface) {
                    it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                }
                it.buf = sb->buffer;
                it.lx = lx;
                it.ly = ly;
                it.dw = dw;
                it.dh = dh;
                it.src_box = sb->src_box;
                it.opacity = sb->opacity;
                ctx.items.push_back(it);
            };

            if (ssd_frame) {
                // Collect SSD chrome + client buffers explicitly, skipping shadow_tree so
                // drop-shadow slices never bleed behind rounded corners or expand bounds.
                push_scene_buffer_local(ssd_frame->corner_tl,
                                        ssd_frame->corner_tl ? ssd_frame->corner_tl->node.x : 0,
                                        ssd_frame->corner_tl ? ssd_frame->corner_tl->node.y : 0);
                push_scene_buffer_local(ssd_frame->corner_tr,
                                        ssd_frame->corner_tr ? ssd_frame->corner_tr->node.x : 0,
                                        ssd_frame->corner_tr ? ssd_frame->corner_tr->node.y : 0);
                if (ssd_frame->controls_tree && ssd_frame->controls_tree->node.enabled) {
                    const int32_t cx = ssd_frame->controls_tree->node.x;
                    const int32_t cy = ssd_frame->controls_tree->node.y;
                    push_scene_buffer_local(ssd_frame->btn_max, cx + (ssd_frame->btn_max ? ssd_frame->btn_max->node.x : 0),
                                            cy + (ssd_frame->btn_max ? ssd_frame->btn_max->node.y : 0));
                    push_scene_buffer_local(ssd_frame->btn_min, cx + (ssd_frame->btn_min ? ssd_frame->btn_min->node.x : 0),
                                            cy + (ssd_frame->btn_min ? ssd_frame->btn_min->node.y : 0));
                    push_scene_buffer_local(ssd_frame->btn_close, cx + (ssd_frame->btn_close ? ssd_frame->btn_close->node.x : 0),
                                            cy + (ssd_frame->btn_close ? ssd_frame->btn_close->node.y : 0));
                }
                const size_t client_start = ctx.items.size();
                if (ssd_frame->frame_tree && ssd_frame->client_tree && ssd_frame->client_tree->node.enabled) {
                    // wlr_scene_node_for_each_buffer reports coordinates relative to the given
                    // node's parent (frame_tree), so client_tree buffers already start at (1, 29).
                    ctx.origin_x = 0;
                    ctx.origin_y = 0;
                    wlr_scene_node_for_each_buffer(&ssd_frame->client_tree->node,
                        [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                            if (!sb || !sb->buffer) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                            const int32_t dw = sb->dst_width > 0
                                ? sb->dst_width
                                : ((ss && ss->surface && ss->surface->current.width > 0)
                                    ? ss->surface->current.width
                                    : sb->buffer->width);
                            const int32_t dh = sb->dst_height > 0
                                ? sb->dst_height
                                : ((ss && ss->surface && ss->surface->current.height > 0)
                                    ? ss->surface->current.height
                                    : sb->buffer->height);
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            if (ss && ss->surface) {
                                it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                            }
                            it.buf = sb->buffer;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.src_box = sb->src_box;
                            it.opacity = sb->opacity;
                            c->items.push_back(it);
                        }, &ctx);
                }
                if (ctx.items.size() == client_start) {
                    // Inactive workspace SSD window: offset wl_surface tree by client_tree position.
                    const int32_t off_x = ssd_frame->client_tree ? ssd_frame->client_tree->node.x : 1;
                    const int32_t off_y = ssd_frame->client_tree ? ssd_frame->client_tree->node.y : 29;
                    ctx.origin_x = -off_x;
                    ctx.origin_y = -off_y;
                    wlr_surface_for_each_surface(root_surface,
                        [](struct wlr_surface* s, int sx, int sy, void* data) {
                            if (!s || !s->buffer || !s->mapped) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                            const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            it.borrowed_tex = wlr_surface_get_texture(s);
                            it.buf = s->buffer->source ? s->buffer->source : &s->buffer->base;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.opacity = 1.0f;
                            c->items.push_back(it);
                        }, &ctx);
                }
                push_scene_buffer_local(ssd_frame->corner_bl,
                                        ssd_frame->corner_bl ? ssd_frame->corner_bl->node.x : 0,
                                        ssd_frame->corner_bl ? ssd_frame->corner_bl->node.y : 0);
                push_scene_buffer_local(ssd_frame->corner_br,
                                        ssd_frame->corner_br ? ssd_frame->corner_br->node.x : 0,
                                        ssd_frame->corner_br ? ssd_frame->corner_br->node.y : 0);
            } else if (scene_tree && scene_tree->node.enabled) {
                int tree_lx = 0, tree_ly = 0;
                // Only use wlr_scene_node_for_each_buffer coordinates when the node AND all
                // ancestor workspace trees are enabled; otherwise fall back to wl_surface tree.
                if (wlr_scene_node_coords(&scene_tree->node, &tree_lx, &tree_ly)) {
                    ctx.origin_x = tree_lx + gx;
                    ctx.origin_y = tree_ly + gy;
                    wlr_scene_node_for_each_buffer(&scene_tree->node,
                        [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                            if (!sb || !sb->buffer) return;
                            auto* c = static_cast<LiveCollectCtx*>(data);
                            struct wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                            const int32_t dw = sb->dst_width > 0
                                ? sb->dst_width
                                : ((ss && ss->surface && ss->surface->current.width > 0)
                                    ? ss->surface->current.width
                                    : sb->buffer->width);
                            const int32_t dh = sb->dst_height > 0
                                ? sb->dst_height
                                : ((ss && ss->surface && ss->surface->current.height > 0)
                                    ? ss->surface->current.height
                                    : sb->buffer->height);
                            if (dw <= 0 || dh <= 0) return;
                            LiveBufItem it{};
                            if (ss && ss->surface) {
                                it.borrowed_tex = wlr_surface_get_texture(ss->surface);
                            }
                            it.buf = sb->buffer;
                            it.lx = sx - c->origin_x;
                            it.ly = sy - c->origin_y;
                            it.dw = dw;
                            it.dh = dh;
                            it.src_box = sb->src_box;
                            it.opacity = sb->opacity;
                            c->items.push_back(it);
                        }, &ctx);
                }
            }
            if (ctx.items.empty()) {
                // Works even for windows living on disabled inactive workspace trees (video keeps playing!)
                ctx.origin_x = gx;
                ctx.origin_y = gy;
                wlr_surface_for_each_surface(root_surface,
                    [](struct wlr_surface* s, int sx, int sy, void* data) {
                        if (!s || !s->buffer || !s->mapped) return;
                        auto* c = static_cast<LiveCollectCtx*>(data);
                        const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                        const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                        if (dw <= 0 || dh <= 0) return;
                        LiveBufItem it{};
                        // Zero-copy: wlr_surface_get_texture() returns the uploaded GPU texture for
                        // both wl_shm and DMA-BUF surfaces (including subsurfaces on inactive Spaces).
                        it.borrowed_tex = wlr_surface_get_texture(s);
                        it.buf = s->buffer->source ? s->buffer->source : &s->buffer->base;
                        it.lx = sx - c->origin_x;
                        it.ly = sy - c->origin_y;
                        it.dw = dw;
                        it.dh = dh;
                        it.opacity = 1.0f;
                        c->items.push_back(it);
                    }, &ctx);
            }
            if (ctx.items.empty()) {
                continue;
            }

            // For CSD windows with explicit xdg_surface.set_window_geometry, use that exact
            // logical content geometry (excluding CSD drop shadows outside [0,0,win_w,win_h]) so
            // frame, titlebar, cutout hole, and live preview share the exact same aspect ratio.
            // Fall back to the buffer bounding box only when no explicit geometry is provided.
            if (!has_explicit_geom) {
                int32_t bbox_x0 = ctx.items[0].lx;
                int32_t bbox_y0 = ctx.items[0].ly;
                int32_t bbox_x1 = ctx.items[0].lx + ctx.items[0].dw;
                int32_t bbox_y1 = ctx.items[0].ly + ctx.items[0].dh;
                for (size_t bi = 1; bi < ctx.items.size(); ++bi) {
                    bbox_x0 = std::min(bbox_x0, ctx.items[bi].lx);
                    bbox_y0 = std::min(bbox_y0, ctx.items[bi].ly);
                    bbox_x1 = std::max(bbox_x1, ctx.items[bi].lx + ctx.items[bi].dw);
                    bbox_y1 = std::max(bbox_y1, ctx.items[bi].ly + ctx.items[bi].dh);
                }
                if (bbox_x1 > bbox_x0 && bbox_y1 > bbox_y0) {
                    win_w = bbox_x1 - bbox_x0;
                    win_h = bbox_y1 - bbox_y0;
                    for (auto& it : ctx.items) {
                        it.lx -= bbox_x0;
                        it.ly -= bbox_y0;
                    }
                }
            }

            // Compute exact aspect-preserving mapping inside slot rect (logical -> framebuffer px)
            const float slot_x = slot.x * scale_x;
            const float slot_y = slot.y * scale_y;
            const float slot_w = slot.w * scale_x;
            const float slot_h = slot.h * scale_y;
            const float clip_x = (slot.clip_w > 0.5f) ? (slot.clip_x * scale_x) : slot_x;
            const float clip_y = (slot.clip_h > 0.5f) ? (slot.clip_y * scale_y) : slot_y;
            const float clip_w = (slot.clip_w > 0.5f) ? (slot.clip_w * scale_x) : slot_w;
            const float clip_h = (slot.clip_h > 0.5f) ? (slot.clip_h * scale_y) : slot_h;

            const float src_aspect = static_cast<float>(win_w) / std::max(1.0f, static_cast<float>(win_h));
            const float dst_aspect = slot_w / std::max(1.0f, slot_h);
            const float aspect_diff = (src_aspect > 0.01f && dst_aspect > 0.01f)
                ? std::max(src_aspect / dst_aspect, dst_aspect / src_aspect) : 99.0f;
            // For Alt+Tab tiles, fill-crop standard landscape windows so cards have zero
            // empty strips up to the inner border, while keeping aspectFit for narrow/portrait
            // windows (e.g. Calculator) so their layout stays intact.
            const bool is_crop = (slot.flags & tinexus::common::shm::kPreviewSlotAspectCrop) != 0 ||
                                 (is_alttab_slot && aspect_diff <= 1.35f);
            const float sx_scale = slot_w / static_cast<float>(win_w);
            const float sy_scale = slot_h / static_cast<float>(win_h);
            const float fit_scale = is_crop ? std::max(sx_scale, sy_scale) : std::min(sx_scale, sy_scale);
            const float mapped_w = static_cast<float>(win_w) * fit_scale;
            const float mapped_h = static_cast<float>(win_h) * fit_scale;
            const float mapped_x = slot_x + (slot_w - mapped_w) * 0.5f;
            const float mapped_y = slot_y + (slot_h - mapped_h) * 0.5f;

            // Clip SDF rounded rect to intersection of slot box and optional occluder clip box
            const float rx0 = std::max(slot_x, clip_x);
            const float ry0 = std::max(slot_y, clip_y);
            const float rx1 = std::min(slot_x + slot_w, clip_x + clip_w);
            const float ry1 = std::min(slot_y + slot_h, clip_y + clip_h);
            if (rx1 <= rx0 || ry1 <= ry0) continue;

            // Draw SSD frame solid rects (titlebar band, divider, 1px borders) underneath the
            // corner sprites, window control buttons, and client surface so the blurred backdrop
            // never shows through the server-side titlebar band in live previews.
            if (ssd_frame) {
                auto push_ssd_rect = [&](struct wlr_scene_rect* r) {
                    if (!r || !r->node.enabled || r->width <= 0 || r->height <= 0 || r->color[3] <= 0.001f) {
                        return;
                    }
                    BlurManager::PreviewQuadItem q{};
                    q.is_solid_color = true;
                    q.solid_color[0] = r->color[0];
                    q.solid_color[1] = r->color[1];
                    q.solid_color[2] = r->color[2];
                    q.solid_color[3] = r->color[3];
                    q.dst_x = std::round(mapped_x + static_cast<float>(r->node.x) * fit_scale);
                    q.dst_y = std::round(mapped_y + static_cast<float>(r->node.y) * fit_scale);
                    q.dst_w = std::max(1.0f, std::round(static_cast<float>(r->width) * fit_scale));
                    q.dst_h = std::max(1.0f, std::round(static_cast<float>(r->height) * fit_scale));
                    q.clip_x = static_cast<int32_t>(std::floor(rx0));
                    q.clip_y = static_cast<int32_t>(std::floor(ry0));
                    q.clip_w = static_cast<int32_t>(std::ceil(rx1 - rx0));
                    q.clip_h = static_cast<int32_t>(std::ceil(ry1 - ry0));
                    q.sdf_rect_x = std::round(slot_x);
                    q.sdf_rect_y = std::round(slot_y);
                    q.sdf_rect_w = std::max(1.0f, std::round(slot_w));
                    q.sdf_rect_h = std::max(1.0f, std::round(slot_h));
                    q.corner_radius = slot.corner_radius * scale_r;
                    q.top_corner_radius = (slot.flags & tinexus::common::shm::kPreviewSlotSquareTop)
                        ? 0.0f : q.corner_radius;
                    q.opacity = std::clamp(slot.opacity, 0.0f, 1.0f);
                    quads.push_back(q);
                    any_drawn = true;
                };
                push_ssd_rect(ssd_frame->titlebar_top_bg);
                push_ssd_rect(ssd_frame->titlebar_bg);
                push_ssd_rect(ssd_frame->titlebar_divider);
                push_ssd_rect(ssd_frame->border_top);
                push_ssd_rect(ssd_frame->border_bottom);
                push_ssd_rect(ssd_frame->border_left);
                push_ssd_rect(ssd_frame->border_right);
            }

            for (const auto& it : ctx.items) {
                struct wlr_texture* tex = it.borrowed_tex;
                bool owns_tex = false;
                if (!tex && it.buf) {
                    tex = wlr_texture_from_buffer(renderer, it.buf);
                    owns_tex = (tex != nullptr);
                }
                if (!tex) {
                    continue;
                }
                if (!wlr_texture_is_gles2(tex)) {
                    if (owns_tex) wlr_texture_destroy(tex);
                    continue;
                }
                struct wlr_gles2_texture_attribs attribs{};
                wlr_gles2_texture_get_attribs(tex, &attribs);
                if (attribs.tex == 0) {
                    if (owns_tex) wlr_texture_destroy(tex);
                    continue;
                }
                if (owns_tex) {
                    drawn_tex.push_back(tex);
                }

                BlurManager::PreviewQuadItem q{};
                q.tex_id = attribs.tex;
                q.tex_target = attribs.target;
                q.dst_x = std::round(mapped_x + static_cast<float>(it.lx) * fit_scale);
                q.dst_y = std::round(mapped_y + static_cast<float>(it.ly) * fit_scale);
                q.dst_w = std::max(1.0f, std::round(static_cast<float>(it.dw) * fit_scale));
                q.dst_h = std::max(1.0f, std::round(static_cast<float>(it.dh) * fit_scale));
                q.uv_u0 = 0.0f;
                q.uv_v0 = 0.0f;
                q.uv_u1 = 1.0f;
                q.uv_v1 = 1.0f;
                const int32_t tex_w = static_cast<int32_t>(tex->width);
                const int32_t tex_h = static_cast<int32_t>(tex->height);
                q.src_w = static_cast<float>(tex_w > 0 ? tex_w : it.dw);
                q.src_h = static_cast<float>(tex_h > 0 ? tex_h : it.dh);
                if (it.src_box.width > 0.0 && it.src_box.height > 0.0 && tex_w > 0 && tex_h > 0) {
                    const float inv_w = 1.0f / static_cast<float>(tex_w);
                    const float inv_h = 1.0f / static_cast<float>(tex_h);
                    q.uv_u0 = static_cast<float>(it.src_box.x) * inv_w;
                    q.uv_v0 = static_cast<float>(it.src_box.y) * inv_h;
                    q.uv_u1 = static_cast<float>(it.src_box.x + it.src_box.width) * inv_w;
                    q.uv_v1 = static_cast<float>(it.src_box.y + it.src_box.height) * inv_h;
                    q.src_w = static_cast<float>(it.src_box.width);
                    q.src_h = static_cast<float>(it.src_box.height);
                }
                q.high_quality_filter = m_preview_hq_filter;
                q.clip_x = static_cast<int32_t>(std::floor(rx0));
                q.clip_y = static_cast<int32_t>(std::floor(ry0));
                q.clip_w = static_cast<int32_t>(std::ceil(rx1 - rx0));
                q.clip_h = static_cast<int32_t>(std::ceil(ry1 - ry0));
                q.sdf_rect_x = std::round(slot_x);
                q.sdf_rect_y = std::round(slot_y);
                q.sdf_rect_w = std::max(1.0f, std::round(slot_w));
                q.sdf_rect_h = std::max(1.0f, std::round(slot_h));
                q.corner_radius = slot.corner_radius * scale_r;
                q.top_corner_radius = (slot.flags & tinexus::common::shm::kPreviewSlotSquareTop)
                    ? 0.0f : q.corner_radius;
                q.opacity = std::clamp(slot.opacity * it.opacity, 0.0f, 1.0f);
                // Preserve buffer alpha so rounded/transparent corners and SSD control icons
                // composite cleanly instead of turning into solid black notches.
                q.force_opaque = !attribs.has_alpha;
                q.invert_y = false;
                quads.push_back(q);
                any_drawn = true;
            }

            // Send throttled frame_done scaled to actual output refresh rate so browser video
            // keeps playing even while covered or on an inactive workspace.
            const int64_t frame_ms = (output->refresh > 0)
                ? std::clamp<int64_t>(1000000 / output->refresh, 8, 33) : 16;
            const bool high_rate = (slot.flags & tinexus::common::shm::kPreviewSlotHighRate) != 0;
            const int64_t min_fd_ms = high_rate
                ? std::clamp<int64_t>(frame_ms, 15, 33)
                : std::clamp<int64_t>(frame_ms * 4, 66, 133);
            auto fd_it = m_preview_last_frame_done_ms.find(slot.window_id);
            if (fd_it == m_preview_last_frame_done_ms.end() || (now_ms - fd_it->second) >= min_fd_ms) {
                send_surface_tree_frame_done(root_surface, &now);
                m_preview_last_frame_done_ms[slot.window_id] = now_ms;
            }
        }

        const bool ok = any_drawn && BlurManager::instance().composite_preview_quads(renderer, dst_buffer, quads);
        for (auto* t : drawn_tex) {
            if (t) wlr_texture_destroy(t);
        }

        // Adaptive budget relative to the active output's actual refresh interval (no laptop tuning).
        const int64_t interval_us = (output->refresh > 0)
            ? std::clamp<int64_t>(1000000000LL / output->refresh, 4000, 33333) : 16666;
        const int64_t filter_stepdown_us = (interval_us * 35) / 100;
        const int64_t fallback_budget_us = (interval_us * 50) / 100;
        const int64_t elapsed_us = monotonic_us_now() - start_us;
        if (ok && elapsed_us > fallback_budget_us) {
            m_preview_fast_frames = 0;
            if (m_preview_hq_filter) {
                m_preview_hq_filter = false;
                log::info("[PreviewMode] Stepping down preview filter to fast 4-tap ({} us > {} us budget)",
                          elapsed_us, filter_stepdown_us);
            } else if (++m_preview_slow_frames >= 6 && !m_live_preview_sw_fallback) {
                m_live_preview_sw_fallback = true;
                m_preview_shell_acked_gpu = false;
                const int64_t backoff_ms = std::min<int64_t>(
                    120000, 10000LL << std::min<uint32_t>(m_preview_backoff_exp, 4));
                m_preview_backoff_exp = std::min<uint32_t>(m_preview_backoff_exp + 1, 4);
                m_preview_retry_after_ms = now_ms + backoff_ms;
                log::warn("[PreviewMode] Sustained slow GPU preview pass ({} us > {} us) — SHM fallback with {} ms retry backoff",
                          elapsed_us, fallback_budget_us, backoff_ms);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_preview_mode_state(false);
                }
                update_thumb_timer_state();
            }
        } else if (ok) {
            m_preview_slow_frames = 0;
            if (++m_preview_fast_frames >= 120) {
                m_preview_fast_frames = 0;
                m_preview_backoff_exp = 0;
                if (!m_preview_hq_filter && !BlurManager::instance().is_virtual_gl() &&
                    elapsed_us < filter_stepdown_us / 2) {
                    m_preview_hq_filter = true;
                }
            }
        }
        return ok;
    }

bool WlrootsBackend::is_session_active() const noexcept {
        return !m_wlr_session || m_wlr_session->active;
    }

void WlrootsBackend::on_output_config_applied(struct wlr_output* output, uint8_t flags) {
        if (m_shutting_down) return;
        if (output && output->enabled) {
            rearrange_layers(output);
            if ((flags & (1u << 1)) != 0) {
                for (const auto& w : m_toplevels) {
                    if (w && w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                        get_output_for_toplevel(w.get()) == output) {
                        wlr_fractional_scale_v1_notify_scale(w->toplevel->base->surface, output->scale);
                    }
                }
            }
        }
        update_background_fill();
        ensure_splash_curtains();
        update_lock_cover_geometry();
        update_workspace_viewport();
        publish_display_telemetry();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
    }

void WlrootsBackend::reset_global_anim_clock() noexcept {
        m_last_global_anim_time = {0, 0};
    }

bool WlrootsBackend::step_global_animations(const struct timespec& now, double first_frame_dt) {
        double dt = first_frame_dt;
        if (m_last_global_anim_time.tv_sec != 0 || m_last_global_anim_time.tv_nsec != 0) {
            dt = static_cast<double>(now.tv_sec - m_last_global_anim_time.tv_sec) +
                 static_cast<double>(now.tv_nsec - m_last_global_anim_time.tv_nsec) / 1e9;
            dt = std::clamp(dt, 0.0, 0.05);
        }
        if (dt <= 0.0) {
            return false;
        }
        m_last_global_anim_time = now;

        if (AnimationManager::instance().has_active_animations()) {
            AnimationManager::instance().tick(dt);
        }
        if (WorkspaceManager::instance().has_active_animation()) {
            WorkspaceManager::instance().tick_animation(dt);
        }
        if (has_active_overlay_animations()) {
            step_overlay_animations(dt);
        }
        return true;
    }

void WlrootsBackend::step_overlay_animations(double dt) {
        const bool was_snap_animating = m_snap_preview_animating || m_snap_preview_visible || m_snap_preview_spring.value > 0.001;
        if (was_snap_animating) {
            bool settled = m_snap_preview_spring.step(dt, 420.0, 39.5);
            m_snap_preview_animating = !settled;
            if (!m_snap_preview_visible && settled) {
                m_snap_preview_spring.value = 0.0;
                m_snap_preview_mode = SnapMode::None;
                set_snap_preview_output(nullptr);
            }
            mark_all_outputs_overlay_dirty(settled);
        }
    }

void WlrootsBackend::update_dock_icon_position(const std::string& app_id,
                                   int32_t x, int32_t y, int32_t w, int32_t h) noexcept {
        const std::string canon = get_canonical_app_id(app_id);
        if (w <= 0 || h <= 0) {
            m_dock_icons.erase(app_id);
            if (!canon.empty()) m_dock_icons.erase(canon);
            return;
        }
        DockIconTarget t{x, y, w, h};
        m_dock_icons[app_id] = t;
        if (!canon.empty()) m_dock_icons[canon] = t;
    }

void WlrootsBackend::update_dock_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                 float corner_radius, bool visible) noexcept {
        m_has_dock_blur_rect = true;
        m_dock_blur_x = x;
        m_dock_blur_y = y;
        m_dock_blur_w = w;
        m_dock_blur_h = h;
        m_dock_blur_radius = corner_radius;
        m_dock_blur_visible = visible;
        mark_layer_namespace_outputs_dirty("dock", "tinexus-dock", true);
    }

void WlrootsBackend::update_launcher_blur_region(int32_t x, int32_t y, int32_t w, int32_t h,
                                     float corner_radius, bool visible) noexcept {
        m_has_launcher_blur_rect = true;
        m_launcher_blur_visible = visible && w > 0 && h > 0;
        m_launcher_blur_x = x;
        m_launcher_blur_y = y;
        m_launcher_blur_w = m_launcher_blur_visible ? w : 0;
        m_launcher_blur_h = m_launcher_blur_visible ? h : 0;
        m_launcher_blur_radius = corner_radius;
        mark_layer_namespace_outputs_dirty("launcher", "tinexus-launcher", true);
    }

void WlrootsBackend::update_surface_blur_regions(
        const tinexus::ipcd::protocol::SurfaceBlurRegionPayload& payload) noexcept {
        char safe_ns[33]{};
        std::memcpy(safe_ns, payload.wl_namespace, sizeof(payload.wl_namespace));
        if (safe_ns[0] == '\0') return;
        const std::string ns(safe_ns);

        SurfaceBlurState next;
        next.visible = (payload.visible != 0);
        const uint32_t cnt = std::min<uint32_t>(
            payload.count, tinexus::ipcd::protocol::kMaxBlurRegionRects);
        next.rects.reserve(cnt);
        for (uint32_t i = 0; i < cnt; ++i) {
            const auto& r = payload.rects[i];
            if (r.w <= 0 || r.h <= 0) continue;
            next.rects.push_back(SurfaceBlurRect{
                r.x, r.y, r.w, r.h, r.corner_radius, std::clamp(r.opacity, 0.0f, 1.0f)
            });
        }

        bool has_mapped_surface = false;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->layer_surface->surface) continue;
            if (!lw->layer_surface->surface->mapped) continue;
            const char* lns = lw->layer_surface->wl_namespace;
            if (lns && ns == lns) {
                has_mapped_surface = true;
                break;
            }
        }

        auto& slot = m_surface_blur_regions[ns];
        if (!slot.has_active || !has_mapped_surface) {
            slot.active = std::move(next);
            slot.has_active = true;
            slot.has_pending = false;
            mark_layer_namespace_outputs_dirty(ns.c_str(), ns.c_str(), true);
        } else {
            // Double-buffer until the client's matching WLR_SURFACE_STATE_BUFFER commit arrives
            // so moving blur rects never lead the rendered pixels by a frame.
            slot.pending = std::move(next);
            slot.has_pending = true;
        }
    }

void WlrootsBackend::update_shell_blur_opacity(float opacity, bool app_grid_active) noexcept {
        const float clamped = std::clamp(opacity, 0.0f, 1.0f);
        const bool active_changed = (m_shell_appgrid_blur_active != app_grid_active);
        if (!active_changed &&
            std::fabs(m_shell_appgrid_blur_opacity - clamped) < 0.002f) {
            return;
        }
        m_shell_appgrid_blur_active = app_grid_active;
        m_shell_appgrid_blur_opacity = clamped;
        if (active_changed) {
            sync_dock_layer_visibility();
            update_thumb_timer_state();
            if (m_shell_appgrid_blur_active) {
                if (capture_all_eligible_thumbnails(false) && TinexusServer::instance()) {
                    TinexusServer::instance()->notify_workspace_windows_state();
                }
            }
        }
        mark_all_outputs_overlay_dirty(true);
    }

std::string WlrootsBackend::get_thumb_shm_name() const noexcept {
        return m_thumb_shm.shm_name();
    }

void WlrootsBackend::refresh_window_thumbnails(bool force) noexcept {
        capture_all_eligible_thumbnails(force);
    }

int64_t WlrootsBackend::monotonic_us_now() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000000LL + static_cast<int64_t>(ts.tv_nsec) / 1000LL;
    }

bool WlrootsBackend::alttab_bench_enabled() noexcept {
        static const bool enabled = []() {
            const char* env = std::getenv("TINEXUS_ALTTAB_BENCH");
            return env && env[0] == '1';
        }();
        return enabled;
    }

void WlrootsBackend::cancel_pending_close() noexcept {
        m_pending_close_window_id = 0;
        if (m_pending_close_timer) {
            wl_event_source_timer_update(m_pending_close_timer, 0);
        }
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_wrapper_by_id(uint64_t win_id) const noexcept {
        if (win_id == 0) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && reinterpret_cast<uint64_t>(w.get()) == win_id && !w->is_closing) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (xw && reinterpret_cast<uint64_t>(xw.get()) == win_id && !xw->is_closing) {
                return xw.get();
            }
        }
        return nullptr;
    }

void WlrootsBackend::maybe_focus_pending_close_dialog(WindowWrapperBase* dialog_wrapper,
                                          struct wlr_xdg_toplevel* xdg_parent,
                                          struct wlr_xwayland_surface* xw_parent) noexcept {
        if (m_pending_close_window_id == 0 || !dialog_wrapper || m_alttab_snapshot.empty()) return;
        WindowWrapperBase* pending = find_wrapper_by_id(m_pending_close_window_id);
        if (!pending) {
            cancel_pending_close();
            return;
        }
        bool is_child = false;
        if (pending->wrapper_type == WrapperType::NativeToplevel && xdg_parent) {
            auto* pw = static_cast<ToplevelWrapper*>(pending);
            for (auto* cur = xdg_parent; cur; cur = cur->parent) {
                if (cur == pw->toplevel) { is_child = true; break; }
            }
        } else if (pending->wrapper_type == WrapperType::Xwayland && xw_parent) {
            auto* pw = static_cast<XwaylandWrapper*>(pending);
            for (auto* cur = xw_parent; cur; cur = cur->parent) {
                if (cur == pw->xsurface) { is_child = true; break; }
            }
        }
        if (!is_child) return;

        log::info("[AltTab-Comp] Pending close target {} opened dialog {} — hiding switcher and focusing dialog",
                  m_pending_close_window_id, static_cast<void*>(dialog_wrapper));
        cancel_pending_close();
        m_alttab_snapshot.clear();
        m_alttab_index = 0;
        m_alttab_total_eligible = 0;
        m_thumb_slow_mode = false;
        broadcast_alttab_state(false);
        focus_wrapper_any(dialog_wrapper);
        touch_focus_mru(dialog_wrapper);
    }

void WlrootsBackend::schedule_workspace_windows_notify() noexcept {
        if (m_shutting_down) return;
        if (!m_ws_windows_sync_timer) {
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
            return;
        }
        if (!m_ws_windows_sync_pending) {
            m_ws_windows_sync_pending = true;
            wl_event_source_timer_update(m_ws_windows_sync_timer, 20);
        }
    }

int WlrootsBackend::handle_ws_windows_sync_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        self->m_ws_windows_sync_pending = false;
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
        return 0;
    }

int WlrootsBackend::handle_pending_close_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const uint64_t target_id = self->m_pending_close_window_id;
        self->m_pending_close_window_id = 0;
        if (target_id == 0 || self->m_alttab_snapshot.empty()) return 0;
        WindowWrapperBase* target = self->find_wrapper_by_id(target_id);
        if (!target) return 0;
        log::info("[AltTab-Comp] Pending close target {} still open after 1500ms — hiding switcher and focusing window",
                  target_id);
        self->m_alttab_snapshot.clear();
        self->m_alttab_index = 0;
        self->m_alttab_total_eligible = 0;
        self->m_thumb_slow_mode = false;
        self->broadcast_alttab_state(false);
        self->focus_wrapper_any(target);
        self->touch_focus_mru(target);
        return 0;
    }

int64_t WlrootsBackend::monotonic_ms_now() noexcept {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<int64_t>(ts.tv_sec) * 1000LL + static_cast<int64_t>(ts.tv_nsec) / 1000000LL;
    }

bool WlrootsBackend::is_dock_layer_namespace(const char* ns) noexcept {
        return ns && (std::strcmp(ns, "dock") == 0 ||
                      std::strcmp(ns, "tinexus-dock") == 0 ||
                      std::strcmp(ns, "dock-menu") == 0 ||
                      std::strcmp(ns, "dock-stacks") == 0);
    }

bool WlrootsBackend::is_transient_menu_namespace(const char* ns) noexcept {
        return ns && (std::strcmp(ns, "tinexus-desktop-menu") == 0 ||
                      std::strcmp(ns, "dock-menu") == 0 ||
                      std::strcmp(ns, "dock-stacks") == 0 ||
                      std::strcmp(ns, "tinexus-tray-popup") == 0);
    }

void WlrootsBackend::dismiss_transient_layer_menus() noexcept {
        struct wlr_surface* focused = FocusManager::instance().keyboard_focus();
        if (!focused) return;
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || lw->layer_surface->surface != focused) continue;
            if (is_transient_menu_namespace(lw->layer_surface->wl_namespace)) {
                log::info("[LayerShell] Dismissing transient menu '{}' (unfocusing)",
                          lw->layer_surface->wl_namespace);
                FocusManager::instance().set_keyboard_focus(nullptr);
                return;
            }
        }
    }

void WlrootsBackend::sync_dock_layer_visibility() noexcept {
        for (auto* lw : m_layer_surfaces) {
            if (!lw || !lw->layer_surface || !lw->scene_layer || !lw->scene_layer->tree) continue;
            const char* ns = lw->layer_surface->wl_namespace;
            if (!is_dock_layer_namespace(ns)) continue;
            const bool mapped = (lw->layer_surface->surface && lw->layer_surface->surface->mapped);
            const bool show = mapped && !m_is_locked && !m_shell_appgrid_blur_active &&
                              !WorkspaceManager::instance().is_active_space_fullscreen();
            wlr_scene_node_set_enabled(&lw->scene_layer->tree->node, show);
        }
    }

uint32_t WlrootsBackend::get_thumb_rev(uint64_t win_id) const noexcept {
        auto it = m_thumb_slots.find(win_id);
        return (it != m_thumb_slots.end()) ? it->second.revision : 0u;
    }

void WlrootsBackend::release_window_thumbnail(uint64_t win_id) noexcept {
        auto it = m_thumb_slots.find(win_id);
        if (it == m_thumb_slots.end()) return;
        const uint32_t slot = it->second.slot_index;
        m_thumb_slots.erase(it);
        if (slot < tinexus::common::shm::kMaxThumbSlots) {
            m_thumb_slot_owners[slot] = 0;
            m_thumb_shm.clear_slot(slot);
        }
    }

void WlrootsBackend::update_thumb_timer_state() noexcept {
        if (!m_thumb_timer) return;
        if (m_shutting_down || m_is_locked) {
            m_preview_timer_was_active = false;
            m_preview_timer_was_alttab = false;
            wl_event_source_timer_update(m_thumb_timer, 0);
            return;
        }
        const bool want_alttab = !m_alttab_snapshot.empty();
        const bool want_overview = !want_alttab && m_shell_appgrid_blur_active;
        const bool want_active = want_alttab || want_overview;
        if (want_active && (!m_preview_timer_was_active || m_preview_timer_was_alttab != want_alttab)) {
            log_preview_mode_status(want_alttab ? "alttab-open" : "overview-open");
        }
        m_preview_timer_was_active = want_active;
        m_preview_timer_was_alttab = want_alttab;

        if (want_alttab) {
            wl_event_source_timer_update(
                m_thumb_timer,
                is_live_preview_gpu_active() ? 33 : (m_thumb_slow_mode ? 1000 : 66));
        } else if (want_overview) {
            wl_event_source_timer_update(m_thumb_timer, is_live_preview_gpu_active() ? 33 : 250);
        } else {
            wl_event_source_timer_update(m_thumb_timer, 0);
        }
    }

int WlrootsBackend::handle_thumb_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const bool need = !self->m_is_locked &&
                          (self->m_shell_appgrid_blur_active || !self->m_alttab_snapshot.empty());
        if (!need) {
            self->m_thumb_slow_mode = false;
            self->update_thumb_timer_state();
            return 0;
        }
        if (!self->m_alttab_snapshot.empty()) {
            self->maybe_retry_gpu_preview_after_backoff(monotonic_ms_now());
            if (self->is_live_preview_gpu_active()) {
                self->mark_all_outputs_overlay_dirty(true);
            } else {
                tinexus::ipcd::protocol::AltTabThumbRevsPayload revs{};
                if (self->capture_alttab_thumbnails_budgeted(revs) && TinexusServer::instance()) {
                    TinexusServer::instance()->notify_alttab_thumb_revs(revs);
                }
            }
        } else if (self->m_shell_appgrid_blur_active) {
            self->maybe_retry_gpu_preview_after_backoff(monotonic_ms_now());
            if (self->is_live_preview_gpu_active()) {
                self->mark_all_outputs_overlay_dirty(true);
            } else if (self->capture_all_eligible_thumbnails(false) && TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
        self->update_thumb_timer_state();
        return 0;
    }

void WlrootsBackend::set_snap_preview_output(struct wlr_output* out) noexcept {
        if (m_snap_preview_output == out) return;
        if (m_snap_preview_output_destroy_listener.link.next) {
            wl_list_remove(&m_snap_preview_output_destroy_listener.link);
            m_snap_preview_output_destroy_listener.link.next = nullptr;
        }
        m_snap_preview_output = out;
        if (m_snap_preview_output) {
            m_snap_preview_output_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_snap_preview_output_destroy_listener);
                if (b->m_snap_preview_output_destroy_listener.link.next) {
                    wl_list_remove(&b->m_snap_preview_output_destroy_listener.link);
                    b->m_snap_preview_output_destroy_listener.link.next = nullptr;
                }
                b->m_snap_preview_output = nullptr;
                b->m_snap_preview_visible = false;
                b->m_snap_preview_mode = SnapMode::None;
                b->m_snap_preview_animating = false;
                b->m_snap_preview_spring.reset(0.0, 0.0);
            };
            wl_signal_add(&m_snap_preview_output->events.destroy, &m_snap_preview_output_destroy_listener);
        }
    }

bool WlrootsBackend::capture_window_thumbnail(WindowWrapperBase* base, bool force,
                                  int64_t min_interval_ms,
                                  int64_t* out_duration_us) noexcept {
        if (out_duration_us) *out_duration_us = 0;
        if (m_shutting_down || !base || !m_thumb_shm.is_open() || !m_wlr_renderer) return false;
        const uint64_t win_id = reinterpret_cast<uint64_t>(base);
        const int64_t now_ms = monotonic_ms_now();
        auto slot_it = m_thumb_slots.find(win_id);
        if (!force && slot_it != m_thumb_slots.end() &&
            (now_ms - slot_it->second.last_capture_ms) < min_interval_ms) {
            return false;
        }
        const int64_t start_us = monotonic_us_now();

        struct wlr_surface* root_surface = nullptr;
        struct wlr_scene_tree* scene_tree = nullptr;
        int32_t win_w = 0;
        int32_t win_h = 0;
        int32_t geom_x = 0;
        int32_t geom_y = 0;

        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped) {
                return false;
            }
            root_surface = w->toplevel->base->surface;
            scene_tree = w->scene_tree;
            const int32_t surf_w = root_surface->current.width;
            const int32_t surf_h = root_surface->current.height;
            const int32_t gw = w->toplevel->base->current.geometry.width > 0
                ? w->toplevel->base->current.geometry.width
                : (surf_w > 0 ? surf_w : w->saved_width);
            const int32_t gh = w->toplevel->base->current.geometry.height > 0
                ? w->toplevel->base->current.geometry.height
                : (surf_h > 0 ? surf_h : w->saved_height);
            const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
            win_w = gw + (has_ssd ? 2 : 0);
            win_h = gh + (has_ssd ? 30 : 0);
            if (!has_ssd && w->toplevel->base->current.geometry.width > 0) {
                geom_x = w->toplevel->base->current.geometry.x;
                geom_y = w->toplevel->base->current.geometry.y;
            }
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (xw->is_closing || !xw->xsurface || !xw->xsurface->surface ||
                !xw->xsurface->surface->mapped) {
                return false;
            }
            root_surface = xw->xsurface->surface;
            scene_tree = xw->scene_tree;
            const int32_t gw = xw->xsurface->width > 0 ? xw->xsurface->width : xw->saved_width;
            const int32_t gh = xw->xsurface->height > 0 ? xw->xsurface->height : xw->saved_height;
            const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
            win_w = gw + (has_ssd ? 2 : 0);
            win_h = gh + (has_ssd ? 30 : 0);
        }
        if (!root_surface || win_w <= 0 || win_h <= 0) return false;
        // On SHM/Pixman fallback ticks while Overview/Alt+Tab is open, keep sending
        // throttled frame_done so inactive-workspace video clients keep rendering.
        if (!force && !is_live_preview_gpu_active() && (m_shell_appgrid_blur_active || !m_alttab_snapshot.empty())) {
            auto fd_it = m_preview_last_frame_done_ms.find(win_id);
            if (fd_it == m_preview_last_frame_done_ms.end() || (now_ms - fd_it->second) >= 66) {
                struct timespec ts{};
                clock_gettime(CLOCK_MONOTONIC, &ts);
                send_surface_tree_frame_done(root_surface, &ts);
                m_preview_last_frame_done_ms[win_id] = now_ms;
            }
        }
        // Hash current.seq across root surface + all mapped subsurfaces so video playback
        // updating only a child wl_subsurface always triggers thumbnail recapture.
        struct SeqHashCtx {
            uint64_t hash{14695981039346656037ull};
            uint32_t count{0};
        } seq_ctx;
        wlr_surface_for_each_surface(root_surface,
            [](struct wlr_surface* s, int /*sx*/, int /*sy*/, void* data) {
                if (!s || !s->mapped) return;
                auto* c = static_cast<SeqHashCtx*>(data);
                c->hash ^= static_cast<uint64_t>(s->current.seq);
                c->hash *= 1099511628211ull;
                c->hash ^= static_cast<uint64_t>(s->current.width) << 32 | static_cast<uint64_t>(s->current.height);
                c->hash *= 1099511628211ull;
                ++c->count;
            }, &seq_ctx);
        const uint32_t cur_seq = static_cast<uint32_t>(seq_ctx.hash ^ (seq_ctx.hash >> 32) ^ seq_ctx.count);
        if (!force && slot_it != m_thumb_slots.end() &&
            slot_it->second.revision > 0 &&
            slot_it->second.last_surface_seq == cur_seq) {
            // Entire surface+subsurface tree unchanged since last capture — skip readback.
            return false;
        }

        // Match WindowThumbShm capacity (480x300) for sharper SHM/fallback previews at zero extra memory.
        constexpr int32_t kTargetMaxW = static_cast<int32_t>(tinexus::common::shm::kMaxThumbW);
        constexpr int32_t kTargetMaxH = static_cast<int32_t>(tinexus::common::shm::kMaxThumbH);
        double scale = std::min(static_cast<double>(kTargetMaxW) / static_cast<double>(win_w),
                                static_cast<double>(kTargetMaxH) / static_cast<double>(win_h));
        if (scale > 1.0) scale = 1.0;
        const uint16_t tw = static_cast<uint16_t>(std::clamp<int32_t>(
            static_cast<int32_t>(std::lround(win_w * scale)), 32, static_cast<int32_t>(tinexus::common::shm::kMaxThumbW)));
        const uint16_t th = static_cast<uint16_t>(std::clamp<int32_t>(
            static_cast<int32_t>(std::lround(win_h * scale)), 24, static_cast<int32_t>(tinexus::common::shm::kMaxThumbH)));

        struct ThumbBufItem {
            struct wlr_buffer* buf{nullptr};
            int32_t lx{0};
            int32_t ly{0};
            int32_t dw{0};
            int32_t dh{0};
            struct wlr_fbox src_box{};
            enum wl_output_transform transform{WL_OUTPUT_TRANSFORM_NORMAL};
            float opacity{1.0f};
        };
        struct CollectCtx {
            std::vector<ThumbBufItem> items;
            int32_t origin_x{0};
            int32_t origin_y{0};
        } collect_ctx;

        if (scene_tree && scene_tree->node.enabled) {
            int tree_lx = 0, tree_ly = 0;
            // Check bool return: false means an ancestor workspace tree is disabled, so layout
            // coordinates are unreliable; fall through cleanly to wlr_surface_for_each_surface.
            if (wlr_scene_node_coords(&scene_tree->node, &tree_lx, &tree_ly)) {
                collect_ctx.origin_x = tree_lx + geom_x;
                collect_ctx.origin_y = tree_ly + geom_y;
                wlr_scene_node_for_each_buffer(&scene_tree->node,
                    [](struct wlr_scene_buffer* sb, int sx, int sy, void* data) {
                        auto* ctx = static_cast<CollectCtx*>(data);
                        if (!sb || !sb->buffer) return;
                        const int32_t dw = sb->dst_width > 0 ? sb->dst_width : sb->buffer->width;
                        const int32_t dh = sb->dst_height > 0 ? sb->dst_height : sb->buffer->height;
                        if (dw <= 0 || dh <= 0) return;
                        ThumbBufItem it{};
                        it.buf = sb->buffer;
                        it.lx = sx - ctx->origin_x;
                        it.ly = sy - ctx->origin_y;
                        it.dw = dw;
                        it.dh = dh;
                        it.src_box = sb->src_box;
                        it.transform = sb->transform;
                        it.opacity = sb->opacity;
                        ctx->items.push_back(it);
                    }, &collect_ctx);
            }
        } else {
            collect_ctx.origin_x = geom_x;
            collect_ctx.origin_y = geom_y;
            wlr_surface_for_each_surface(root_surface,
                [](struct wlr_surface* s, int sx, int sy, void* data) {
                    auto* ctx = static_cast<CollectCtx*>(data);
                    if (!s || !s->buffer || !s->mapped) return;
                    const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                    const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                    if (dw <= 0 || dh <= 0) return;
                    ThumbBufItem it{};
                    it.buf = &s->buffer->base;
                    it.lx = sx - ctx->origin_x;
                    it.ly = sy - ctx->origin_y;
                    it.dw = dw;
                    it.dh = dh;
                    it.opacity = 1.0f;
                    ctx->items.push_back(it);
                }, &collect_ctx);
        }
        if (collect_ctx.items.empty()) {
            // Fallback: walk wl_surface tree directly (covers windows on disabled inactive workspace trees)
            collect_ctx.origin_x = geom_x;
            collect_ctx.origin_y = geom_y;
            wlr_surface_for_each_surface(root_surface,
                [](struct wlr_surface* s, int sx, int sy, void* data) {
                    auto* ctx = static_cast<CollectCtx*>(data);
                    if (!s || !s->buffer || !s->mapped) return;
                    const int32_t dw = s->current.width > 0 ? s->current.width : s->buffer->base.width;
                    const int32_t dh = s->current.height > 0 ? s->current.height : s->buffer->base.height;
                    if (dw <= 0 || dh <= 0) return;
                    ThumbBufItem it{};
                    it.buf = &s->buffer->base;
                    it.lx = sx - ctx->origin_x;
                    it.ly = sy - ctx->origin_y;
                    it.dw = dw;
                    it.dh = dh;
                    it.opacity = 1.0f;
                    ctx->items.push_back(it);
                }, &collect_ctx);
        }

        if (collect_ctx.items.empty()) {
            return false;
        }

        const uint32_t dst_stride = static_cast<uint32_t>(tw) * 4u;
        m_thumb_pixel_buf.resize(static_cast<size_t>(th) * dst_stride);
        bool captured = false;

        if (!m_thumb_scratch_buf && m_wlr_allocator && m_wlr_renderer) {
            const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
                m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
            const struct wlr_drm_format* fmt = nullptr;
            if (rfmts) {
                for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888,
                                          DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888}) {
                    fmt = wlr_drm_format_set_get(rfmts, candidate);
                    if (fmt) break;
                }
            }
            if (fmt) {
                m_thumb_scratch_buf = wlr_allocator_create_buffer(
                    m_wlr_allocator,
                    static_cast<int>(tinexus::common::shm::kMaxThumbW),
                    static_cast<int>(tinexus::common::shm::kMaxThumbH),
                    fmt);
            }
        }

        auto read_texture_as_argb8888 = [](struct wlr_texture* tex, uint16_t rw, uint16_t rh,
                                           uint32_t stride_bytes, uint8_t* dst_bytes) -> bool {
            if (!tex || !dst_bytes || rw == 0 || rh == 0) return false;
            std::vector<uint32_t> fmts;
            fmts.push_back(DRM_FORMAT_ARGB8888);
            const uint32_t pref = wlr_texture_preferred_read_format(tex);
            if (pref != 0 && pref != DRM_FORMAT_ARGB8888) {
                fmts.push_back(pref);
            }
            for (uint32_t f : {DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888, DRM_FORMAT_XRGB8888}) {
                if (std::find(fmts.begin(), fmts.end(), f) == fmts.end()) {
                    fmts.push_back(f);
                }
            }
            for (uint32_t fmt : fmts) {
                if (fmt != DRM_FORMAT_ARGB8888 && fmt != DRM_FORMAT_XRGB8888 &&
                    fmt != DRM_FORMAT_ABGR8888 && fmt != DRM_FORMAT_XBGR8888) {
                    continue;
                }
                struct wlr_texture_read_pixels_options ropts{
                    .data = dst_bytes,
                    .format = fmt,
                    .stride = stride_bytes,
                    .dst_x = 0,
                    .dst_y = 0,
                    .src_box = {0, 0, rw, rh},
                };
                if (!wlr_texture_read_pixels(tex, &ropts)) {
                    continue;
                }
                const bool swap_rb = (fmt == DRM_FORMAT_ABGR8888 || fmt == DRM_FORMAT_XBGR8888);
                const bool force_opaque = (fmt == DRM_FORMAT_XRGB8888 || fmt == DRM_FORMAT_XBGR8888);
                if (swap_rb || force_opaque) {
                    uint32_t* px = reinterpret_cast<uint32_t*>(dst_bytes);
                    const size_t total = static_cast<size_t>(rw) * rh;
                    for (size_t i = 0; i < total; ++i) {
                        uint32_t v = px[i];
                        if (swap_rb) {
                            v = (v & 0xFF00FF00u) | ((v & 0x000000FFu) << 16) | ((v & 0x00FF0000u) >> 16);
                        }
                        if (force_opaque) {
                            v |= 0xFF000000u;
                        }
                        px[i] = v;
                    }
                }
                return true;
            }
            return false;
        };

        if (m_thumb_scratch_buf && m_wlr_renderer) {
            struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_wlr_renderer, m_thumb_scratch_buf, nullptr);
            if (pass) {
                struct wlr_render_rect_options bg{};
                bg.box = {0, 0, tw, th};
                bg.color = {0.09f, 0.09f, 0.11f, 1.0f};
                bg.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
                wlr_render_pass_add_rect(pass, &bg);

                std::vector<struct wlr_texture*> drawn;
                drawn.reserve(collect_ctx.items.size());
                const double rx = static_cast<double>(tw) / static_cast<double>(win_w);
                const double ry = static_cast<double>(th) / static_cast<double>(win_h);
                for (const auto& it : collect_ctx.items) {
                    struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, it.buf);
                    if (!tex) continue;
                    const int dx = static_cast<int>(std::lround(it.lx * rx));
                    const int dy = static_cast<int>(std::lround(it.ly * ry));
                    const int dw_px = std::max(1, static_cast<int>(std::lround((it.lx + it.dw) * rx)) - dx);
                    const int dh_px = std::max(1, static_cast<int>(std::lround((it.ly + it.dh) * ry)) - dy);
                    struct wlr_render_texture_options opts{};
                    opts.texture = tex;
                    opts.src_box = it.src_box;
                    opts.dst_box = {dx, dy, dw_px, dh_px};
                    opts.alpha = (it.opacity < 0.999f) ? &it.opacity : nullptr;
                    opts.transform = it.transform;
                    opts.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                    opts.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                    wlr_render_pass_add_texture(pass, &opts);
                    drawn.push_back(tex);
                }
                const bool submitted = wlr_render_pass_submit(pass);
                for (auto* t : drawn) {
                    if (t) wlr_texture_destroy(t);
                }

                if (submitted) {
                    struct wlr_texture* out_tex = wlr_texture_from_buffer(m_wlr_renderer, m_thumb_scratch_buf);
                    if (out_tex) {
                        captured = read_texture_as_argb8888(out_tex, tw, th, dst_stride, m_thumb_pixel_buf.data());
                        wlr_texture_destroy(out_tex);
                    }
                }
            }
        }

        // Software pixel readback fallback (Pixman/headless/unbuffered targets)
        if (!captured) {
            std::fill_n(reinterpret_cast<uint32_t*>(m_thumb_pixel_buf.data()),
                        static_cast<size_t>(tw) * th, 0xFF17181Cu);
            const double rx = static_cast<double>(tw) / static_cast<double>(win_w);
            const double ry = static_cast<double>(th) / static_cast<double>(win_h);
            for (const auto& it : collect_ctx.items) {
                const int bw = it.buf->width;
                const int bh = it.buf->height;
                if (bw <= 0 || bh <= 0) continue;

                std::vector<uint8_t> tmp;
                const uint32_t* src_argb = nullptr;
                size_t src_stride_px = 0;
                uint32_t buf_fmt = DRM_FORMAT_ARGB8888;
                void* ptr_data = nullptr;
                size_t ptr_stride = 0;
                bool end_access = false;

                if (wlr_buffer_begin_data_ptr_access(it.buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &ptr_data, &buf_fmt, &ptr_stride) &&
                    ptr_data && (buf_fmt == DRM_FORMAT_ARGB8888 || buf_fmt == DRM_FORMAT_XRGB8888)) {
                    src_argb = static_cast<const uint32_t*>(ptr_data);
                    src_stride_px = ptr_stride / 4u;
                    end_access = true;
                } else if (struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, it.buf)) {
                    tmp.resize(static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u);
                    if (bw <= UINT16_MAX && bh <= UINT16_MAX &&
                        read_texture_as_argb8888(tex, static_cast<uint16_t>(bw), static_cast<uint16_t>(bh),
                                                 static_cast<uint32_t>(bw) * 4u, tmp.data())) {
                        src_argb = reinterpret_cast<const uint32_t*>(tmp.data());
                        src_stride_px = static_cast<size_t>(bw);
                        buf_fmt = DRM_FORMAT_ARGB8888;
                    }
                    wlr_texture_destroy(tex);
                }

                if (src_argb && src_stride_px > 0) {
                    const int dx0 = std::max(0, static_cast<int>(std::lround(it.lx * rx)));
                    const int dy0 = std::max(0, static_cast<int>(std::lround(it.ly * ry)));
                    const int dx1 = std::min<int>(tw, static_cast<int>(std::lround((it.lx + it.dw) * rx)));
                    const int dy1 = std::min<int>(th, static_cast<int>(std::lround((it.ly + it.dh) * ry)));
                    uint32_t* dst_argb = reinterpret_cast<uint32_t*>(m_thumb_pixel_buf.data());
                    const bool force_opaque = (buf_fmt == DRM_FORMAT_XRGB8888);
                    for (int dy = dy0; dy < dy1; ++dy) {
                        const double v = (dy1 > dy0) ? static_cast<double>(dy - dy0) / static_cast<double>(dy1 - dy0) : 0.0;
                        const int sy = std::clamp(static_cast<int>(v * bh), 0, bh - 1);
                        const uint32_t* srow = src_argb + static_cast<size_t>(sy) * src_stride_px;
                        uint32_t* drow = dst_argb + static_cast<size_t>(dy) * tw;
                        for (int dx = dx0; dx < dx1; ++dx) {
                            const double u = (dx1 > dx0) ? static_cast<double>(dx - dx0) / static_cast<double>(dx1 - dx0) : 0.0;
                            const int sx = std::clamp(static_cast<int>(u * bw), 0, bw - 1);
                            uint32_t px = srow[sx];
                            if (force_opaque) px |= 0xFF000000u;
                            drow[dx] = px;
                        }
                    }
                    captured = true;
                }
                if (end_access) {
                    wlr_buffer_end_data_ptr_access(it.buf);
                }
            }
        }

        if (!captured) {
            static uint32_t s_fail_logs = 0;
            if (s_fail_logs < 8) {
                ++s_fail_logs;
                log::warn("[Thumb] Failed to read pixels for window {} ({}x{}, items={})",
                          win_id, tw, th, collect_ctx.items.size());
            }
            return false;
        }

        uint32_t slot_idx = 0;
        uint32_t next_rev = 1;
        if (slot_it != m_thumb_slots.end()) {
            slot_idx = slot_it->second.slot_index;
            next_rev = slot_it->second.revision + 1u;
            if (next_rev == 0) next_rev = 1u;
            slot_it->second.revision = next_rev;
            slot_it->second.last_capture_ms = now_ms;
            slot_it->second.last_surface_seq = cur_seq;
        } else {
            bool found_free = false;
            for (uint32_t i = 0; i < tinexus::common::shm::kMaxThumbSlots; ++i) {
                if (m_thumb_slot_owners[i] == 0) {
                    slot_idx = i;
                    found_free = true;
                    break;
                }
            }
            if (!found_free) {
                // Evict oldest non-selected window slot so the active Alt+Tab tile always keeps live preview
                const uint64_t selected_wid = (!m_alttab_snapshot.empty() && m_alttab_index < m_alttab_snapshot.size())
                    ? reinterpret_cast<uint64_t>(m_alttab_snapshot[m_alttab_index]) : 0;
                int64_t oldest_ms = INT64_MAX;
                for (const auto& [old_wid, entry] : m_thumb_slots) {
                    if (old_wid == selected_wid && m_thumb_slots.size() > 1) continue;
                    if (entry.last_capture_ms < oldest_ms) {
                        oldest_ms = entry.last_capture_ms;
                        slot_idx = entry.slot_index;
                    }
                }
                const uint64_t evicted_wid = m_thumb_slot_owners[slot_idx];
                if (evicted_wid != 0) m_thumb_slots.erase(evicted_wid);
            }
            m_thumb_slot_owners[slot_idx] = win_id;
            m_thumb_slots[win_id] = ThumbSlotEntry{slot_idx, next_rev, now_ms, cur_seq};
        }

        const bool ok = m_thumb_shm.write_slot(slot_idx, win_id, next_rev, tw, th, dst_stride, m_thumb_pixel_buf.data());
        const int64_t elapsed_us = monotonic_us_now() - start_us;
        if (out_duration_us) *out_duration_us = elapsed_us;
        if (alttab_bench_enabled()) {
            log::info("[AltTab-Bench] win={} {}x{} ok={} capture_us={}", win_id, tw, th, ok, elapsed_us);
        }
        return ok;
    }

bool WlrootsBackend::capture_alttab_thumbnails_budgeted(tinexus::ipcd::protocol::AltTabThumbRevsPayload& out_revs) noexcept {
        out_revs = {};
        if (m_alttab_snapshot.empty()) return false;
        static constexpr int64_t kTickBudgetUs = 4000;      // 4 ms/tick compositor budget
        static constexpr int64_t kSlowSingleCaptureUs = 12000; // >12 ms -> back off to static/1fps
        const int64_t tick_start_us = monotonic_us_now();
        int64_t used_us = 0;
        const size_t n = std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries);
        const size_t sel_idx = std::min(m_alttab_index, n - 1);
        uint8_t updated = 0;

        auto try_one = [&](size_t idx, int64_t interval_ms) {
            if (idx >= n || updated >= tinexus::ipcd::protocol::kMaxAltTabEntries) return;
            WindowWrapperBase* base = m_alttab_snapshot[idx];
            if (!base) return;
            int64_t dur_us = 0;
            if (capture_window_thumbnail(base, false, interval_ms, &dur_us)) {
                const uint64_t wid = reinterpret_cast<uint64_t>(base);
                out_revs.entries[updated].window_id = wid;
                out_revs.entries[updated].thumb_rev = get_thumb_rev(wid);
                ++updated;
            }
            used_us += dur_us;
            if (dur_us > kSlowSingleCaptureUs && !m_thumb_slow_mode) {
                m_thumb_slow_mode = true;
                log::warn("[AltTab-Thumb] Slow capture ({} us) — falling back to static/low-rate previews", dur_us);
            }
        };

        // Selected window gets ~15 fps (66 ms) priority; other visible windows share remaining budget at ~4 fps (250 ms)
        const int64_t sel_interval = m_thumb_slow_mode ? 1000 : 66;
        const int64_t other_interval = m_thumb_slow_mode ? 1500 : 250;
        try_one(sel_idx, sel_interval);

        const size_t max_others = std::min<size_t>(n - 1, tinexus::common::shm::kMaxThumbSlots - 1);
        for (size_t step = 0; step < max_others && used_us < kTickBudgetUs; ++step) {
            const size_t idx = (m_thumb_rr_cursor + step) % n;
            if (idx == sel_idx) continue;
            try_one(idx, other_interval);
        }
        if (n > 0) {
            m_thumb_rr_cursor = (m_thumb_rr_cursor + 1) % n;
        }
        if (alttab_bench_enabled() && (updated > 0 || used_us > 0)) {
            log::info("[AltTab-Bench] tick updated={} total_us={} slow_mode={} windows={}",
                      static_cast<int>(updated), monotonic_us_now() - tick_start_us, m_thumb_slow_mode, n);
        }
        out_revs.count = updated;
        return updated > 0;
    }

bool WlrootsBackend::capture_all_eligible_thumbnails(bool force) noexcept {
        bool any_updated = false;
        for (const auto& w : m_toplevels) {
            if (!w || w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) continue;
            if (!w->toplevel->base->surface->mapped || w->toplevel->base->surface == m_lock_surface) continue;
            if (w->state_machine.state() == WindowState::Minimized && get_thumb_rev(reinterpret_cast<uint64_t>(w.get())) > 0) {
                continue;
            }
            if (capture_window_thumbnail(w.get(), force)) {
                any_updated = true;
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || xw->is_closing || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped) continue;
            if (xw->state_machine.state() == WindowState::Minimized && get_thumb_rev(reinterpret_cast<uint64_t>(xw.get())) > 0) {
                continue;
            }
            if (capture_window_thumbnail(xw.get(), force)) {
                any_updated = true;
            }
        }
        return any_updated;
    }

void WlrootsBackend::request_move(void* wrapper) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) begin_interactive_move(w);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) begin_xwayland_interactive_move(w);
        }
    }

void WlrootsBackend::request_resize(void* wrapper, uint32_t edges) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) begin_interactive_resize(w, edges);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) begin_xwayland_interactive_resize(w, edges);
        }
    }

void WlrootsBackend::request_maximize(void* wrapper, bool maximize) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) toplevel_set_maximized(w, maximize);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) xwayland_set_maximized(w, maximize);
        }
    }

void WlrootsBackend::request_minimize(void* wrapper, bool minimize) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(wrapper);
            if (w) toplevel_set_minimized(w, minimize);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<XwaylandWrapper*>(wrapper);
            if (w) xwayland_set_minimized(w, minimize);
        }
    }

void WlrootsBackend::request_close(void* wrapper) {
        auto* base = static_cast<WindowWrapperBase*>(wrapper);
        if (!base) return;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            close_toplevel_with_fade(static_cast<ToplevelWrapper*>(wrapper));
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            close_xwayland_with_fade(static_cast<XwaylandWrapper*>(wrapper));
        }
    }

bool WlrootsBackend::is_window_maximized(void* wrapper) const {
        auto* base = static_cast<const WindowWrapperBase*>(wrapper);
        if (!base) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<const ToplevelWrapper*>(wrapper);
            return w ? w->is_maximized : false;
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* w = static_cast<const XwaylandWrapper*>(wrapper);
            return w ? w->is_maximized : false;
        }
        return false;
    }

void WlrootsBackend::on_decoration_mode_changed(struct wlr_xdg_toplevel* toplevel) {
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel == toplevel) {
                ensure_decoration_mode(w.get());
                break;
            }
        }
    }

void WlrootsBackend::attach_ssd_frame(ToplevelWrapper* wrapper) {
        if (!wrapper || wrapper->frame || !wrapper->toplevel || !wrapper->scene_tree) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;

        struct wlr_scene_tree* parent_tree = nullptr;
        if (wrapper->workspace_id > 0) {
            parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        }
        if (!parent_tree) parent_tree = m_scene_tree_normal;

        TinexusWindowFrame* frame = TinexusDecorationManager::instance().create_frame(toplevel, parent_tree);
        if (!frame || !frame->frame_tree || !frame->client_tree) return;

        // Position root frame tree at current window position
        int cur_x = wrapper->scene_tree->node.x;
        int cur_y = wrapper->scene_tree->node.y;
        wlr_scene_node_set_position(&frame->frame_tree->node, cur_x, cur_y);

        // Reparent client surface scene tree to frame->client_tree
        auto* client_scene = static_cast<struct wlr_scene_tree*>(toplevel->base->data);
        if (client_scene) {
            wlr_scene_node_reparent(&client_scene->node, frame->client_tree);
            wlr_scene_node_set_position(&client_scene->node, 0, 0);
        }

        wrapper->frame = frame;
        wrapper->scene_tree = frame->frame_tree;

        int32_t w = toplevel->base->current.geometry.width;
        int32_t h = toplevel->base->current.geometry.height;
        if (w > 0 && h > 0) {
            frame->update_geometry(w, h);
        }

        log::info("[Decoration] Attached Tinexus SSD frame to toplevel {} (app_id='{}')",
                  static_cast<void*>(toplevel), toplevel->app_id ? toplevel->app_id : "unknown");
    }

void WlrootsBackend::detach_ssd_frame(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->frame || !wrapper->toplevel) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;

        auto* client_scene = static_cast<struct wlr_scene_tree*>(toplevel->base->data);
        if (client_scene) {
            int cur_x = wrapper->frame->frame_tree->node.x;
            int cur_y = wrapper->frame->frame_tree->node.y;
            struct wlr_scene_tree* parent_tree = nullptr;
            if (wrapper->workspace_id > 0) {
                parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
            }
            if (!parent_tree) parent_tree = m_scene_tree_normal;

            wlr_scene_node_reparent(&client_scene->node, parent_tree);
            wlr_scene_node_set_position(&client_scene->node, cur_x, cur_y);
            wrapper->scene_tree = client_scene;
        }

        TinexusDecorationManager::instance().destroy_frame(toplevel);
        wrapper->frame = nullptr;

        log::info("[Decoration] Detached Tinexus SSD frame from toplevel {} (app_id='{}')",
                  static_cast<void*>(toplevel), toplevel->app_id ? toplevel->app_id : "unknown");
    }

void WlrootsBackend::attach_xwayland_ssd_frame(XwaylandWrapper* wrapper) {
        if (!wrapper || wrapper->frame || !wrapper->xsurface || !wrapper->scene_tree) return;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;

        struct wlr_scene_tree* parent_tree = nullptr;
        if (wrapper->workspace_id > 0) {
            parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        }
        if (!parent_tree) parent_tree = m_scene_tree_normal;

        TinexusWindowFrame* frame = TinexusDecorationManager::instance().create_xwayland_frame(xsurface, parent_tree);
        if (!frame || !frame->frame_tree || !frame->client_tree) return;

        // Position root frame tree at current window position
        int cur_x = wrapper->scene_tree->node.x;
        int cur_y = wrapper->scene_tree->node.y;
        wlr_scene_node_set_position(&frame->frame_tree->node, cur_x, cur_y);

        // Reparent client surface scene tree to frame->client_tree
        struct wlr_scene_tree* client_scene = wrapper->client_scene_tree;
        if (!client_scene) return;
        wlr_scene_node_reparent(&client_scene->node, frame->client_tree);
        wlr_scene_node_set_position(&client_scene->node, 0, 0);

        wrapper->frame = frame;
        wrapper->scene_tree = frame->frame_tree;

        int32_t w = xsurface->width > 0 ? xsurface->width : 800;
        int32_t h = xsurface->height > 0 ? xsurface->height : 600;
        frame->update_geometry(w, h);

        log::info("[Decoration] Attached Tinexus SSD frame to XWayland surface {} (class='{}', title='{}')",
                  static_cast<void*>(xsurface),
                  xsurface->c_class ? xsurface->c_class : "unknown",
                  xsurface->title ? xsurface->title : "");
    }

void WlrootsBackend::detach_xwayland_ssd_frame(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->frame || !wrapper->xsurface) return;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;

        struct wlr_scene_tree* client_scene = wrapper->client_scene_tree;
        if (client_scene && wrapper->frame->frame_tree) {
            int cur_x = wrapper->frame->frame_tree->node.x;
            int cur_y = wrapper->frame->frame_tree->node.y;
            struct wlr_scene_tree* parent_tree = nullptr;
            if (wrapper->workspace_id > 0) {
                parent_tree = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
            }
            if (!parent_tree) parent_tree = m_scene_tree_normal;

            wlr_scene_node_reparent(&client_scene->node, parent_tree);
            wlr_scene_node_set_position(&client_scene->node, cur_x, cur_y);
            wrapper->scene_tree = client_scene;
        } else {
            // Client subsurface tree was already destroyed by wlroots on wl_surface destroy.
            wrapper->scene_tree = nullptr;
        }

        TinexusDecorationManager::instance().destroy_xwayland_frame(xsurface);
        wrapper->frame = nullptr;

        log::info("[Decoration] Detached Tinexus SSD frame from XWayland surface {} (class='{}')",
                  static_cast<void*>(xsurface),
                  xsurface->c_class ? xsurface->c_class : "unknown");
    }

void WlrootsBackend::ensure_decoration_mode(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base) return;
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        const char* app_id = toplevel->app_id;

        bool is_native = TinexusDecorationManager::is_native_csd_app(app_id);
        bool client_wants_csd = TinexusDecorationManager::instance().client_wants_csd(toplevel);
        bool client_wants_ssd = TinexusDecorationManager::instance().client_wants_ssd(toplevel);

        bool should_have_ssd = false;
        // 1. Native Tinexus apps & CSD-preferring apps (Firefox, Chromium) or clients
        //    that explicitly negotiated CLIENT_SIDE must NEVER have an SSD frame.
        if (is_native || client_wants_csd) {
            should_have_ssd = false;
        } else if (client_wants_ssd) {
            // 2. Client explicitly requested SERVER_SIDE via zxdg_decoration_manager_v1
            should_have_ssd = true;
        } else {
            // 3. Client genuinely advertised no preference at all or lacks decoration protocol (e.g. foot, mpv) -> attach SSD
            should_have_ssd = true;
        }

        if (should_have_ssd && !wrapper->frame) {
            attach_ssd_frame(wrapper);
        } else if (!should_have_ssd && wrapper->frame) {
            // Immediately detach any pre-existing or stale SSD frame if mode resolved to CLIENT_SIDE
            detach_ssd_frame(wrapper);
        }
    }


[[nodiscard]] bool WlrootsBackend::has_active_diffusion(uint64_t window_id) const noexcept {
        return m_active_diffusions.find(window_id) != m_active_diffusions.end();
    }

[[nodiscard]] bool WlrootsBackend::has_pending_max_diffusion(uint64_t window_id) const noexcept {
        return m_pending_max_diffusions.find(window_id) != m_pending_max_diffusions.end();
    }

int WlrootsBackend::handle_pending_max_diffusion_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        const int64_t now_ms = monotonic_ms();
        std::vector<uint64_t> due;
        int64_t next_rem = 0;
        for (const auto& [id, pm] : self->m_pending_max_diffusions) {
            if (now_ms >= pm.deadline_ms) {
                due.push_back(id);
            } else {
                const int64_t rem = std::max<int64_t>(10, pm.deadline_ms - now_ms);
                next_rem = (next_rem == 0) ? rem : std::min(next_rem, rem);
            }
        }
        for (uint64_t id : due) {
            self->maybe_trigger_pending_max_diffusion(id, 0, 0, true);
        }
        if (next_rem > 0 && self->m_pending_max_diffusion_timer) {
            wl_event_source_timer_update(self->m_pending_max_diffusion_timer, static_cast<int>(next_rem));
        }
        return 0;
    }

void WlrootsBackend::defer_maximized_diffusion(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const WorkArea& wa,
        const WorkArea& client_wa,
        bool is_xwayland) noexcept {
        if (!real_scene_tree || !out) return;
        AnimationManager::instance().cancel_animation(anim_id);
        PendingMaxDiffusion pm{};
        pm.window_id = anim_id;
        pm.real_scene_tree = real_scene_tree;
        pm.out = out;
        pm.wa = wa;
        pm.client_wa = client_wa;
        pm.is_xwayland = is_xwayland;
        pm.deadline_ms = monotonic_ms() + 450;
        m_pending_max_diffusions[anim_id] = pm;
        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        if (!m_pending_max_diffusion_timer && m_display) {
            struct wl_event_loop* loop = wl_display_get_event_loop(m_display);
            if (loop) {
                m_pending_max_diffusion_timer = wl_event_loop_add_timer(loop, handle_pending_max_diffusion_timer, this);
            }
        }
        if (m_pending_max_diffusion_timer) {
            wl_event_source_timer_update(m_pending_max_diffusion_timer, 450);
        }
    }

void WlrootsBackend::maybe_trigger_pending_max_diffusion(uint64_t window_id, int32_t cur_w, int32_t cur_h, bool force_timeout) noexcept {
        auto it = m_pending_max_diffusions.find(window_id);
        if (it == m_pending_max_diffusions.end()) return;
        const PendingMaxDiffusion pm = it->second;
        int32_t buf_w = 0, buf_h = 0;
        get_scene_tree_max_buffer_size(pm.real_scene_tree, buf_w, buf_h);
        if (!force_timeout) {
            if (std::abs(cur_w - pm.client_wa.width) > 2 || std::abs(cur_h - pm.client_wa.height) > 2) {
                return;
            }
            if (buf_w > 0 && buf_h > 0 &&
                (std::abs(buf_w - pm.client_wa.width) > 2 || std::abs(buf_h - pm.client_wa.height) > 2)) {
                return;
            }
        }
        m_pending_max_diffusions.erase(it);

        bool valid_live = false;
        int32_t geom_x = 0, geom_y = 0;
        int32_t w = cur_w, h = cur_h;
        TinexusWindowFrame* frame = nullptr;
        if (pm.is_xwayland) {
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                    !xw->is_closing && xw->is_maximized &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                    xw->scene_tree == pm.real_scene_tree) {
                    if (w <= 0) w = xw->xsurface->width;
                    if (h <= 0) h = xw->xsurface->height;
                    frame = xw->frame;
                    valid_live = true;
                    break;
                }
            }
        } else {
            for (const auto& tw : m_toplevels) {
                if (tw && reinterpret_cast<uint64_t>(tw.get()) == window_id &&
                    !tw->is_closing && tw->is_maximized &&
                    tw->state_machine.state() != WindowState::Minimized &&
                    tw->toplevel && tw->toplevel->base && tw->toplevel->base->surface &&
                    tw->toplevel->base->surface->mapped &&
                    tw->scene_tree == pm.real_scene_tree) {
                    if (w <= 0) w = tw->toplevel->base->current.geometry.width;
                    if (h <= 0) h = tw->toplevel->base->current.geometry.height;
                    if (!tw->frame && tw->toplevel->base->current.geometry.width > 0) {
                        geom_x = tw->toplevel->base->current.geometry.x;
                        geom_y = tw->toplevel->base->current.geometry.y;
                    }
                    frame = tw->frame;
                    valid_live = true;
                    break;
                }
            }
        }
        if (!valid_live) return;

        // Cancel any pre-map geometry animation and reset scale before snapshotting.
        AnimationManager::instance().cancel_animation(window_id);
        if (frame && w > 0 && h > 0) {
            frame->update_geometry(w, h);
        }
        apply_window_visual_transform_xy(pm.real_scene_tree, frame, 1.0, 1.0, 1.0);
        wlr_scene_node_set_position(&pm.real_scene_tree->node, pm.wa.x, pm.wa.y);
        wlr_scene_node_set_enabled(&pm.real_scene_tree->node, true);
        // Use the full maximized work area and let snapshot fill any smaller fallback buffer on timeout.
        const DiffusionRect max_rect{
            static_cast<double>(pm.wa.x),
            static_cast<double>(pm.wa.y),
            static_cast<double>(pm.wa.width),
            static_cast<double>(pm.wa.height)
        };
        if (const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG"); log_env && std::strcmp(log_env, "1") == 0) {
            log::info("[Diffusion] Pending max triggered win={} timeout={} cur={}x{} buf={}x{} target={}x{} rect=({:.0f},{:.0f} {:.0f}x{:.0f})",
                      window_id, force_timeout ? 1 : 0, w, h, buf_w, buf_h, pm.client_wa.width, pm.client_wa.height,
                      max_rect.x, max_rect.y, max_rect.w, max_rect.h);
        }
        if (!start_diffusion_open_animation(
                window_id, pm.real_scene_tree, pm.out, max_rect, DiffusionPadding{}, geom_x, geom_y, pm.is_xwayland, true)) {
            wlr_scene_node_set_enabled(&pm.real_scene_tree->node, true);
        }
    }

[[nodiscard]] std::pair<double, double> WlrootsBackend::compute_output_logo_anchor(struct wlr_output* out) const noexcept {
        if (!out) return {0.0, 16.0};
        const OutputGeometry out_geom = get_output_geometry(out);
        const WorkArea wa = out_geom.work_area();
        const double top_inset = (wa.y > out_geom.global_y)
            ? static_cast<double>(wa.y - out_geom.global_y)
            : 32.0;
        const double logo_x = static_cast<double>(out_geom.global_x) + static_cast<double>(out_geom.width) * 0.5;
        const double logo_y = static_cast<double>(out_geom.global_y) + top_inset * 0.5;
        return {logo_x, logo_y};
    }

void WlrootsBackend::collect_diffusion_scene_drawables(
        struct wlr_scene_tree* tree,
        int32_t offset_x,
        int32_t offset_y,
        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>>& out_items,
        bool ignore_root_enabled,
        bool include_unmapped_surfaces) {
        if (!tree || (!ignore_root_enabled && !include_unmapped_surfaces && !tree->node.enabled)) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            const int32_t nx = offset_x + node->x;
            const int32_t ny = offset_y + node->y;
            if (node->type == WLR_SCENE_NODE_TREE) {
                if (!node->enabled && !include_unmapped_surfaces) continue;
                collect_diffusion_scene_drawables(
                    wlr_scene_tree_from_node(node), nx, ny, out_items, false, include_unmapped_surfaces);
            } else if (node->type == WLR_SCENE_NODE_RECT) {
                if (!node->enabled) continue;
                out_items.emplace_back(true, wlr_scene_rect_from_node(node), nullptr, nx, ny);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                auto* sb = wlr_scene_buffer_from_node(node);
                if (!sb) continue;
                if (!node->enabled) {
                    if (!include_unmapped_surfaces) continue;
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(sb);
                    if (!ssurf || !ssurf->surface || !ssurf->surface->buffer) continue;
                }
                out_items.emplace_back(false, nullptr, sb, nx, ny);
            }
        }
    }

void WlrootsBackend::get_scene_tree_max_buffer_size(
        struct wlr_scene_tree* tree,
        int32_t& out_w,
        int32_t& out_h) noexcept {
        if (!tree) return;
        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>> drawables;
        collect_diffusion_scene_drawables(tree, 0, 0, drawables, true);
        int64_t best_area = 0;
        for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
            (void)rect_node; (void)nx; (void)ny;
            if (is_rect || !buf_node) continue;
            struct wlr_buffer* src_buf = buf_node->buffer;
            int32_t dw = buf_node->dst_width;
            int32_t dh = buf_node->dst_height;
            if (!src_buf) {
                struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                    src_buf = &ssurf->surface->buffer->base;
                    if (dw <= 0) dw = ssurf->surface->current.width;
                    if (dh <= 0) dh = ssurf->surface->current.height;
                }
            }
            if (!src_buf) continue;
            if (dw <= 0) dw = src_buf->width;
            if (dh <= 0) dh = src_buf->height;
            const int64_t area = static_cast<int64_t>(dw) * static_cast<int64_t>(dh);
            if (area > best_area) {
                best_area = area;
                out_w = dw;
                out_h = dh;
            }
        }
    }

struct wlr_buffer* WlrootsBackend::capture_window_diffusion_snapshot(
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
        bool include_unmapped_surfaces,
        bool ignore_root_enabled) noexcept {
        out_snap_scale = 1.0;
        out_px_w = 0;
        out_px_h = 0;
        if (!real_tree || !m_wlr_renderer || !m_wlr_allocator) return nullptr;
        const double snap_w = win_rect.w + pad.left + pad.right;
        const double snap_h = win_rect.h + pad.top + pad.bottom;
        if (snap_w <= 0.0 || snap_h <= 0.0) return nullptr;

        double snap_scale = std::max(1.0, output_scale);
        constexpr double kMaxSnapDim = 4096.0;
        if (snap_w * snap_scale > kMaxSnapDim) snap_scale = kMaxSnapDim / snap_w;
        if (snap_h * snap_scale > kMaxSnapDim) snap_scale = kMaxSnapDim / snap_h;
        snap_scale = std::max(0.25, snap_scale);

        const int32_t px_w = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(snap_w * snap_scale)));
        const int32_t px_h = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(snap_h * snap_scale)));

        const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
            m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
        if (!rfmts) return nullptr;
        const struct wlr_drm_format* fmt = nullptr;
        for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888}) {
            fmt = wlr_drm_format_set_get(rfmts, candidate);
            if (fmt) break;
        }
        if (!fmt) {
            log::warn("[Diffusion] Renderer lacks ARGB8888/ABGR8888 alpha format; falling back to standard open");
            return nullptr;
        }

        struct wlr_buffer* buf = wlr_allocator_create_buffer(m_wlr_allocator, px_w, px_h, fmt);
        if (!buf) {
            log::warn("[Diffusion] Failed to allocate {}x{} snapshot buffer", px_w, px_h);
            return nullptr;
        }

        struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_wlr_renderer, buf, nullptr);
        if (!pass) {
            wlr_buffer_drop(buf);
            return nullptr;
        }

        struct wlr_render_rect_options clear_opts{};
        clear_opts.box = {0, 0, px_w, px_h};
        clear_opts.color = {0.0f, 0.0f, 0.0f, 0.0f};
        clear_opts.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
        wlr_render_pass_add_rect(pass, &clear_opts);

        std::vector<std::tuple<bool, struct wlr_scene_rect*, struct wlr_scene_buffer*, int32_t, int32_t>> drawables;
        collect_diffusion_scene_drawables(real_tree, 0, 0, drawables, ignore_root_enabled, include_unmapped_surfaces);

        struct wlr_scene_buffer* fill_target_buf = nullptr;
        if (fill_if_smaller) {
            int64_t best_area = 0;
            int32_t best_dw = 0, best_dh = 0;
            for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
                (void)rect_node; (void)nx; (void)ny;
                if (is_rect || !buf_node) continue;
                struct wlr_buffer* src_buf = buf_node->buffer;
                int32_t dw = buf_node->dst_width;
                int32_t dh = buf_node->dst_height;
                if (!src_buf) {
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                    if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                        src_buf = &ssurf->surface->buffer->base;
                        if (dw <= 0) dw = ssurf->surface->current.width;
                        if (dh <= 0) dh = ssurf->surface->current.height;
                    }
                }
                if (!src_buf) continue;
                if (dw <= 0) dw = src_buf->width;
                if (dh <= 0) dh = src_buf->height;
                const int64_t area = static_cast<int64_t>(dw) * static_cast<int64_t>(dh);
                if (area > best_area) {
                    best_area = area;
                    best_dw = dw;
                    best_dh = dh;
                    fill_target_buf = buf_node;
                }
            }
            if (fill_target_buf && best_dw > 0 && best_dh > 0 &&
                static_cast<int32_t>(std::lround(best_dw * snap_scale)) >= px_w - 2 &&
                static_cast<int32_t>(std::lround(best_dh * snap_scale)) >= px_h - 2) {
                fill_target_buf = nullptr;
            }
        }

        const double origin_x = static_cast<double>(geom_x) - pad.left;
        const double origin_y = static_cast<double>(geom_y) - pad.top;
        std::vector<struct wlr_texture*> textures;
        textures.reserve(drawables.size());
        if (log_debug) {
            log::info("[DiffusionSnap] snap={}x{} scale={:.2f} origin=({:.0f},{:.0f}) drawables={}",
                      px_w, px_h, snap_scale, origin_x, origin_y, drawables.size());
        }

        for (const auto& [is_rect, rect_node, buf_node, nx, ny] : drawables) {
            if (is_rect && rect_node) {
                const int dx0 = static_cast<int>(std::lround((static_cast<double>(nx) - origin_x) * snap_scale));
                const int dy0 = static_cast<int>(std::lround((static_cast<double>(ny) - origin_y) * snap_scale));
                const int dx1 = static_cast<int>(std::lround((static_cast<double>(nx + rect_node->width) - origin_x) * snap_scale));
                const int dy1 = static_cast<int>(std::lround((static_cast<double>(ny + rect_node->height) - origin_y) * snap_scale));
                if (dx1 <= dx0 || dy1 <= dy0) continue;
                struct wlr_render_rect_options ro{};
                ro.box = {dx0, dy0, dx1 - dx0, dy1 - dy0};
                ro.color = {rect_node->color[0], rect_node->color[1], rect_node->color[2], rect_node->color[3]};
                ro.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                wlr_render_pass_add_rect(pass, &ro);
            } else if (!is_rect && buf_node) {
                struct wlr_buffer* src_buf = buf_node->buffer;
                int32_t dw = buf_node->dst_width;
                int32_t dh = buf_node->dst_height;
                if (!src_buf) {
                    struct wlr_scene_surface* ssurf = wlr_scene_surface_try_from_buffer(buf_node);
                    if (ssurf && ssurf->surface && ssurf->surface->buffer) {
                        src_buf = &ssurf->surface->buffer->base;
                        if (dw <= 0) dw = ssurf->surface->current.width;
                        if (dh <= 0) dh = ssurf->surface->current.height;
                    }
                }
                if (!src_buf) {
                    if (log_debug) log::warn("[DiffusionSnap] skipped null buffer at ({},{})", nx, ny);
                    continue;
                }
                if (dw <= 0) dw = src_buf->width;
                if (dh <= 0) dh = src_buf->height;
                if (dw <= 0 || dh <= 0) continue;
                struct wlr_texture* tex = wlr_texture_from_buffer(m_wlr_renderer, src_buf);
                if (!tex) {
                    if (log_debug) log::warn("[DiffusionSnap] wlr_texture_from_buffer FAILED at ({},{}) {}x{}", nx, ny, dw, dh);
                    continue;
                }
                int dx0 = static_cast<int>(std::lround((static_cast<double>(nx) - origin_x) * snap_scale));
                int dy0 = static_cast<int>(std::lround((static_cast<double>(ny) - origin_y) * snap_scale));
                int dx1 = static_cast<int>(std::lround((static_cast<double>(nx + dw) - origin_x) * snap_scale));
                int dy1 = static_cast<int>(std::lround((static_cast<double>(ny + dh) - origin_y) * snap_scale));
                if (fill_target_buf && buf_node == fill_target_buf && (dx1 - dx0 < px_w - 2 || dy1 - dy0 < px_h - 2)) {
                    log::info("[Diffusion] Scaled smaller maximized snapshot buffer {}x{} -> {}x{} (no transparent gap)",
                              dx1 - dx0, dy1 - dy0, px_w, px_h);
                    dx0 = 0;
                    dy0 = 0;
                    dx1 = px_w;
                    dy1 = px_h;
                }
                if (log_debug) {
                    log::info("[DiffusionSnap] buf ({},{}) {}x{} bw={} bh={} -> dst=({},{}) {}x{} op={:.2f} src=({:.1f},{:.1f},{:.1f},{:.1f}) had_sb_buf={}",
                              nx, ny, dw, dh, src_buf->width, src_buf->height,
                              dx0, dy0, dx1 - dx0, dy1 - dy0, buf_node->opacity,
                              buf_node->src_box.x, buf_node->src_box.y, buf_node->src_box.width, buf_node->src_box.height,
                              buf_node->buffer != nullptr ? 1 : 0);
                }
                if (dx1 <= dx0 || dy1 <= dy0) {
                    wlr_texture_destroy(tex);
                    continue;
                }
                struct wlr_render_texture_options to{};
                to.texture = tex;
                to.src_box = buf_node->src_box;
                to.dst_box = {dx0, dy0, dx1 - dx0, dy1 - dy0};
                to.transform = buf_node->transform;
                to.alpha = (buf_node->opacity < 0.999f) ? &buf_node->opacity : nullptr;
                to.filter_mode = WLR_SCALE_FILTER_BILINEAR;
                to.blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED;
                wlr_render_pass_add_texture(pass, &to);
                textures.push_back(tex);
            }
        }

        const bool submitted = wlr_render_pass_submit(pass);
        for (auto* t : textures) {
            if (t) wlr_texture_destroy(t);
        }
        if (!submitted) {
            wlr_buffer_drop(buf);
            log::warn("[Diffusion] Offscreen snapshot render pass failed");
            return nullptr;
        }
        if (include_unmapped_surfaces && textures.empty()) {
            wlr_buffer_drop(buf);
            if (log_debug) {
                log::info("[DiffusionSnap] skipping empty unmapped snapshot (no surface textures)");
            }
            return nullptr;
        }
        out_snap_scale = snap_scale;
        out_px_w = px_w;
        out_px_h = px_h;
        return buf;
    }

bool WlrootsBackend::init_strip_fallback_nodes(DiffusionAnimState& st) noexcept {
        if (!st.diffusion_tree || !st.snapshot_buf) return false;
        if (!st.strips.empty()) return true;
        st.strips.reserve(st.strip_count);
        for (size_t i = 0; i < st.strip_count; ++i) {
            struct wlr_scene_buffer* sb = wlr_scene_buffer_create(st.diffusion_tree, st.snapshot_buf);
            if (!sb) {
                for (auto* created : st.strips) {
                    if (created) wlr_scene_buffer_set_buffer(created, nullptr);
                }
                st.strips.clear();
                return false;
            }
            wlr_scene_node_set_enabled(&sb->node, false);
            st.strips.push_back(sb);
        }
        return true;
    }

void WlrootsBackend::release_gl_warp_resources(DiffusionAnimState& st) noexcept {
        if (st.warp_scene_buf) {
            wlr_scene_buffer_set_buffer(st.warp_scene_buf, nullptr);
            wlr_scene_node_destroy(&st.warp_scene_buf->node);
            st.warp_scene_buf = nullptr;
        }
        for (auto*& wb : st.warp_buffers) {
            if (wb) {
                wlr_buffer_drop(wb);
                wb = nullptr;
            }
        }
        if (st.snapshot_tex) {
            wlr_texture_destroy(st.snapshot_tex);
            st.snapshot_tex = nullptr;
        }
        st.use_gl_warp = false;
    }

[[nodiscard]] size_t WlrootsBackend::active_warp_diffusion_count() const noexcept {
        size_t n = 0;
        for (const auto& [id, st] : m_active_diffusions) {
            (void)id;
            if (st && !st->is_fade) ++n;
        }
        return n;
    }

bool WlrootsBackend::init_fade_node(DiffusionAnimState& st) noexcept {
        if (!st.diffusion_tree || !st.snapshot_buf) return false;
        struct wlr_scene_buffer* sb = wlr_scene_buffer_create(st.diffusion_tree, st.snapshot_buf);
        if (!sb) return false;
        const int32_t dst_w = std::max<int32_t>(
            1, static_cast<int32_t>(std::lround(st.win_rect.w + st.pad.left + st.pad.right)));
        const int32_t dst_h = std::max<int32_t>(
            1, static_cast<int32_t>(std::lround(st.win_rect.h + st.pad.top + st.pad.bottom)));
        wlr_scene_buffer_set_dest_size(sb, dst_w, dst_h);
        wlr_scene_buffer_set_filter_mode(sb, WLR_SCALE_FILTER_BILINEAR);
        wlr_scene_node_set_position(
            &sb->node,
            static_cast<int32_t>(std::lround(st.win_rect.x - st.pad.left)),
            static_cast<int32_t>(std::lround(st.win_rect.y - st.pad.top)));
        st.fade_scene_buf = sb;
        st.is_fade = true;
        return true;
    }

void WlrootsBackend::apply_diffusion_frame_to_nodes(DiffusionAnimState& st, double t, double elapsed_ms) noexcept {
        st.last_t = std::clamp(t, 0.0, 1.0);
        if (st.is_fade) {
            if (st.fade_scene_buf) {
                const float op = static_cast<float>(st.last_t);
                wlr_scene_buffer_set_opacity(st.fade_scene_buf, op);
                wlr_scene_node_set_enabled(&st.fade_scene_buf->node, op > 0.005f);
            }
            ++st.frame_count;
            if (st.log_ticks) {
                log::info("[DiffusionTick] mode=fade win={} elapsed_ms={:.2f} t={:.4f}",
                          st.window_id, elapsed_ms, st.last_t);
            }
            return;
        }
        if (st.use_gl_warp) {
            const DiffusionMeshParams mp = compute_diffusion_mesh(
                st.win_rect, st.pad, st.canvas_rect, st.logo_x, st.logo_y, t, st.mesh_rows,
                st.neck_half_w, st.output_w);
            if (!mp.visible) {
                if (st.warp_scene_buf) {
                    wlr_scene_node_set_enabled(&st.warp_scene_buf->node, false);
                }
                if (st.log_ticks) {
                    log::info("[DiffusionTick] mode=gl_warp win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} visible=0",
                              st.window_id, elapsed_ms, t, mp.padded_top, mp.padded_bottom);
                }
                return;
            }
            struct wlr_buffer* free_buf = nullptr;
            size_t chosen = st.warp_buf_idx;
            for (size_t attempt = 0; attempt < st.warp_buffers.size(); ++attempt) {
                const size_t idx = (st.warp_buf_idx + 1 + attempt) % st.warp_buffers.size();
                if (st.warp_buffers[idx] && st.warp_buffers[idx]->n_locks == 0) {
                    free_buf = st.warp_buffers[idx];
                    chosen = idx;
                    break;
                }
            }
            if (!free_buf) {
                // All swapchain buffers are locked by the scene/GPU; skip this frame safely.
                return;
            }
            const int64_t t0_us = monotonic_us_now();
            const bool ok = m_diffusion_gl_warp.render(
                m_wlr_renderer, st.snapshot_tex, free_buf, mp, st.snap_scale);
            const int64_t dt_us = std::max<int64_t>(0, monotonic_us_now() - t0_us);
            if (ok) {
                st.warp_buf_idx = chosen;
                ++st.frame_count;
                st.warp_us_sum += dt_us;
                st.warp_us_max = std::max(st.warp_us_max, dt_us);
                wlr_scene_buffer_set_buffer(st.warp_scene_buf, free_buf);
                wlr_scene_buffer_set_dest_size(
                    st.warp_scene_buf,
                    std::max<int32_t>(1, static_cast<int32_t>(std::lround(st.canvas_rect.w))),
                    std::max<int32_t>(1, static_cast<int32_t>(std::lround(st.canvas_rect.h))));
                wlr_scene_buffer_set_filter_mode(st.warp_scene_buf, WLR_SCALE_FILTER_BILINEAR);
                wlr_scene_node_set_position(
                    &st.warp_scene_buf->node,
                    static_cast<int32_t>(std::lround(st.canvas_rect.x)),
                    static_cast<int32_t>(std::lround(st.canvas_rect.y)));
                wlr_scene_node_set_enabled(&st.warp_scene_buf->node, true);
                if (st.log_ticks) {
                    log::info("[DiffusionTick] mode=gl_warp win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} warp_us={}",
                              st.window_id, elapsed_ms, t, mp.padded_top, mp.padded_bottom, dt_us);
                }
                return;
            }
            log::warn("[Diffusion] GLES2 warp render failed; falling back to strip path for win={}", st.window_id);
            release_gl_warp_resources(st);
            if (!init_strip_fallback_nodes(st)) {
                return;
            }
        }

        const DiffusionFrame f = compute_diffusion_frame(
            st.win_rect, st.pad, st.logo_x, st.logo_y, t, st.strip_count,
            st.neck_half_w, st.output_w);
        const size_t count = std::min(st.strips.size(), f.strips.size());
        for (size_t i = 0; i < count; ++i) {
            struct wlr_scene_buffer* sb = st.strips[i];
            if (!sb) continue;
            const DiffusionStrip& gs = f.strips[i];
            if (!gs.enabled || gs.dst_h <= 0 || gs.dst_w <= 0) {
                wlr_scene_node_set_enabled(&sb->node, false);
                continue;
            }
            const double sx = std::clamp(gs.src_x * st.snap_scale, 0.0, static_cast<double>(st.snap_px_w));
            const double sy = std::clamp(gs.src_y * st.snap_scale, 0.0, static_cast<double>(st.snap_px_h));
            const double sw = std::clamp(gs.src_w * st.snap_scale, 1.0, static_cast<double>(st.snap_px_w) - sx);
            const double sh = std::clamp(gs.src_h * st.snap_scale, 1.0, static_cast<double>(st.snap_px_h) - sy);
            struct wlr_fbox sbox{sx, sy, sw, sh};
            wlr_scene_buffer_set_source_box(sb, &sbox);
            wlr_scene_buffer_set_dest_size(sb, gs.dst_w, gs.dst_h);
            wlr_scene_buffer_set_filter_mode(sb, WLR_SCALE_FILTER_BILINEAR);
            wlr_scene_node_set_position(&sb->node, gs.dst_x, gs.dst_y);
            wlr_scene_node_set_enabled(&sb->node, true);
        }
        ++st.frame_count;
        if (st.log_ticks) {
            log::info("[DiffusionTick] mode=strips win={} elapsed_ms={:.2f} t={:.4f} top={:.1f} bottom={:.1f} visible={}/{}",
                      st.window_id, elapsed_ms, f.t, f.win_top, f.win_bottom, f.visible_strip_count, count);
        }
    }

void WlrootsBackend::count_scene_nodes_and_buffers(
        struct wlr_scene_tree* tree,
        size_t& out_nodes,
        size_t& out_buffers) noexcept {
        if (!tree) return;
        struct wlr_scene_node* node = nullptr;
        wl_list_for_each(node, &tree->children, link) {
            ++out_nodes;
            if (node->type == WLR_SCENE_NODE_TREE) {
                count_scene_nodes_and_buffers(wlr_scene_tree_from_node(node), out_nodes, out_buffers);
            } else if (node->type == WLR_SCENE_NODE_BUFFER) {
                ++out_buffers;
            }
        }
    }

void WlrootsBackend::cleanup_diffusion_state(uint64_t window_id, bool restore_real) noexcept {
        if (auto pmit = m_pending_max_diffusions.find(window_id); pmit != m_pending_max_diffusions.end()) {
            struct wlr_scene_tree* real_tree = pmit->second.real_scene_tree;
            const bool is_xw = pmit->second.is_xwayland;
            m_pending_max_diffusions.erase(pmit);
            if (restore_real && real_tree) {
                bool safe_enable = false;
                if (is_xw) {
                    for (const auto& xw : m_xwayland_surfaces) {
                        if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                            !xw->is_closing && xw->state_machine.state() != WindowState::Minimized &&
                            xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                            xw->scene_tree == real_tree) {
                            safe_enable = true;
                            break;
                        }
                    }
                } else {
                    for (const auto& w : m_toplevels) {
                        if (w && reinterpret_cast<uint64_t>(w.get()) == window_id &&
                            !w->is_closing && w->state_machine.state() != WindowState::Minimized &&
                            w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                            w->toplevel->base->surface->mapped &&
                            w->scene_tree == real_tree) {
                            safe_enable = true;
                            break;
                        }
                    }
                }
                if (safe_enable) {
                    wlr_scene_node_set_enabled(&real_tree->node, true);
                }
            }
        }

        auto it = m_active_diffusions.find(window_id);
        if (it == m_active_diffusions.end()) return;
        std::unique_ptr<DiffusionAnimState> st = std::move(it->second);
        m_active_diffusions.erase(it);
        if (!st || st->cleaned_up) return;
        st->cleaned_up = true;

        const bool was_gl_warp = st->use_gl_warp;
        const uint64_t fcount = st->frame_count;
        const int64_t avg_us = (fcount > 0) ? (st->warp_us_sum / static_cast<int64_t>(fcount)) : 0;
        const int64_t max_us = st->warp_us_max;

        release_gl_warp_resources(*st);
        if (st->fade_scene_buf) {
            wlr_scene_buffer_set_buffer(st->fade_scene_buf, nullptr);
            st->fade_scene_buf = nullptr;
        }
        for (auto* sb : st->strips) {
            if (sb) {
                wlr_scene_buffer_set_buffer(sb, nullptr);
            }
        }
        st->strips.clear();
        if (st->diffusion_tree) {
            wlr_scene_node_destroy(&st->diffusion_tree->node);
            st->diffusion_tree = nullptr;
        }
        if (st->snapshot_buf) {
            wlr_buffer_drop(st->snapshot_buf);
            st->snapshot_buf = nullptr;
        }

        if (st->log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=after mode={} win={} restore={} frames={} warp_us_avg={} warp_us_max={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      was_gl_warp ? "gl_warp" : "strips", window_id, restore_real ? 1 : 0,
                      fcount, avg_us, max_us, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        if (!restore_real || !st->real_scene_tree) return;
        bool safe_to_enable = false;
        if (st->is_xwayland) {
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && reinterpret_cast<uint64_t>(xw.get()) == window_id &&
                    !xw->is_closing &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    xw->xsurface && xw->xsurface->surface && xw->xsurface->surface->mapped &&
                    xw->scene_tree == st->real_scene_tree) {
                    safe_to_enable = true;
                    break;
                }
            }
        } else {
            for (const auto& w : m_toplevels) {
                if (w && reinterpret_cast<uint64_t>(w.get()) == window_id &&
                    !w->is_closing &&
                    w->state_machine.state() != WindowState::Minimized &&
                    w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                    w->toplevel->base->surface->mapped &&
                    w->scene_tree == st->real_scene_tree) {
                    safe_to_enable = true;
                    break;
                }
            }
        }
        if (safe_to_enable) {
            wlr_scene_node_set_enabled(&st->real_scene_tree->node, true);
        }
    }

void WlrootsBackend::cancel_all_diffusion_animations() noexcept {
        if (m_pending_max_diffusion_timer) {
            wl_event_source_remove(m_pending_max_diffusion_timer);
            m_pending_max_diffusion_timer = nullptr;
        }
        m_pending_max_diffusions.clear();
        std::vector<uint64_t> ids;
        ids.reserve(m_active_diffusions.size());
        for (const auto& [id, st] : m_active_diffusions) {
            (void)st;
            ids.push_back(id);
        }
        for (uint64_t id : ids) {
            cleanup_diffusion_state(id, false);
        }
        for (auto& [id, ps] : m_pending_close_snapshots) {
            (void)id;
            if (ps.snapshot_buf) {
                wlr_buffer_drop(ps.snapshot_buf);
                ps.snapshot_buf = nullptr;
            }
        }
        m_pending_close_snapshots.clear();
    }

uint64_t WlrootsBackend::make_close_diffusion_anim_id() noexcept {
        return 0x8000000000000000ULL | (m_next_close_diffusion_id++);
    }

void WlrootsBackend::prune_stale_pending_close_snapshots(int64_t now_ms) noexcept {
        for (auto it = m_pending_close_snapshots.begin(); it != m_pending_close_snapshots.end(); ) {
            if (now_ms - it->second.captured_ms > 5000) {
                if (it->second.snapshot_buf) wlr_buffer_drop(it->second.snapshot_buf);
                it = m_pending_close_snapshots.erase(it);
            } else {
                ++it;
            }
        }
    }

void WlrootsBackend::discard_pending_close_snapshot(uint64_t window_id) noexcept {
        auto it = m_pending_close_snapshots.find(window_id);
        if (it == m_pending_close_snapshots.end()) return;
        if (it->second.snapshot_buf) {
            wlr_buffer_drop(it->second.snapshot_buf);
        }
        m_pending_close_snapshots.erase(it);
    }

[[nodiscard]] bool WlrootsBackend::is_toplevel_eligible_for_close_diffusion(const ToplevelWrapper* wrapper) const noexcept {
        if (!wrapper || m_shutting_down || m_is_locked || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->scene_tree) {
            return false;
        }
        if (wrapper->is_fullscreen || wrapper->toplevel->parent != nullptr) return false;
        if (wrapper->state_machine.state() == WindowState::Minimized) return false;
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        if (std::string_view(app_id) == "tinexus-launcher" ||
            std::string_view(app_id) == "launcher" ||
            std::string_view(app_id) == tinexus::common::dbus::service::Launcher) {
            return false;
        }
        if (wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) return false;
        if (!wrapper->scene_tree->node.parent) return false;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (!wrapper->scene_tree->node.enabled && m_active_diffusions.find(anim_id) == m_active_diffusions.end()) {
            return false;
        }
        return true;
    }

[[nodiscard]] bool WlrootsBackend::is_xwayland_eligible_for_close_diffusion(const XwaylandWrapper* wrapper) const noexcept {
        if (!wrapper || m_shutting_down || m_is_locked || !wrapper->xsurface || !wrapper->scene_tree) {
            return false;
        }
        if (wrapper->is_fullscreen || wrapper->xsurface->parent != nullptr || wrapper->xsurface->override_redirect) {
            return false;
        }
        if (wrapper->state_machine.state() == WindowState::Minimized) return false;
        if (wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) return false;
        if (!wrapper->scene_tree->node.parent) return false;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (!wrapper->scene_tree->node.enabled && m_active_diffusions.find(anim_id) == m_active_diffusions.end()) {
            return false;
        }
        return true;
    }

bool WlrootsBackend::compute_toplevel_diffusion_geometry(
        ToplevelWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad,
        int32_t& out_geom_x,
        int32_t& out_geom_y) noexcept {
        out_ptr = nullptr;
        out_win_rect = {};
        out_pad = {};
        out_geom_x = 0;
        out_geom_y = 0;
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->scene_tree) return false;
        struct wlr_output* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out) out = get_output_for_toplevel(wrapper);
        if (!out) return false;
        const int32_t cw = wrapper->toplevel->base->current.geometry.width > 0
            ? wrapper->toplevel->base->current.geometry.width
            : wrapper->last_notified_w;
        const int32_t ch = wrapper->toplevel->base->current.geometry.height > 0
            ? wrapper->toplevel->base->current.geometry.height
            : wrapper->last_notified_h;
        if (wrapper->is_maximized) {
            const WorkArea wa = get_output_work_area(out);
            if (wa.width <= 0 || wa.height <= 0) return false;
            out_win_rect = {static_cast<double>(wa.x), static_cast<double>(wa.y),
                            static_cast<double>(wa.width), static_cast<double>(wa.height)};
            out_pad = {};
        } else {
            int32_t bw = cw > 0 ? cw : 0;
            int32_t bh = ch > 0 ? ch : 0;
            if (bw <= 0 || bh <= 0) {
                get_scene_tree_max_buffer_size(wrapper->scene_tree, bw, bh);
            }
            if (bw < 4 || bh < 4) return false;
            const int32_t total_w = bw + (wrapper->frame ? 2 : 0);
            const int32_t total_h = bh + (wrapper->frame ? 30 : 0);
            const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                     wrapper->frame->shadow_tree->node.enabled);
            out_pad = has_shadow
                ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowTop),
                               static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowBottom)}
                : DiffusionPadding{};
            if (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0) {
                out_geom_x = wrapper->toplevel->base->current.geometry.x;
                out_geom_y = wrapper->toplevel->base->current.geometry.y;
            }
            out_win_rect = {
                static_cast<double>(wrapper->scene_tree->node.x + out_geom_x),
                static_cast<double>(wrapper->scene_tree->node.y + out_geom_y),
                static_cast<double>(total_w),
                static_cast<double>(total_h)
            };
        }
        out_ptr = out;
        return true;
    }

bool WlrootsBackend::compute_xwayland_diffusion_geometry(
        XwaylandWrapper* wrapper,
        struct wlr_output*& out_ptr,
        DiffusionRect& out_win_rect,
        DiffusionPadding& out_pad) noexcept {
        out_ptr = nullptr;
        out_win_rect = {};
        out_pad = {};
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return false;
        struct wlr_output* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out) out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
        if (!out) return false;
        if (wrapper->is_maximized) {
            const WorkArea wa = get_output_work_area(out);
            if (wa.width <= 0 || wa.height <= 0) return false;
            out_win_rect = {static_cast<double>(wa.x), static_cast<double>(wa.y),
                            static_cast<double>(wa.width), static_cast<double>(wa.height)};
            out_pad = {};
        } else {
            int32_t bw = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : wrapper->last_notified_w;
            int32_t bh = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : wrapper->last_notified_h;
            if (bw <= 0 || bh <= 0) {
                get_scene_tree_max_buffer_size(wrapper->scene_tree, bw, bh);
            }
            if (bw < 4 || bh < 4) return false;
            const int32_t total_w = bw + (wrapper->frame ? 2 : 0);
            const int32_t total_h = bh + (wrapper->frame ? 30 : 0);
            const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                     wrapper->frame->shadow_tree->node.enabled);
            out_pad = has_shadow
                ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowTop),
                               static_cast<double>(DecorationAssetCache::kShadowSide),
                               static_cast<double>(DecorationAssetCache::kShadowBottom)}
                : DiffusionPadding{};
            out_win_rect = {
                static_cast<double>(wrapper->scene_tree->node.x),
                static_cast<double>(wrapper->scene_tree->node.y),
                static_cast<double>(total_w),
                static_cast<double>(total_h)
            };
        }
        out_ptr = out;
        return true;
    }

void WlrootsBackend::cache_pending_close_snapshot_for_toplevel(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || !is_toplevel_eligible_for_close_diffusion(wrapper)) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (m_active_diffusions.find(anim_id) != m_active_diffusions.end()) return;
        const int64_t now_ms = monotonic_ms();
        prune_stale_pending_close_snapshots(now_ms);
        discard_pending_close_snapshot(anim_id);

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        m_pending_close_snapshots[anim_id] = PendingCloseSnapshot{
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, now_ms
        };
    }

void WlrootsBackend::cache_pending_close_snapshot_for_xwayland(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || !is_xwayland_eligible_for_close_diffusion(wrapper)) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (m_active_diffusions.find(anim_id) != m_active_diffusions.end()) return;
        const int64_t now_ms = monotonic_ms();
        prune_stale_pending_close_snapshots(now_ms);
        discard_pending_close_snapshot(anim_id);

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        m_pending_close_snapshots[anim_id] = PendingCloseSnapshot{
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, now_ms
        };
    }

bool WlrootsBackend::start_diffusion_close_from_snapshot(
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
        double start_t) noexcept {
        if (!snapshot_buf || !parent_tree || m_shutting_down) {
            if (snapshot_buf) wlr_buffer_drop(snapshot_buf);
            return false;
        }
        const double clamped_start_t = std::clamp(start_t, 0.0, 1.0);
        if (clamped_start_t <= 0.02) {
            wlr_buffer_drop(snapshot_buf);
            return false;
        }

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        const uint64_t close_id = make_close_diffusion_anim_id();

        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=close_before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      close_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        // Keep detached close diffusion above all workspace and fullscreen windows,
        // while staying below m_scene_tree_top (TopBar and RestInTray in m_overlay_scene).
        struct wlr_scene_tree* close_parent = m_scene_tree_fullscreen
            ? m_scene_tree_fullscreen
            : (m_scene_tree_normal ? m_scene_tree_normal : parent_tree);
        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(close_parent);
        if (!diffusion_tree) {
            wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_raise_to_top(&diffusion_tree->node);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = close_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = logo_x;
        st->logo_y = logo_y;
        st->output_w = output_w;
        st->last_t = clamped_start_t;
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = nullptr; // Detached from closing window
        st->is_xwayland = is_xwayland;
        st->is_close = true;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        apply_diffusion_frame_to_nodes(*st, clamped_start_t, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started close diffusion mode={} reason={} win={} xw={} start_t={:.3f} active_warps={} logo=({:.1f},{:.1f}) win=({:.0f},{:.0f} {:.0f}x{:.0f}) out_w={:.0f}",
                      mode_str, reason_str, close_id, is_xwayland ? 1 : 0, clamped_start_t, active_warps,
                      logo_x, logo_y, win_rect.x, win_rect.y, win_rect.w, win_rect.h, output_w);
        }
        m_active_diffusions[close_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        const double base_duration_sec = use_fade
            ? kDiffusionFadeDurationSec
            : kDefaultDiffusionCloseDurationSec;
        const double duration_sec = base_duration_sec * clamped_start_t;
        AnimationManager::instance().start_animation({
            .window_id = close_id,
            .target_handle = nullptr,
            .type = WindowAnimationType::CloseDiffusion,
            .curve = use_fade ? AnimationCurve::EaseInCubic : AnimationCurve::Linear,
            .duration_sec = duration_sec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, close_id, clamped_start_t](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(close_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double progress = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = clamped_start_t * (1.0 - progress);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, close_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(close_id, false);
            },
            .on_cancel = [this, alive, close_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(close_id, false);
            }
        });
        return true;
    }

void WlrootsBackend::try_start_close_diffusion_for_toplevel(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->close_diffusion_triggered) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (!is_toplevel_eligible_for_close_diffusion(wrapper)) {
            discard_pending_close_snapshot(anim_id);
            return;
        }
        wrapper->close_diffusion_triggered = true;

        // 1. If closing mid-open-diffusion, seamlessly reverse from current t using the live snapshot.
        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && !git->second->is_close && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* parent_tree = gs.diffusion_tree ? gs.diffusion_tree->node.parent : wrapper->scene_tree->node.parent;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding pad = gs.pad;
            const double lx = gs.logo_x, ly = gs.logo_y, ow = gs.output_w, ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            discard_pending_close_snapshot(anim_id);
            (void)start_diffusion_close_from_snapshot(
                transferred_snap, parent_tree, wr, pad, lx, ly, ow, ss, pw, ph, false, st);
            return;
        }

        // 2. Reuse snapshot captured when close_toplevel_with_fade ran (if still fresh).
        if (auto pit = m_pending_close_snapshots.find(anim_id); pit != m_pending_close_snapshots.end()) {
            PendingCloseSnapshot ps = pit->second;
            m_pending_close_snapshots.erase(pit);
            if (monotonic_ms() - ps.captured_ms <= 5000 && ps.snapshot_buf) {
                (void)start_diffusion_close_from_snapshot(
                    ps.snapshot_buf, ps.parent_tree ? ps.parent_tree : wrapper->scene_tree->node.parent,
                    ps.win_rect, ps.pad, ps.logo_x, ps.logo_y, ps.output_w,
                    ps.snap_scale, ps.snap_px_w, ps.snap_px_h, false, 1.0);
                return;
            }
            if (ps.snapshot_buf) wlr_buffer_drop(ps.snapshot_buf);
        }

        // 3. Self-close (CSD button, Ctrl+Q, exit, kill): snapshot current scene tree now.
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, true);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        (void)start_diffusion_close_from_snapshot(
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, 1.0);
    }

void WlrootsBackend::try_start_close_diffusion_for_xwayland(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->close_diffusion_triggered) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (!is_xwayland_eligible_for_close_diffusion(wrapper)) {
            discard_pending_close_snapshot(anim_id);
            return;
        }
        wrapper->close_diffusion_triggered = true;

        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && !git->second->is_close && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* parent_tree = gs.diffusion_tree ? gs.diffusion_tree->node.parent : wrapper->scene_tree->node.parent;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding pad = gs.pad;
            const double lx = gs.logo_x, ly = gs.logo_y, ow = gs.output_w, ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            discard_pending_close_snapshot(anim_id);
            (void)start_diffusion_close_from_snapshot(
                transferred_snap, parent_tree, wr, pad, lx, ly, ow, ss, pw, ph, true, st);
            return;
        }

        if (auto pit = m_pending_close_snapshots.find(anim_id); pit != m_pending_close_snapshots.end()) {
            PendingCloseSnapshot ps = pit->second;
            m_pending_close_snapshots.erase(pit);
            if (monotonic_ms() - ps.captured_ms <= 5000 && ps.snapshot_buf) {
                (void)start_diffusion_close_from_snapshot(
                    ps.snapshot_buf, ps.parent_tree ? ps.parent_tree : wrapper->scene_tree->node.parent,
                    ps.win_rect, ps.pad, ps.logo_x, ps.logo_y, ps.output_w,
                    ps.snap_scale, ps.snap_px_w, ps.snap_px_h, true, 1.0);
                return;
            }
            if (ps.snapshot_buf) wlr_buffer_drop(ps.snapshot_buf);
        }

        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return;

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, true);
        if (!snap) return;

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom = get_output_geometry(out);
        (void)start_diffusion_close_from_snapshot(
            snap, wrapper->scene_tree->node.parent, win_rect, pad, logo_x, logo_y,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, 1.0);
    }

void WlrootsBackend::resolve_minimize_tray_anchor(
        const std::string& app_id,
        struct wlr_output* out,
        double& out_x,
        double& out_y,
        double& out_neck_half_w) const noexcept {
        const OutputGeometry out_geom = get_output_geometry(out);
        constexpr double kDefaultChipH = 37.44; // clamp(48 * 0.78, 34, 50)
        constexpr double kDefaultSlotW = kDefaultChipH + 4.0;
        constexpr double kDefaultGap = 8.0;
        constexpr double kBotMargin = 14.0;
        double chip_h = kDefaultChipH;
        double slot_w = kDefaultSlotW;

        auto ascii_lower = [](std::string s) {
            for (char& c : s) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            return s;
        };
        const std::string canon = get_canonical_app_id(app_id);
        const std::string want_lower = ascii_lower(canon.empty() ? app_id : canon);

        auto on_output = [&](const DockIconTarget& t) {
            if (t.w <= 0 || t.h <= 0) return false;
            const int32_t cx = t.x + t.w / 2;
            const int32_t cy = t.y + t.h / 2;
            return cx >= out_geom.global_x - 64 && cx <= out_geom.global_x + out_geom.width + 64 &&
                   cy >= out_geom.global_y && cy <= out_geom.global_y + out_geom.height + 64;
        };

        auto match_it = m_dock_icons.find(app_id);
        if (match_it == m_dock_icons.end() && !canon.empty()) {
            match_it = m_dock_icons.find(canon);
        }
        if (match_it == m_dock_icons.end() && !want_lower.empty()) {
            for (auto it = m_dock_icons.begin(); it != m_dock_icons.end(); ++it) {
                if (ascii_lower(get_canonical_app_id(it->first)) == want_lower ||
                    ascii_lower(it->first) == want_lower) {
                    match_it = it;
                    break;
                }
            }
        }

        if (match_it != m_dock_icons.end() && on_output(match_it->second)) {
            const auto& t = match_it->second;
            const double tray_h = static_cast<double>(t.h) + 14.0;
            out_x = static_cast<double>(t.x) + static_cast<double>(t.w) * 0.5;
            out_y = static_cast<double>(out_geom.global_y + out_geom.height) - kBotMargin - tray_h * 0.5;
            out_neck_half_w = std::clamp(static_cast<double>(t.w) * 0.35, 12.0, kDefaultDiffusionNeckHalfWidth);
            return;
        }

        // Fallback prediction for a newly minimized app not yet echoed back by tinexus-dock.
        std::unordered_set<int32_t> unique_xs;
        for (const auto& [k, t] : m_dock_icons) {
            (void)k;
            if (!on_output(t)) continue;
            unique_xs.insert(t.x + t.w / 2);
            chip_h = static_cast<double>(t.h);
            slot_w = static_cast<double>(t.w);
        }
        const size_t existing_count = unique_xs.size();
        const double tray_h = chip_h + 14.0;
        const double center_x = static_cast<double>(out_geom.global_x) + static_cast<double>(out_geom.width) * 0.5;
        if (existing_count == 0) {
            out_x = center_x;
        } else {
            const double new_row_w = static_cast<double>(existing_count + 1) * slot_w +
                                     static_cast<double>(existing_count) * kDefaultGap;
            out_x = center_x + new_row_w * 0.5 - slot_w * 0.5;
        }
        out_y = static_cast<double>(out_geom.global_y + out_geom.height) - kBotMargin - tray_h * 0.5;
        out_neck_half_w = std::clamp(slot_w * 0.35, 12.0, kDefaultDiffusionNeckHalfWidth);
    }

bool WlrootsBackend::start_diffusion_tray_from_snapshot(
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
        double start_t) noexcept {
        if (!snapshot_buf || !real_scene_tree || !real_scene_tree->node.parent || m_shutting_down) {
            if (snapshot_buf) wlr_buffer_drop(snapshot_buf);
            return false;
        }
        const double clamped_start_t = std::clamp(start_t, 0.0, 1.0);
        const double target_t = is_minimize ? 0.0 : 1.0;
        const double dist_t = std::abs(clamped_start_t - target_t);
        if (dist_t <= 0.02) {
            wlr_buffer_drop(snapshot_buf);
            return false;
        }

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);

        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase={}_before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      is_minimize ? "min" : "restore", anim_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        // Parent tray diffusion in screen-space m_scene_tree_fullscreen (below m_overlay_scene
        // TopBar/RestInTray) so it stays pinned above sliding workspaces and elevated windows.
        struct wlr_scene_tree* diffusion_parent = m_scene_tree_fullscreen
            ? m_scene_tree_fullscreen
            : (m_scene_tree_normal ? m_scene_tree_normal : real_scene_tree->node.parent);
        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(diffusion_parent);
        if (!diffusion_tree) {
            wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_raise_to_top(&diffusion_tree->node);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = anim_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = anchor_x;
        st->logo_y = anchor_y;
        st->neck_half_w = neck_half_w;
        st->output_w = output_w;
        st->last_t = clamped_start_t;
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = real_scene_tree;
        st->is_xwayland = is_xwayland;
        st->is_close = is_minimize;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        apply_diffusion_frame_to_nodes(*st, clamped_start_t, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started {} diffusion mode={} reason={} win={} xw={} start_t={:.3f} active_warps={} anchor=({:.1f},{:.1f}) neck={:.1f} win=({:.0f},{:.0f} {:.0f}x{:.0f}) out_w={:.0f}",
                      is_minimize ? "minimize" : "restore",
                      mode_str, reason_str, anim_id, is_xwayland ? 1 : 0, clamped_start_t, active_warps,
                      anchor_x, anchor_y, neck_half_w, win_rect.x, win_rect.y, win_rect.w, win_rect.h, output_w);
        }
        m_active_diffusions[anim_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        const double base_duration_sec = use_fade
            ? kDiffusionFadeDurationSec
            : kDefaultDiffusionDurationSec;
        const double duration_sec = base_duration_sec * dist_t;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = nullptr,
            .type = is_minimize ? WindowAnimationType::MinimizeDiffusion : WindowAnimationType::RestoreDiffusion,
            .curve = use_fade ? (is_minimize ? AnimationCurve::EaseInCubic : AnimationCurve::EaseOutCubic) : AnimationCurve::Linear,
            .duration_sec = duration_sec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, anim_id, clamped_start_t, target_t](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(anim_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double progress = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = diffusion_lerp(clamped_start_t, target_t, progress);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, anim_id, is_minimize](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, !is_minimize);
            },
            .on_cancel = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, false);
            }
        });
        return true;
    }

bool WlrootsBackend::try_start_tray_diffusion_for_toplevel(ToplevelWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept {
        if (!wrapper || !wrapper->scene_tree || !wrapper->toplevel || m_shutting_down || m_is_locked) return false;
        const std::string_view raw_app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        if (wrapper->is_fullscreen || wrapper->is_closing ||
            raw_app_id == "tinexus-launcher" ||
            raw_app_id == "launcher" ||
            raw_app_id == tinexus::common::dbus::service::Launcher) {
            return false;
        }
        if (is_minimize && wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
            return false;
        }

        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        int32_t geom_x = 0, geom_y = 0;
        if (!compute_toplevel_diffusion_geometry(wrapper, out, win_rect, pad, geom_x, geom_y)) return false;
        win_rect.x = static_cast<double>(target_x);
        win_rect.y = static_cast<double>(target_y);

        double anchor_x = 0.0, anchor_y = 0.0, neck_hw = kDefaultDiffusionNeckHalfWidth;
        resolve_minimize_tray_anchor(app_id, out, anchor_x, anchor_y, neck_hw);
        const OutputGeometry out_geom = get_output_geometry(out);

        // If already in an opposite diffusion animation, seamlessly reverse using its live snapshot.
        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* real_tree = gs.real_scene_tree ? gs.real_scene_tree : wrapper->scene_tree;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding p = gs.pad;
            const double ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            if (!is_minimize) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            }
            return start_diffusion_tray_from_snapshot(
                anim_id, transferred_snap, real_tree, wr, p, anchor_x, anchor_y, neck_hw,
                static_cast<double>(out_geom.width), ss, pw, ph, false, is_minimize, st);
        }

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, false, !is_minimize);
        if (!snap) return false;

        if (!is_minimize) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
            wrapper->opacity = 1.0;
        }
        return start_diffusion_tray_from_snapshot(
            anim_id, snap, wrapper->scene_tree, win_rect, pad, anchor_x, anchor_y, neck_hw,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, false, is_minimize,
            is_minimize ? 1.0 : 0.0);
    }

bool WlrootsBackend::try_start_tray_diffusion_for_xwayland(XwaylandWrapper* wrapper, const std::string& app_id,
                                           bool is_minimize, int32_t target_x, int32_t target_y) noexcept {
        if (!wrapper || !wrapper->scene_tree || !wrapper->xsurface || m_shutting_down || m_is_locked) return false;
        if (wrapper->is_fullscreen || wrapper->is_closing || wrapper->xsurface->override_redirect) return false;
        if (is_minimize && wrapper->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
            return false;
        }

        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        struct wlr_output* out = nullptr;
        DiffusionRect win_rect{};
        DiffusionPadding pad{};
        if (!compute_xwayland_diffusion_geometry(wrapper, out, win_rect, pad)) return false;
        win_rect.x = static_cast<double>(target_x);
        win_rect.y = static_cast<double>(target_y);

        double anchor_x = 0.0, anchor_y = 0.0, neck_hw = kDefaultDiffusionNeckHalfWidth;
        resolve_minimize_tray_anchor(app_id, out, anchor_x, anchor_y, neck_hw);
        const OutputGeometry out_geom = get_output_geometry(out);

        if (auto git = m_active_diffusions.find(anim_id);
            git != m_active_diffusions.end() && git->second && git->second->snapshot_buf) {
            auto& gs = *git->second;
            struct wlr_buffer* transferred_snap = std::exchange(gs.snapshot_buf, nullptr);
            struct wlr_scene_tree* real_tree = gs.real_scene_tree ? gs.real_scene_tree : wrapper->scene_tree;
            const DiffusionRect wr = gs.win_rect;
            const DiffusionPadding p = gs.pad;
            const double ss = gs.snap_scale;
            const int32_t pw = gs.snap_px_w, ph = gs.snap_px_h;
            const double st = gs.last_t;
            cleanup_diffusion_state(anim_id, false);
            AnimationManager::instance().cancel_animation(anim_id);
            if (!is_minimize) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            }
            return start_diffusion_tray_from_snapshot(
                anim_id, transferred_snap, real_tree, wr, p, anchor_x, anchor_y, neck_hw,
                static_cast<double>(out_geom.width), ss, pw, ph, true, is_minimize, st);
        }

        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        double snap_scale = 1.0;
        int32_t px_w = 0, px_h = 0;
        struct wlr_buffer* snap = capture_window_diffusion_snapshot(
            wrapper->scene_tree, win_rect, pad, 0, 0,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, wrapper->is_maximized, snap_scale, px_w, px_h, false, !is_minimize);
        if (!snap) return false;

        if (!is_minimize) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
            wrapper->opacity = 1.0;
        }
        return start_diffusion_tray_from_snapshot(
            anim_id, snap, wrapper->scene_tree, win_rect, pad, anchor_x, anchor_y, neck_hw,
            static_cast<double>(out_geom.width), snap_scale, px_w, px_h, true, is_minimize,
            is_minimize ? 1.0 : 0.0);
    }

bool WlrootsBackend::init_gl_warp_resources(DiffusionAnimState& st) noexcept {
        if (!m_wlr_renderer || !m_wlr_allocator || !wlr_renderer_is_gles2(m_wlr_renderer)) {
            return false;
        }
        if (!m_diffusion_gl_warp.init(m_wlr_renderer)) {
            return false;
        }
        const DiffusionRect canvas = compute_diffusion_canvas_bounds(
            st.win_rect, st.pad, st.logo_x, st.logo_y, st.neck_half_w);
        double warp_scale = std::max(1.0, st.snap_scale);
        constexpr double kMaxWarpDim = 4096.0;
        if (canvas.w * warp_scale > kMaxWarpDim) warp_scale = kMaxWarpDim / canvas.w;
        if (canvas.h * warp_scale > kMaxWarpDim) warp_scale = kMaxWarpDim / canvas.h;
        const int32_t wpx = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(canvas.w * warp_scale)));
        const int32_t hpx = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(canvas.h * warp_scale)));

        const struct wlr_drm_format_set* rfmts = wlr_renderer_get_texture_formats(
            m_wlr_renderer, m_wlr_renderer->render_buffer_caps);
        if (!rfmts) return false;
        const struct wlr_drm_format* fmt = nullptr;
        for (uint32_t candidate : {DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888}) {
            fmt = wlr_drm_format_set_get(rfmts, candidate);
            if (fmt) break;
        }
        if (!fmt) return false;

        struct wlr_texture* snap_tex = wlr_texture_from_buffer(m_wlr_renderer, st.snapshot_buf);
        if (!snap_tex || !wlr_texture_is_gles2(snap_tex)) {
            if (snap_tex) wlr_texture_destroy(snap_tex);
            return false;
        }
        st.snapshot_tex = snap_tex;

        for (auto*& wb : st.warp_buffers) {
            wb = wlr_allocator_create_buffer(m_wlr_allocator, wpx, hpx, fmt);
            if (!wb) {
                release_gl_warp_resources(st);
                return false;
            }
        }
        st.warp_scene_buf = wlr_scene_buffer_create(st.diffusion_tree, nullptr);
        if (!st.warp_scene_buf) {
            release_gl_warp_resources(st);
            return false;
        }
        wlr_scene_node_set_enabled(&st.warp_scene_buf->node, false);
        st.canvas_rect = canvas;
        st.warp_px_w = wpx;
        st.warp_px_h = hpx;
        st.use_gl_warp = true;
        return true;
    }

bool WlrootsBackend::start_diffusion_open_animation(
        uint64_t anim_id,
        struct wlr_scene_tree* real_scene_tree,
        struct wlr_output* out,
        const DiffusionRect& win_rect,
        const DiffusionPadding& pad,
        int32_t geom_x,
        int32_t geom_y,
        bool is_xwayland,
        bool fill_if_smaller) noexcept {
        if (!real_scene_tree || !out || !real_scene_tree->node.parent) return false;
        cleanup_diffusion_state(anim_id, true);

        const size_t strip_count = parse_diffusion_strip_count(std::getenv("TINEXUS_DIFFUSION_STRIPS"));
        const char* log_env = std::getenv("TINEXUS_DIFFUSION_LOG");
        const bool log_ticks = (log_env && std::strcmp(log_env, "1") == 0);
        if (log_ticks && m_scene) {
            size_t nodes = 0, bufs = 0;
            count_scene_nodes_and_buffers(&m_scene->tree, nodes, bufs);
            log::info("[DiffusionStats] phase=before win={} xw={} scene_nodes={} scene_buffers={} active_diffusions={} active_anims={}",
                      anim_id, is_xwayland ? 1 : 0, nodes, bufs,
                      m_active_diffusions.size(), AnimationManager::instance().active_animation_count());
        }

        double snap_scale = 1.0;
        int32_t px_w = 0;
        int32_t px_h = 0;
        struct wlr_buffer* snapshot_buf = capture_window_diffusion_snapshot(
            real_scene_tree, win_rect, pad, geom_x, geom_y,
            out->scale > 0.0f ? static_cast<double>(out->scale) : 1.0,
            log_ticks, fill_if_smaller, snap_scale, px_w, px_h);
        if (!snapshot_buf) return false;

        struct wlr_scene_tree* diffusion_tree = wlr_scene_tree_create(real_scene_tree->node.parent);
        if (!diffusion_tree) {
            wlr_buffer_drop(snapshot_buf);
            return false;
        }
        wlr_scene_node_place_above(&diffusion_tree->node, &real_scene_tree->node);

        const auto [logo_x, logo_y] = compute_output_logo_anchor(out);
        const OutputGeometry out_geom_for_diffusion = get_output_geometry(out);

        auto st = std::make_unique<DiffusionAnimState>();
        st->window_id = anim_id;
        st->diffusion_tree = diffusion_tree;
        st->snapshot_buf = snapshot_buf;
        st->win_rect = win_rect;
        st->pad = pad;
        st->logo_x = logo_x;
        st->logo_y = logo_y;
        st->output_w = static_cast<double>(out_geom_for_diffusion.width);
        st->snap_scale = snap_scale;
        st->snap_px_w = px_w;
        st->snap_px_h = px_h;
        st->strip_count = strip_count;
        st->real_scene_tree = real_scene_tree;
        st->is_xwayland = is_xwayland;
        st->log_ticks = log_ticks;

        const size_t active_warps = active_warp_diffusion_count();
        const DiffusionPlayMode play_mode = select_diffusion_play_mode(m_reduced_motion, active_warps);
        const bool use_fade = (play_mode == DiffusionPlayMode::Fade);
        const bool force_strips = (std::getenv("TINEXUS_DIFFUSION_FORCE_STRIPS") != nullptr);
        if (use_fade) {
            if (!init_fade_node(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        } else if (force_strips || !init_gl_warp_resources(*st)) {
            if (!init_strip_fallback_nodes(*st)) {
                wlr_scene_node_destroy(&diffusion_tree->node);
                wlr_buffer_drop(snapshot_buf);
                return false;
            }
        }

        // Hide real window without mutating its position, scale, or opacity.
        wlr_scene_node_set_enabled(&real_scene_tree->node, false);
        apply_diffusion_frame_to_nodes(*st, 0.0, 0.0);
        if (log_ticks) {
            const char* mode_str = st->is_fade ? "fade" : (st->use_gl_warp ? "gl_warp" : "strips");
            const char* reason_str = st->is_fade ? (m_reduced_motion ? "reduced_motion" : "cap") : "ok";
            log::info("[Diffusion] Started open diffusion mode={} reason={} win={} xw={} active_warps={} logo=({:.1f},{:.1f}) win=({:.0f},{:.0f} {:.0f}x{:.0f}) pad=({:.0f},{:.0f},{:.0f},{:.0f})",
                      mode_str, reason_str, anim_id, is_xwayland ? 1 : 0, active_warps, logo_x, logo_y,
                      win_rect.x, win_rect.y, win_rect.w, win_rect.h,
                      pad.left, pad.top, pad.right, pad.bottom);
        }
        m_active_diffusions[anim_id] = std::move(st);

        const std::weak_ptr<bool> alive = m_alive_token;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = nullptr,
            .type = WindowAnimationType::OpenDiffusion,
            .curve = AnimationCurve::EaseOutCubic,
            .duration_sec = use_fade ? kDiffusionFadeDurationSec : kDefaultDiffusionOpenDurationSec,
            .use_spring = false,
            .use_monotonic_clock = true,
            .on_step = [this, alive, anim_id](const WindowAnimation& a) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                auto it = m_active_diffusions.find(anim_id);
                if (it == m_active_diffusions.end() || !it->second) return;
                const double raw_p = a.duration_sec > 0.0
                    ? std::clamp(a.elapsed_sec / a.duration_sec, 0.0, 1.0)
                    : 1.0;
                const double t = AnimationManager::interpolate(raw_p, a.curve);
                apply_diffusion_frame_to_nodes(*it->second, t, a.elapsed_sec * 1000.0);
            },
            .on_complete = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, true);
            },
            .on_cancel = [this, alive, anim_id](const WindowAnimation&) {
                auto tok = alive.lock();
                if (!tok || !*tok) return;
                cleanup_diffusion_state(anim_id, true);
            }
        });
        return true;
    }


bool WlrootsBackend::is_builtin_connector(const struct wlr_output* o) noexcept {
        if (!o || !o->name) return false;
        return std::strncmp(o->name, "eDP", 3) == 0 ||
               std::strncmp(o->name, "LVDS", 4) == 0 ||
               std::strncmp(o->name, "DSI", 3) == 0;
    }

bool WlrootsBackend::is_output_enabled_by_projection(const struct wlr_output* o) const noexcept {
        using tinexus::ipcd::protocol::DisplayProjectionMode;
        if (!o) return false;
        if (m_outputs.size() <= 1) return true;
        if (m_projection_mode == static_cast<uint8_t>(DisplayProjectionMode::Single)) {
            if (!m_projection_external.empty() && o->name) {
                // Only disable other outputs if the chosen single target is actually connected.
                bool target_connected = false;
                for (const auto& op : m_outputs) {
                    if (op && op->get_wlr_output() && op->get_wlr_output()->name &&
                        m_projection_external == op->get_wlr_output()->name) {
                        target_connected = true;
                        break;
                    }
                }
                if (target_connected) {
                    return m_projection_external == o->name;
                }
            }
            // Fallback: keep primary or built-in/first connected output enabled so all screens never go off.
            if (is_builtin_connector(o)) return true;
            bool any_builtin = false;
            for (const auto& op : m_outputs) {
                if (op && is_builtin_connector(op->get_wlr_output())) { any_builtin = true; break; }
            }
            if (!any_builtin && !m_outputs.empty() && m_outputs.front()) {
                return m_outputs.front()->get_wlr_output() == o;
            }
            return false;
        }
        return true;
    }

void WlrootsBackend::layout_attach_output_at(struct wlr_output* o, int32_t x, int32_t y) {
        if (!o || !m_output_layout) return;
        const bool already_in = (wlr_output_layout_get(m_output_layout, o) != nullptr);
        struct wlr_output_layout_output* lo = wlr_output_layout_add(m_output_layout, o, x, y);
        if (lo && !already_in) {
            if (m_scene && m_scene_output_layout) {
                struct wlr_scene_output* so = wlr_scene_get_scene_output(m_scene, o);
                if (!so) so = wlr_scene_output_create(m_scene, o);
                if (so) wlr_scene_output_layout_add_output(m_scene_output_layout, lo, so);
            }
            if (m_overlay_scene && m_overlay_scene_layout) {
                struct wlr_scene_output* ov_so = wlr_scene_get_scene_output(m_overlay_scene, o);
                if (!ov_so) ov_so = wlr_scene_output_create(m_overlay_scene, o);
                if (ov_so) wlr_scene_output_layout_add_output(m_overlay_scene_layout, lo, ov_so);
            }
        }
    }

void WlrootsBackend::wake_outputs_from_sleep_or_dpms(const char* reason) noexcept {
        clock_gettime(CLOCK_MONOTONIC, &m_last_input_time);
        m_dpms_blanked = false;
        m_sleep_triggered = false;

        if (m_wlr_session && !m_wlr_session->active) {
            m_pending_wake_restore = true;
            log::info("[Power] {} — session not active yet; deferring DRM output restore until seat reactivates",
                      reason ? reason : "Resume");
            return;
        }

        m_pending_wake_restore = false;
        log::info("[Power] {} — restoring {} output(s), resetting idle timers, scheduling redraws",
                  reason ? reason : "Resume", m_outputs.size());
        for (auto& out : m_outputs) {
            if (out && is_output_enabled_by_projection(out->get_wlr_output())) {
                out->enable();
                out->invalidate_backdrop_cache();
                if (struct wlr_output* wlr_out = out->get_wlr_output()) {
                    if (m_scene) {
                        if (auto* so = wlr_scene_get_scene_output(m_scene, wlr_out)) {
                            wlr_damage_ring_add_whole(&so->damage_ring);
                        }
                    }
                    wlr_output_schedule_frame(wlr_out);
                }
            }
        }
        if (m_cursor) {
            m_applied_cursor_name.clear();
            m_applied_cursor_size_idx = 999;
            set_cursor_shape_xcursor(m_current_cursor_name.c_str());
        }
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        if (m_is_locked && m_lock_surface) {
            FocusManager::instance().set_keyboard_focus(m_lock_surface);
        }
    }

int WlrootsBackend::handle_sys_bus_fd(int /*fd*/, uint32_t /*mask*/, void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || !self->m_sys_bus) return 0;
        while (sd_bus_process(self->m_sys_bus, nullptr) > 0) {}
        return 0;
    }

int WlrootsBackend::handle_prepare_for_sleep(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/) {
        auto* self = static_cast<WlrootsBackend*>(userdata);
        if (!self || !m) return 0;
        int active = 0;
        if (sd_bus_message_read(m, "b", &active) < 0) return 0;
        if (active) {
            log::info("[Power] logind PrepareForSleep(true) — preparing session for sleep");
            self->trigger_session_lock_if_enabled();
            // Ensure DPMS blank state won't trap displays off across suspend if suspend proceeds
            self->m_dpms_blanked = false;
            self->m_sleep_triggered = true;
            self->m_pending_wake_restore = true;
        } else {
            self->wake_outputs_from_sleep_or_dpms("logind PrepareForSleep(false) resume");
        }
        return 0;
    }

void WlrootsBackend::handle_session_active(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_active_listener);
        if (!self || !self->m_wlr_session) return;

        if (self->m_wlr_session->active) {
            self->wake_outputs_from_sleep_or_dpms("DRM/Seat session reactivated via logind");
            self->sync_all_keyboards_lock_state(nullptr);
            self->broadcast_lock_key_state();
        } else {
            self->m_pending_wake_restore = true;
            log::info("[Session] DRM/Seat session paused via logind — suspending output commits until VT reactivates.");
        }
    }

struct wlr_output* WlrootsBackend::get_primary_output() const {
        if (!m_primary_connector.empty()) {
            for (const auto& o : m_outputs) {
                if (o && o->get_wlr_output() && o->get_wlr_output()->enabled &&
                    o->get_wlr_output()->name && m_primary_connector == o->get_wlr_output()->name) {
                    return o->get_wlr_output();
                }
            }
        }
        for (const auto& o : m_outputs) {
            if (o && o->get_wlr_output() && o->get_wlr_output()->enabled &&
                is_builtin_connector(o->get_wlr_output())) {
                return o->get_wlr_output();
            }
        }
        for (const auto& o : m_outputs) {
            if (o && o->get_wlr_output() && o->get_wlr_output()->enabled) {
                return o->get_wlr_output();
            }
        }
        for (const auto& o : m_outputs) {
            if (o && o->get_wlr_output() && is_builtin_connector(o->get_wlr_output())) {
                return o->get_wlr_output();
            }
        }
        return !m_outputs.empty() && m_outputs.front() ? m_outputs.front()->get_wlr_output() : nullptr;
    }

struct wlr_output* WlrootsBackend::get_preferred_spawn_output() const {
        if (m_output_layout && m_cursor) {
            if (struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y)) {
                return out;
            }
        }
        if (m_active_toplevel) {
            if (struct wlr_output* out = get_output_for_toplevel(m_active_toplevel)) {
                return out;
            }
        }
        return get_primary_output();
    }

void WlrootsBackend::update_background_fill() {
        if (!m_scene_tree_background || !m_output_layout) return;
        if (m_bg_rect) {
            wlr_scene_node_destroy(&m_bg_rect->node);
            m_bg_rect = nullptr;
        }
        struct wlr_box layout_box{};
        wlr_output_layout_get_box(m_output_layout, nullptr, &layout_box);
        if (layout_box.width <= 0 || layout_box.height <= 0) {
            return;
        }
        float color[4] = {0.098f, 0.094f, 0.086f, 1.0f}; // #191816 Tinexus Dusk
        if (!m_dark_mode) {
            color[0] = 0.957f; color[1] = 0.953f; color[2] = 0.937f; // #F4F3EF Tinexus Daylight
        }
        m_bg_rect = wlr_scene_rect_create(m_scene_tree_background, layout_box.width, layout_box.height, color);
        if (m_bg_rect) {
            wlr_scene_node_set_position(&m_bg_rect->node, layout_box.x, layout_box.y);
            wlr_scene_node_lower_to_bottom(&m_bg_rect->node);
        }
        log::info("[Backend] Output layout canvas synchronized: {}x{} at ({}, {})",
                  layout_box.width, layout_box.height, layout_box.x, layout_box.y);
        ensure_splash_curtains();
        update_lock_cover_geometry();
    }

void WlrootsBackend::schedule_all_outputs_frame() noexcept {
        for (auto& out : m_outputs) {
            if (out && out->get_wlr_output()) {
                wlr_output_schedule_frame(out->get_wlr_output());
            }
        }
    }

void WlrootsBackend::reload_runtime_settings() noexcept {
        try {
            std::vector<std::filesystem::path> candidates;
            if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
                candidates.emplace_back(std::filesystem::path(xdg) / "tinexus" / "settings.toml");
            }
            if (const char* home = std::getenv("HOME"); home && *home) {
                candidates.emplace_back(std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml");
            }
            candidates.emplace_back("/etc/tinexus/settings.toml");

            for (const auto& p : candidates) {
                std::error_code ec;
                if (!std::filesystem::exists(p, ec)) continue;
                std::ifstream in(p);
                if (!in.is_open()) continue;
                std::string raw_text;
                std::string line;
                while (std::getline(in, line)) {
                    raw_text += line;
                    raw_text.push_back('\n');
                    auto eq = line.find('=');
                    if (eq == std::string::npos) continue;
                    auto trim = [](std::string s) {
                        const size_t a = s.find_first_not_of(" \t\r\n\"");
                        if (a == std::string::npos) return std::string{};
                        const size_t b = s.find_last_not_of(" \t\r\n\"");
                        return s.substr(a, b - a + 1);
                    };
                    const std::string k = trim(line.substr(0, eq));
                    const std::string v = trim(line.substr(eq + 1));
                    if (k == "screen_timeout_min") {
                        try {
                            m_screen_timeout_min = std::clamp(std::stoi(v), 1, 180);
                        } catch (const std::exception& e) {
                            log::warn("[Power] Invalid screen_timeout_min '{}': {}", v, e.what());
                        } catch (...) {
                            log::warn("[Power] Invalid screen_timeout_min '{}': unknown exception", v);
                        }
                    } else if (k == "sleep_after_min") {
                        try {
                            m_sleep_after_min = std::clamp(std::stoi(v), 5, 360);
                        } catch (const std::exception& e) {
                            log::warn("[Power] Invalid sleep_after_min '{}': {}", v, e.what());
                        } catch (...) {
                            log::warn("[Power] Invalid sleep_after_min '{}': unknown exception", v);
                        }
                    } else if (k == "power_profile_idx") {
                        try {
                            m_power_profile_idx = std::clamp(std::stoi(v), 0, 2);
                        } catch (const std::exception& e) {
                            log::warn("[Power] Invalid power_profile_idx '{}': {}", v, e.what());
                        } catch (...) {
                            log::warn("[Power] Invalid power_profile_idx '{}': unknown exception", v);
                        }
                    } else if (k == "lock_on_sleep") {
                        m_lock_on_sleep = (v == "true" || v == "1");
                    } else if (k == "num_lock_startup") {
                        m_num_lock_policy = tinexus::common::lockkeys::parse_num_lock_startup_policy(v);
                    }
                }
                const bool new_reduced = parse_reduced_motion_setting(raw_text, false);
                if (new_reduced != m_reduced_motion) {
                    m_reduced_motion = new_reduced;
                    log::info("[Diffusion] reduced_motion updated live to {}", m_reduced_motion ? "true" : "false");
                }
                std::error_code ec2;
                auto mt = std::filesystem::last_write_time(p, ec2);
                if (!ec2) {
                    m_last_settings_mtime = mt;
                    m_has_settings_mtime = true;
                }
                break;
            }
            log::info("[Power] Loaded idle policy: screen_off={}m (on battery), sleep={}m, power_profile_idx={}, lock_on_sleep={}",
                      m_screen_timeout_min, m_sleep_after_min, m_power_profile_idx, m_lock_on_sleep);

            for (const auto& pw : m_pointers) {
                if (pw && pw->device) {
                    configure_pointer_device(pw->device);
                }
            }

            const auto app_st = tinexus::common::load_appearance_settings();
            if (m_dark_mode != app_st.dark_mode) {
                m_dark_mode = app_st.dark_mode;
                log::info("[Theme] Compositor switched to {} ({})",
                          m_dark_mode ? "Tinexus Dusk (Dark)" : "Tinexus Daylight (Light)",
                          app_st.accent_name);
            }
            BlurManager::instance().apply_appearance_mode(m_dark_mode);
            BlurManager::instance().invalidate_all();
            TinexusDecorationManager::instance().set_theme(DecorationTheme::preset_for_mode(m_dark_mode));
            update_background_fill();
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
        } catch (const std::exception& e) {
            log::warn("[Power] Failed to reload runtime settings: {}", e.what());
        } catch (...) {
            log::warn("[Power] Failed to reload runtime settings: unknown exception");
        }
    }

bool WlrootsBackend::is_system_on_battery() noexcept {
        try {
            std::error_code ec;
            if (!std::filesystem::exists("/sys/class/power_supply", ec)) return false;
            bool saw_battery = false;
            bool discharging = false;
            for (const auto& e : std::filesystem::directory_iterator("/sys/class/power_supply", ec)) {
                std::ifstream tf(e.path() / "type");
                std::string t;
                if (!(tf >> t)) continue;
                if (t == "Mains" || t == "USB" || t == "USB_PD") {
                    std::ifstream onf(e.path() / "online");
                    int online = 0;
                    if ((onf >> online) && online == 1) {
                        return false; // AC online
                    }
                } else if (t == "Battery") {
                    saw_battery = true;
                    std::ifstream stf(e.path() / "status");
                    std::string st;
                    if (std::getline(stf, st) && st.find("Discharging") != std::string::npos) {
                        discharging = true;
                    }
                }
            }
            return saw_battery && discharging;
        } catch (const std::exception& e) {
            log::warn("[Power] Failed to probe battery state: {}", e.what());
            return false;
        } catch (...) {
            log::warn("[Power] Failed to probe battery state: unknown exception");
            return false;
        }
    }

void WlrootsBackend::trigger_session_lock_if_enabled() noexcept {
        if (!m_lock_on_sleep || m_greeter_mode || is_locked()) return;
        log::info("[Power] Locking session before blank/sleep");
        request_lock();
    }

bool WlrootsBackend::request_logind_suspend() noexcept {
        sd_bus* bus = nullptr;
        int r = sd_bus_open_system(&bus);
        if (r < 0 || !bus) {
            return false;
        }
        sd_bus_error err = SD_BUS_ERROR_NULL;
        sd_bus_message* reply = nullptr;
        r = sd_bus_call_method(
            bus,
            "org.freedesktop.login1",
            "/org/freedesktop/login1",
            "org.freedesktop.login1.Manager",
            "Suspend",
            &err,
            &reply,
            "b",
            0);
        const bool ok = (r >= 0);
        if (!ok) {
            log::warn("[Power] logind Suspend failed: {}", err.message ? err.message : std::strerror(-r));
        }
        sd_bus_error_free(&err);
        if (reply) sd_bus_message_unref(reply);
        sd_bus_unref(bus);
        return ok;
    }

void WlrootsBackend::note_user_activity() noexcept {
        clock_gettime(CLOCK_MONOTONIC, &m_last_input_time);
        m_sleep_triggered = false;
        if (m_dpms_blanked) {
            wake_outputs_from_sleep_or_dpms("User input waking from DPMS blanking");
        }
    }

int WlrootsBackend::handle_idle_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;

        ++self->m_idle_tick_counter;
        {
            std::filesystem::path cfg_p;
            if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
                cfg_p = std::filesystem::path(xdg) / "tinexus" / "settings.toml";
            } else if (const char* home = std::getenv("HOME"); home && *home) {
                cfg_p = std::filesystem::path(home) / ".config" / "tinexus" / "settings.toml";
            }
            std::error_code ec;
            if (!cfg_p.empty() && std::filesystem::exists(cfg_p, ec)) {
                auto mt = std::filesystem::last_write_time(cfg_p, ec);
                if (!ec && (!self->m_has_settings_mtime || mt != self->m_last_settings_mtime)) {
                    self->reload_runtime_settings();
                }
            }
        }

        struct timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        const double idle_sec = static_cast<double>(now.tv_sec - self->m_last_input_time.tv_sec) +
                                static_cast<double>(now.tv_nsec - self->m_last_input_time.tv_nsec) / 1e9;

        const int32_t eff_screen_min = (self->m_power_profile_idx == 0)
            ? std::min<int32_t>(std::max<int32_t>(1, self->m_screen_timeout_min), 2)
            : std::max<int32_t>(1, self->m_screen_timeout_min);
        const double screen_off_sec = static_cast<double>(eff_screen_min) * 60.0;
        const double sleep_sec = static_cast<double>(std::max(5, self->m_sleep_after_min)) * 60.0;

        if (!self->m_dpms_blanked && idle_sec >= screen_off_sec && is_system_on_battery()) {
            log::info("[Power] Idle {}s >= {}s on battery — blanking outputs (DPMS off)",
                      static_cast<int>(idle_sec), static_cast<int>(screen_off_sec));
            self->m_dpms_blanked = true;
            for (auto& out : self->m_outputs) {
                if (out) out->disable();
            }
            self->trigger_session_lock_if_enabled();
        }

        if (!self->m_sleep_triggered && idle_sec >= sleep_sec) {
            log::info("[Power] Idle {}s >= {}s — requesting logind Suspend",
                      static_cast<int>(idle_sec), static_cast<int>(sleep_sec));
            self->m_sleep_triggered = true;
            self->trigger_session_lock_if_enabled();
            request_logind_suspend();
        }

        if (self->m_idle_timer) {
            wl_event_source_timer_update(self->m_idle_timer, 1000);
        }
        return 0;
    }

void WlrootsBackend::setup_switch(struct wlr_input_device* device) {
        if (!device) return;
        struct wlr_switch* sw = wlr_switch_from_input_device(device);
        if (!sw) return;

        auto wrapper = std::make_unique<SwitchWrapper>();
        wrapper->sw = sw;
        wrapper->backend = this;

        wrapper->toggle.notify = [](struct wl_listener* listener, void* data) {
            SwitchWrapper* w = wl_container_of(listener, w, toggle);
            auto* ev = static_cast<struct wlr_switch_toggle_event*>(data);
            if (!w || !w->backend || !ev) return;
            if (ev->switch_type == WLR_SWITCH_TYPE_LID) {
                if (ev->switch_state == WLR_SWITCH_STATE_ON) {
                    bool has_external = false;
                    for (const auto& o : w->backend->m_outputs) {
                        if (!o || !o->get_wlr_output() || !o->get_wlr_output()->name) continue;
                        std::string name = o->get_wlr_output()->name;
                        if (name.rfind("eDP", 0) != 0 && name.rfind("LVDS", 0) != 0 && name.rfind("DSI", 0) != 0) {
                            has_external = true;
                            break;
                        }
                    }
                    if (has_external) {
                        log::info("[Power] Lid closed with external monitor attached — disabling internal panel");
                        for (auto& o : w->backend->m_outputs) {
                            if (o && o->get_wlr_output() && o->get_wlr_output()->name) {
                                std::string name = o->get_wlr_output()->name;
                                if (name.rfind("eDP", 0) == 0 || name.rfind("LVDS", 0) == 0 || name.rfind("DSI", 0) == 0) {
                                    o->disable();
                                }
                            }
                        }
                    } else {
                        log::info("[Power] Laptop lid closed — locking and suspending via logind");
                        w->backend->trigger_session_lock_if_enabled();
                        request_logind_suspend();
                    }
                } else if (ev->switch_state == WLR_SWITCH_STATE_OFF) {
                    log::info("[Power] Laptop lid opened — waking outputs");
                    for (auto& o : w->backend->m_outputs) {
                        if (o) {
                            o->enable();
                            o->invalidate_backdrop_cache();
                        }
                    }
                    w->backend->note_user_activity();
                }
            }
        };
        wl_signal_add(&sw->events.toggle, &wrapper->toggle);

        wrapper->destroy.notify = [](struct wl_listener* listener, void* /*data*/) {
            SwitchWrapper* w = wl_container_of(listener, w, destroy);
            if (!w || !w->backend) return;
            if (w->toggle.link.next) { wl_list_remove(&w->toggle.link); w->toggle.link.next = nullptr; }
            if (w->destroy.link.next) { wl_list_remove(&w->destroy.link); w->destroy.link.next = nullptr; }
            auto& vec = w->backend->m_switches;
            vec.erase(std::remove_if(vec.begin(), vec.end(), [w](const auto& p) { return p.get() == w; }), vec.end());
        };
        wl_signal_add(&device->events.destroy, &wrapper->destroy);

        m_switches.push_back(std::move(wrapper));
    }

void WlrootsBackend::update_workspace_viewport() {
        int32_t vp_width = 0;
        if (struct wlr_output* primary = get_primary_output()) {
            OutputGeometry g = get_output_geometry(primary);
            if (g.logical_width > 0) vp_width = g.logical_width;
        }
        if (vp_width <= 0 && m_output_layout) {
            struct wlr_box layout_box{};
            wlr_output_layout_get_box(m_output_layout, nullptr, &layout_box);
            vp_width = layout_box.width;
        }
        if (vp_width > 0) {
            WorkspaceManager::instance().set_viewport_width(static_cast<uint32_t>(vp_width));
        }
        int32_t max_refresh_mhz = 0;
        for (const auto& o : m_outputs) {
            if (!o || !o->get_wlr_output()) continue;
            struct wlr_output* wlr_out = o->get_wlr_output();
            int32_t mhz = wlr_out->current_mode ? wlr_out->current_mode->refresh : wlr_out->refresh;
            max_refresh_mhz = std::max(max_refresh_mhz, mhz);
        }
        if (max_refresh_mhz > 0) {
            auto hz = static_cast<uint32_t>(std::lround(static_cast<double>(max_refresh_mhz) / 1000.0));
            if (hz > 0) {
                FrameScheduler::instance().set_target_refresh_rate(hz);
            }
        }
    }

void WlrootsBackend::publish_display_telemetry() const {
        TinexusOutput::publish_primary_display_state(get_primary_output());
        try {
            tinexus::common::RuntimePaths::ensure_runtime_dir();
            const std::string user_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs";
            auto write_outputs = [&](const std::string& path) {
                std::ofstream out(path);
                if (!out.is_open()) return;
                for (const auto& o_ptr : m_outputs) {
                    if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                    struct wlr_output* o = o_ptr->get_wlr_output();
                    int32_t cur_w = o->width;
                    int32_t cur_h = o->height;
                    int32_t cur_mhz = o->refresh > 0 ? o->refresh : 60000;
                    if (o->current_mode) {
                        cur_w = o->current_mode->width;
                        cur_h = o->current_mode->height;
                        cur_mhz = o->current_mode->refresh > 0 ? o->current_mode->refresh : cur_mhz;
                    }
                    std::string modes_csv;
                    std::vector<std::pair<int32_t, int32_t>> uniq_wh;
                    auto add_unique_wh = [&](int32_t w, int32_t h) {
                        for (const auto& p : uniq_wh) {
                            if (p.first == w && p.second == h) return;
                        }
                        uniq_wh.emplace_back(w, h);
                    };

                    struct wlr_output_mode* pref = wlr_output_preferred_mode(o);
                    int32_t pref_w = pref ? pref->width : cur_w;
                    int32_t pref_h = pref ? pref->height : cur_h;
                    int32_t pref_mhz = (pref && pref->refresh > 0) ? pref->refresh : cur_mhz;

                    struct wlr_output_mode* m = nullptr;
                    wl_list_for_each(m, &o->modes, link) {
                        if (!modes_csv.empty()) modes_csv += ',';
                        modes_csv += std::to_string(m->width) + "x" + std::to_string(m->height) +
                                     "@" + std::to_string(m->refresh > 0 ? m->refresh : 60000);
                        add_unique_wh(m->width, m->height);
                    }
                    if ((modes_csv.empty() || uniq_wh.size() <= 1) && o->name) {
                        std::error_code drm_ec;
                        const std::string conn_name = o->name;
                        for (const auto& de : std::filesystem::directory_iterator("/sys/class/drm", drm_ec)) {
                            const std::string fname = de.path().filename().string();
                            const auto dash = fname.find('-');
                            if (dash == std::string::npos) continue;
                            if (fname.substr(dash + 1) != conn_name) continue;
                            std::ifstream mf(de.path() / "modes");
                            std::string mline;
                            while (std::getline(mf, mline)) {
                                const auto xp = mline.find('x');
                                if (xp == std::string::npos) continue;
                                try {
                                    int mw = std::stoi(mline.substr(0, xp));
                                    int mh = std::stoi(mline.substr(xp + 1));
                                    if (mw > 0 && mh > 0) {
                                        bool already = false;
                                        for (const auto& p : uniq_wh) {
                                            if (p.first == mw && p.second == mh) { already = true; break; }
                                        }
                                        if (!already) {
                                            if (!modes_csv.empty()) modes_csv += ',';
                                            modes_csv += std::to_string(mw) + "x" + std::to_string(mh) + "@" + std::to_string(cur_mhz);
                                            uniq_wh.emplace_back(mw, mh);
                                        }
                                    }
                                } catch (const std::exception& e) {
                                    log::warn("[DisplayTelemetry] Failed to parse output mode '{}': {}", mline, e.what());
                                } catch (...) {
                                    log::warn("[DisplayTelemetry] Failed to parse output mode '{}': unknown exception", mline);
                                }
                            }
                            break;
                        }
                    }
                    if (modes_csv.empty() && cur_w > 0 && cur_h > 0) {
                        modes_csv = std::to_string(cur_w) + "x" + std::to_string(cur_h) + "@" + std::to_string(cur_mhz);
                    }
                    int32_t out_x = 0;
                    int32_t out_y = 0;
                    if (m_output_layout) {
                        struct wlr_box obox{};
                        wlr_output_layout_get_box(m_output_layout, o, &obox);
                        out_x = obox.x;
                        out_y = obox.y;
                    }
                    struct wlr_output* prim = get_primary_output();
                    const bool is_prim = (prim && prim == o);
                    const std::string mirror_name = (o_ptr->mirror_source() && o_ptr->mirror_source()->get_wlr_output() && o_ptr->mirror_source()->get_wlr_output()->name)
                        ? o_ptr->mirror_source()->get_wlr_output()->name : "";
                    auto clean_field = [](const char* raw) {
                        std::string s = raw ? raw : "";
                        for (char& ch : s) {
                            if (ch == '|' || ch == '\n' || ch == '\r') ch = ' ';
                        }
                        return s;
                    };
                    out << "output|" << (o->name ? o->name : "Unknown")
                        << "|" << cur_w << "x" << cur_h
                        << "|" << cur_mhz
                        << "|" << o->scale
                        << "|" << (o->adaptive_sync_supported ? 1 : 0)
                        << "|" << (o->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED ? 1 : 0)
                        << "|" << modes_csv
                        << "|" << pref_w << "x" << pref_h << "@" << pref_mhz
                        << "|" << (o->enabled ? 1 : 0)
                        << "|" << out_x
                        << "|" << out_y
                        << "|" << static_cast<int>(o->transform)
                        << "|" << (is_prim ? 1 : 0)
                        << "|" << mirror_name
                        << "|" << clean_field(o->make)
                        << "|" << clean_field(o->model)
                        << "|" << clean_field(o->serial) << "\n";
                }
                out << "projection|" << static_cast<int>(m_projection_mode) << "\n";
                if (m_display_confirm_pending && m_display_revert_secs > 0) {
                    out << "revert_pending|" << static_cast<int>(m_display_revert_secs) << "\n";
                }
            };
            write_outputs(user_path);
            sync_output_manager_heads();
        } catch (const std::exception& e) {
            log::warn("[DisplayTelemetry] Failed to publish display telemetry: {}", e.what());
        } catch (...) {
            log::warn("[DisplayTelemetry] Failed to publish display telemetry: unknown exception");
        }
    }

void WlrootsBackend::finish_apply_display_config(struct wlr_output* target,
                                     bool vrr_enabled,
                                     bool night_light,
                                     uint16_t night_light_temp,
                                     bool ok) noexcept {
        try {
            bool target_alive = false;
            for (const auto& o_ptr : m_outputs) {
                if (o_ptr && o_ptr->get_wlr_output() == target) {
                    target_alive = true;
                    break;
                }
            }
            if (!target_alive || !target) return;

            if (ok) {
                int32_t eff_w = target->width;
                int32_t eff_h = target->height;
                int32_t eff_mhz = target->refresh > 0 ? target->refresh : 60000;
                if (target->current_mode) {
                    eff_w = target->current_mode->width;
                    eff_h = target->current_mode->height;
                    eff_mhz = target->current_mode->refresh > 0 ? target->current_mode->refresh : eff_mhz;
                }
                OutputConfig cfg;
                cfg.name = target->name ? target->name : "Unknown";
                cfg.width = eff_w;
                cfg.height = eff_h;
                cfg.refresh_rate_mhz = eff_mhz;
                cfg.scale = target->scale;
                cfg.enabled = true;
                OutputManager::instance().add_output(cfg);
                FrameScheduler::instance().set_output_refresh_rate(
                    cfg.name,
                    static_cast<uint32_t>(std::max(1L, std::lround(static_cast<double>(eff_mhz) / 1000.0))));

                m_cursor_scale = std::max(1.0f, target->scale);
                for (auto* mgr : m_cursor_size_mgrs) {
                    if (mgr) {
                        wlr_xcursor_manager_load(mgr, m_cursor_scale);
                    }
                }
                m_applied_cursor_name.clear();
                m_applied_cursor_size_idx = 999;
                apply_active_cursor_visual();
                for (auto& out_ptr : m_outputs) {
                    if (out_ptr && out_ptr->get_wlr_output() == target) {
                        out_ptr->invalidate_backdrop_cache();
                    }
                }

                if (m_projection_mode == 0 && !m_has_custom_positions && m_outputs.size() >= 2) {
                    int32_t next_x = 0;
                    for (const auto& op : m_outputs) {
                        struct wlr_output* o = op ? op->get_wlr_output() : nullptr;
                        if (o && o->enabled && is_builtin_connector(o)) {
                            int32_t lw = 0, lh = 0;
                            wlr_output_effective_resolution(o, &lw, &lh);
                            layout_attach_output_at(o, next_x, 0);
                            next_x += lw > 0 ? lw : 1920;
                        }
                    }
                    for (const auto& op : m_outputs) {
                        struct wlr_output* o = op ? op->get_wlr_output() : nullptr;
                        if (o && o->enabled && !is_builtin_connector(o)) {
                            int32_t lw = 0, lh = 0;
                            wlr_output_effective_resolution(o, &lw, &lh);
                            layout_attach_output_at(o, next_x, 0);
                            next_x += lw > 0 ? lw : 1920;
                        }
                    }
                }

                rearrange_layers(target);
                update_background_fill();
                update_workspace_viewport();
                publish_display_telemetry();
                WorkArea new_wa = get_output_work_area(target);
                for (const auto& w : m_toplevels) {
                    if (w && w->toplevel && w->toplevel->base && w->toplevel->base->surface &&
                        get_output_for_toplevel(w.get()) == target) {
                        wlr_fractional_scale_v1_notify_scale(w->toplevel->base->surface, target->scale);
                        if (!w->is_maximized && !w->is_fullscreen && w->scene_tree &&
                            new_wa.width > 0 && new_wa.height > 0) {
                            const int32_t cur_w = w->toplevel->base->current.geometry.width;
                            const int32_t cur_h = w->toplevel->base->current.geometry.height;
                            const int32_t nx = std::clamp(w->scene_tree->node.x, new_wa.x,
                                                          std::max(new_wa.x, new_wa.x + new_wa.width - std::max(1, cur_w)));
                            const int32_t ny = std::clamp(w->scene_tree->node.y, new_wa.y,
                                                          std::max(new_wa.y, new_wa.y + new_wa.height - std::max(1, cur_h)));
                            wlr_scene_node_set_position(&w->scene_tree->node, nx, ny);
                        }
                    }
                }
                mark_all_outputs_overlay_dirty(true);
                schedule_all_outputs_frame();
                log::info("[DisplayConfig] Applied display config on '{}': {}x{}@{}mHz scale={} vrr={} night_light={} ({}K)",
                          cfg.name, eff_w, eff_h, eff_mhz, target->scale, vrr_enabled, night_light, night_light_temp);
            } else {
                log::warn("[DisplayConfig] Compositor rejected output commit on '{}'",
                          target->name ? target->name : "Unknown");
            }
        } catch (const std::exception& e) {
            log::warn("[DisplayConfig] Exception in finish_apply_display_config: {}", e.what());
        } catch (...) {
            log::warn("[DisplayConfig] Unknown exception in finish_apply_display_config");
        }
    }

bool WlrootsBackend::apply_display_config(const std::string& connector,
                              int32_t width,
                              int32_t height,
                              int32_t refresh_mhz,
                              float scale,
                              bool vrr_enabled,
                              bool night_light,
                              uint8_t flags,
                              uint16_t night_light_temp) noexcept {
        try {
            TinexusOutput* target_out = nullptr;
            struct wlr_output* target = nullptr;
            for (const auto& o_ptr : m_outputs) {
                if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                struct wlr_output* o = o_ptr->get_wlr_output();
                if (connector.empty() || (o->name && connector == o->name)) {
                    target_out = o_ptr.get();
                    target = o;
                    break;
                }
            }
            if (!target_out && !m_outputs.empty() && m_outputs.front()) {
                target_out = m_outputs.front().get();
                target = target_out->get_wlr_output();
            }
            if (!target_out || !target) return false;

            // Night Light applies across all enabled outputs by default so multi-monitor
            // color temperature stays consistent across screens.
            if (flags == (1u << 3)) {
                bool any_ok = false;
                for (const auto& o_ptr : m_outputs) {
                    if (!o_ptr || !o_ptr->get_wlr_output() || !o_ptr->get_wlr_output()->enabled) continue;
                    struct wlr_output* o = o_ptr->get_wlr_output();
                    std::weak_ptr<bool> weak_alive = m_alive_token;
                    const bool ok = o_ptr->request_display_config(
                        width, height, refresh_mhz, scale, vrr_enabled, night_light, flags,
                        [this, weak_alive, o, vrr_enabled, night_light, night_light_temp](bool applied) {
                            auto alive = weak_alive.lock();
                            if (!alive || !*alive || m_shutting_down) return;
                            finish_apply_display_config(o, vrr_enabled, night_light, night_light_temp, applied);
                        },
                        night_light_temp);
                    any_ok = any_ok || ok;
                }
                return any_ok;
            }

            std::weak_ptr<bool> weak_alive = m_alive_token;
            return target_out->request_display_config(
                width, height, refresh_mhz, scale, vrr_enabled, night_light, flags,
                [this, weak_alive, target, vrr_enabled, night_light, night_light_temp](bool ok) {
                    auto alive = weak_alive.lock();
                    if (!alive || !*alive || m_shutting_down) return;
                    finish_apply_display_config(target, vrr_enabled, night_light, night_light_temp, ok);
                },
                night_light_temp);
        } catch (const std::exception& e) {
            log::warn("[DisplayConfig] Exception in apply_display_config: {}", e.what());
            return false;
        } catch (...) {
            log::warn("[DisplayConfig] Unknown exception in apply_display_config");
            return false;
        }
    }

TinexusOutput* WlrootsBackend::find_output_wrapper(const std::string& connector) const noexcept {
        for (const auto& o_ptr : m_outputs) {
            if (o_ptr && o_ptr->get_wlr_output() && o_ptr->get_wlr_output()->name &&
                connector == o_ptr->get_wlr_output()->name) {
                return o_ptr.get();
            }
        }
        return nullptr;
    }

DisplayLayoutProfile WlrootsBackend::capture_current_layout_profile() const {
        DisplayLayoutProfile prof{};
        prof.projection_mode = m_projection_mode;
        std::vector<std::string> ids;
        struct wlr_output* prim = get_primary_output();
        for (const auto& o_ptr : m_outputs) {
            if (!o_ptr || !o_ptr->get_wlr_output()) continue;
            struct wlr_output* o = o_ptr->get_wlr_output();
            OutputProfileEntry e{};
            e.connector = o->name ? o->name : "Unknown";
            e.id = DisplayConfigStore::make_stable_id(
                o->make ? o->make : "",
                o->model ? o->model : "",
                o->serial ? o->serial : "",
                e.connector);
            e.enabled = o->enabled;
            e.primary = (prim && prim == o);
            if (m_output_layout) {
                struct wlr_box box{};
                wlr_output_layout_get_box(m_output_layout, o, &box);
                e.x = box.x;
                e.y = box.y;
            }
            if (o->current_mode) {
                e.width = o->current_mode->width;
                e.height = o->current_mode->height;
                e.refresh_mhz = o->current_mode->refresh > 0 ? o->current_mode->refresh : 60000;
            } else {
                e.width = o->width;
                e.height = o->height;
                e.refresh_mhz = o->refresh > 0 ? o->refresh : 60000;
            }
            e.scale = o->scale > 0.0f ? o->scale : 1.0f;
            e.transform = static_cast<uint8_t>(o->transform);
            e.vrr = (o->adaptive_sync_supported &&
                     o->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
            if (o_ptr->mirror_source() && o_ptr->mirror_source()->get_wlr_output() &&
                o_ptr->mirror_source()->get_wlr_output()->name) {
                e.mirror_of = o_ptr->mirror_source()->get_wlr_output()->name;
            }
            ids.push_back(e.id);
            prof.entries.push_back(std::move(e));
        }
        prof.profile_key = DisplayConfigStore::make_profile_key(std::move(ids));
        return prof;
    }

void WlrootsBackend::sync_output_manager_heads() const noexcept {
        if (!m_output_mgr) return;
        struct wlr_output_configuration_v1* cfg = wlr_output_configuration_v1_create();
        if (!cfg) return;
        for (const auto& o_ptr : m_outputs) {
            if (!o_ptr || !o_ptr->get_wlr_output()) continue;
            struct wlr_output* o = o_ptr->get_wlr_output();
            struct wlr_output_configuration_head_v1* head =
                wlr_output_configuration_head_v1_create(cfg, o);
            if (!head) continue;
            head->state.enabled = o->enabled;
            if (o->enabled) {
                head->state.mode = o->current_mode;
                head->state.scale = o->scale > 0.0f ? o->scale : 1.0f;
                head->state.transform = o->transform;
                head->state.adaptive_sync_enabled =
                    (o->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
                if (m_output_layout) {
                    struct wlr_box box{};
                    wlr_output_layout_get_box(m_output_layout, o, &box);
                    head->state.x = box.x;
                    head->state.y = box.y;
                }
            }
        }
        wlr_output_manager_v1_set_configuration(m_output_mgr, cfg);
    }

bool WlrootsBackend::test_or_apply_output_mgr_config(WlrootsBackend* self,
                                                struct wlr_output_configuration_v1* cfg,
                                                bool test_only) noexcept {
        if (!self || !cfg) return false;
        tinexus::ipcd::protocol::DisplayLayoutApplyPayload payload{};
        payload.projection_mode = 0;
        payload.require_confirm = 0;
        struct wlr_output_configuration_head_v1* head = nullptr;
        uint8_t enabled_count = 0;
        wl_list_for_each(head, &cfg->heads, link) {
            if (!head || !head->state.output || !head->state.output->name) continue;
            if (payload.count >= tinexus::ipcd::protocol::kMaxDisplayLayoutOutputs) break;
            auto& e = payload.entries[payload.count++];
            std::strncpy(e.connector, head->state.output->name, sizeof(e.connector) - 1);
            e.enabled = head->state.enabled ? 1 : 0;
            if (head->state.enabled) {
                ++enabled_count;
                e.x = head->state.x;
                e.y = head->state.y;
                if (head->state.mode) {
                    e.width = head->state.mode->width;
                    e.height = head->state.mode->height;
                    e.refresh_mhz = head->state.mode->refresh;
                } else {
                    e.width = head->state.custom_mode.width;
                    e.height = head->state.custom_mode.height;
                    e.refresh_mhz = head->state.custom_mode.refresh;
                }
                e.scale = head->state.scale > 0.0f ? head->state.scale : 1.0f;
                e.transform = static_cast<uint8_t>(head->state.transform % 8);
                e.vrr = head->state.adaptive_sync_enabled ? 1 : 0;
            }
        }
        if (enabled_count == 0) {
            return false; // Safety invariant: never turn off the last screen.
        }
        if (test_only) {
            return true;
        }
        return self->apply_display_layout(payload);
    }

void WlrootsBackend::handle_output_mgr_test(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_output_mgr_test_listener);
        auto* cfg = static_cast<struct wlr_output_configuration_v1*>(data);
        if (test_or_apply_output_mgr_config(self, cfg, true)) {
            wlr_output_configuration_v1_send_succeeded(cfg);
        } else {
            wlr_output_configuration_v1_send_failed(cfg);
        }
        wlr_output_configuration_v1_destroy(cfg);
    }

void WlrootsBackend::handle_output_mgr_apply(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_output_mgr_apply_listener);
        auto* cfg = static_cast<struct wlr_output_configuration_v1*>(data);
        if (test_or_apply_output_mgr_config(self, cfg, false)) {
            wlr_output_configuration_v1_send_succeeded(cfg);
        } else {
            wlr_output_configuration_v1_send_failed(cfg);
        }
        wlr_output_configuration_v1_destroy(cfg);
    }

bool WlrootsBackend::apply_profile_immediate(const DisplayLayoutProfile& prof, std::string* err_out) noexcept {
        if (!m_output_layout || m_outputs.empty()) {
            if (err_out) *err_out = "No active outputs";
            return false;
        }
        std::vector<OutputProfileEntry> entries = prof.entries;
        DisplayLayoutProfile norm_prof = prof;
        norm_prof.entries = std::move(entries);
        DisplayConfigStore::normalize_profile_projection(norm_prof);
        entries = std::move(norm_prof.entries);
        m_projection_mode = norm_prof.projection_mode;
        m_projection_external.clear();
        if (m_projection_mode == static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Single)) {
            for (const auto& e : entries) {
                if (e.enabled) {
                    m_projection_external = e.connector;
                    break;
                }
            }
        }
        m_has_custom_positions = true;

        std::string new_primary;
        for (const auto& e : entries) {
            if (e.enabled && e.primary) {
                new_primary = e.connector;
                break;
            }
        }
        if (!new_primary.empty()) {
            m_primary_connector = new_primary;
        }

        // Apply enable/disable, mode/scale/transform/vrr, layout position, and mirror source.
        for (const auto& e : entries) {
            TinexusOutput* out_ptr = find_output_wrapper(e.connector);
            if (!out_ptr || !out_ptr->get_wlr_output()) continue;
            struct wlr_output* o = out_ptr->get_wlr_output();
            if (!e.enabled) {
                out_ptr->set_mirror_source(nullptr);
                if (wlr_output_layout_get(m_output_layout, o)) {
                    wlr_output_layout_remove(m_output_layout, o);
                }
                if (o->enabled) {
                    out_ptr->disable();
                }
                continue;
            }
            if (!o->enabled) {
                out_ptr->enable();
            }
            uint8_t flags = 0;
            if (e.width > 0 && e.height > 0) flags |= (1u << 0);
            if (e.scale >= 0.5f && e.scale <= 4.0f) flags |= (1u << 1);
            if (o->adaptive_sync_supported) flags |= (1u << 2);
            flags |= (1u << 4); // transform
            out_ptr->request_display_config(
                e.width, e.height, e.refresh_mhz, e.scale, e.vrr, false, flags, {}, 4000, e.transform);
            layout_attach_output_at(o, e.x, e.y);
            TinexusOutput* mirror_src = nullptr;
            if (!e.mirror_of.empty() && e.mirror_of != e.connector) {
                mirror_src = find_output_wrapper(e.mirror_of);
            } else if (prof.projection_mode == 1 && e.connector != m_primary_connector) {
                mirror_src = find_output_wrapper(m_primary_connector);
            }
            out_ptr->set_mirror_source(mirror_src);
            out_ptr->invalidate_backdrop_cache();
        }

        // Rehome orphaned layers and windows onto primary output.
        struct wlr_output* primary = get_primary_output();
        if (primary) {
            for (auto* layer_w : m_layer_surfaces) {
                if (!layer_w || !layer_w->layer_surface) continue;
                if (!layer_w->layer_surface->output || !layer_w->layer_surface->output->enabled ||
                    !wlr_output_layout_get(m_output_layout, layer_w->layer_surface->output)) {
                    set_layer_surface_output(layer_w, primary);
                }
            }
            for (const auto& op : m_outputs) {
                if (op && op->get_wlr_output() && op->get_wlr_output()->enabled) {
                    rearrange_layers(op->get_wlr_output());
                }
            }
            WorkArea wa = get_output_work_area(primary);
            for (auto& top : m_toplevels) {
                if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
                struct wlr_output* assigned = static_cast<struct wlr_output*>(top->state_machine.geometry().assigned_output);
                if (!assigned || !assigned->enabled || !wlr_output_layout_get(m_output_layout, assigned)) {
                    set_wrapper_assigned_output(top.get(), primary);
                    if (wa.width > 0 && wa.height > 0) {
                        int32_t cw = std::max(100, top->toplevel->base->current.geometry.width);
                        int32_t ch = std::max(100, top->toplevel->base->current.geometry.height);
                        int32_t nx = std::clamp(top->scene_tree->node.x, wa.x, wa.x + std::max(0, wa.width - cw));
                        int32_t ny = std::clamp(top->scene_tree->node.y, wa.y, wa.y + std::max(0, wa.height - ch));
                        wlr_scene_node_set_position(&top->scene_tree->node, nx, ny);
                    }
                }
            }
            if (m_cursor) {
                wlr_cursor_warp_closest(m_cursor, nullptr, m_cursor->x, m_cursor->y);
            }
        }
        update_background_fill();
        update_workspace_viewport();
        update_lock_cover_geometry();
        publish_display_telemetry();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        return true;
    }

int WlrootsBackend::handle_display_revert_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down || !self->m_display_confirm_pending) return 0;
        if (self->m_display_revert_secs > 1) {
            --self->m_display_revert_secs;
            self->publish_display_telemetry();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(
                    true, true, self->m_display_revert_secs, false,
                    "Keep these display settings?");
            }
            if (self->m_display_revert_timer) {
                wl_event_source_timer_update(self->m_display_revert_timer, 1000);
            }
            return 0;
        }
        self->revert_display_changes();
        return 0;
    }

bool WlrootsBackend::apply_display_layout(const tinexus::ipcd::protocol::DisplayLayoutApplyPayload& layout) noexcept {
        if (!m_display_confirm_pending) {
            m_display_snapshot = capture_current_layout_profile();
        }
        DisplayLayoutProfile next{};
        next.projection_mode = layout.projection_mode;
        const uint8_t n = std::min<uint8_t>(layout.count, tinexus::ipcd::protocol::kMaxDisplayLayoutOutputs);
        std::vector<std::string> ids;
        for (uint8_t i = 0; i < n; ++i) {
            const auto& pe = layout.entries[i];
            char conn_buf[33]{};
            std::memcpy(conn_buf, pe.connector, 32);
            char mir_buf[33]{};
            std::memcpy(mir_buf, pe.mirror_of, 32);
            TinexusOutput* w = find_output_wrapper(conn_buf);
            if (!w || !w->get_wlr_output()) continue;
            struct wlr_output* o = w->get_wlr_output();
            OutputProfileEntry e{};
            e.connector = conn_buf;
            e.id = DisplayConfigStore::make_stable_id(
                o->make ? o->make : "", o->model ? o->model : "", o->serial ? o->serial : "", e.connector);
            e.enabled = (pe.enabled != 0);
            e.primary = (pe.primary != 0);
            e.x = pe.x;
            e.y = pe.y;
            e.width = pe.width;
            e.height = pe.height;
            e.refresh_mhz = pe.refresh_mhz;
            e.scale = std::clamp(pe.scale, 0.5f, 4.0f);
            e.transform = static_cast<uint8_t>(pe.transform % 8);
            e.vrr = (pe.vrr != 0);
            e.mirror_of = mir_buf;
            ids.push_back(e.id);
            next.entries.push_back(std::move(e));
        }
        if (next.entries.empty()) {
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(false, false, 0, false, "No matching displays");
            }
            return false;
        }
        next.profile_key = DisplayConfigStore::make_profile_key(std::move(ids));
        DisplayConfigStore::ensure_safe_layout(next.entries);

        std::string err;
        if (!apply_profile_immediate(next, &err)) {
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(false, false, 0, false, err.empty() ? "Apply failed" : err);
            }
            return false;
        }

        m_display_pending_profile = next;
        if (layout.require_confirm) {
            m_display_confirm_pending = true;
            m_display_revert_secs = 15;
            if (!m_display_revert_timer && m_display) {
                if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                    m_display_revert_timer = wl_event_loop_add_timer(loop, handle_display_revert_timer, this);
                }
            }
            if (m_display_revert_timer) {
                wl_event_source_timer_update(m_display_revert_timer, 1000);
            }
            publish_display_telemetry();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(true, true, 15, false, "Keep these display settings?");
            }
        } else {
            m_display_confirm_pending = false;
            m_display_revert_secs = 0;
            m_display_store.upsert_profile(next);
            std::string save_err;
            const bool saved_ok = m_display_store.save_atomic({}, &save_err);
            if (!saved_ok) {
                log::error("[DisplayLayout] Applied layout '{}' but failed to save displays.toml: {}",
                           next.profile_key, save_err);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_display_config_result(
                        false, false, 0, false, "Display settings were not saved: " + save_err);
                }
                return false;
            }
            float canonical_scale = 1.0f;
            bool found_primary = false;
            for (const auto& e : next.entries) {
                if (e.enabled && e.primary) {
                    canonical_scale = e.scale;
                    found_primary = true;
                    break;
                }
            }
            if (!found_primary) {
                for (const auto& e : next.entries) {
                    if (e.enabled) {
                        canonical_scale = e.scale;
                        break;
                    }
                }
            }
            std::string sync_err;
            DisplayConfigStore::sync_legacy_scale_in_settings(
                DisplayConfigStore::default_legacy_settings_path(), canonical_scale, &sync_err);
            if (!sync_err.empty()) {
                log::error("[DisplayLayout] Saved displays.toml for '{}' but failed to sync settings.toml: {}",
                           next.profile_key, sync_err);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_display_config_result(
                        false, false, 0, false, "Display profile saved, but settings.toml sync failed: " + sync_err);
                }
                return false;
            }
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(true, false, 0, false, "Display settings saved");
            }
        }
        return true;
    }

bool WlrootsBackend::keep_display_changes() noexcept {
        if (m_display_revert_timer) {
            wl_event_source_timer_update(m_display_revert_timer, 0);
        }
        m_display_confirm_pending = false;
        m_display_revert_secs = 0;
        const auto to_save = !m_display_pending_profile.entries.empty()
            ? m_display_pending_profile
            : capture_current_layout_profile();
        m_display_store.upsert_profile(to_save);
        std::string save_err;
        const bool saved_ok = m_display_store.save_atomic({}, &save_err);
        if (!saved_ok) {
            log::error("[DisplayLayout] Failed to save profile '{}': {}", to_save.profile_key, save_err);
            publish_display_telemetry();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(
                    false, false, 0, false, "Display settings were not saved: " + save_err);
            }
            return false;
        }
        float canonical_scale = 1.0f;
        bool found_primary = false;
        for (const auto& e : to_save.entries) {
            if (e.enabled && e.primary) {
                canonical_scale = e.scale;
                found_primary = true;
                break;
            }
        }
        if (!found_primary) {
            for (const auto& e : to_save.entries) {
                if (e.enabled) {
                    canonical_scale = e.scale;
                    break;
                }
            }
        }
        std::string sync_err;
        DisplayConfigStore::sync_legacy_scale_in_settings(
            DisplayConfigStore::default_legacy_settings_path(), canonical_scale, &sync_err);
        if (!sync_err.empty()) {
            log::error("[DisplayLayout] Saved displays.toml for '{}' but failed to sync settings.toml: {}",
                       to_save.profile_key, sync_err);
            publish_display_telemetry();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_display_config_result(
                    false, false, 0, false, "Display profile saved, but settings.toml sync failed: " + sync_err);
            }
            return false;
        }
        publish_display_telemetry();
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_display_config_result(true, false, 0, false, "Display settings saved");
        }
        log::info("[DisplayLayout] Kept and saved profile '{}'", to_save.profile_key);
        return true;
    }

bool WlrootsBackend::revert_display_changes() noexcept {
        if (m_display_revert_timer) {
            wl_event_source_timer_update(m_display_revert_timer, 0);
        }
        m_display_confirm_pending = false;
        m_display_revert_secs = 0;
        if (!m_display_snapshot.entries.empty()) {
            apply_profile_immediate(m_display_snapshot);
        }
        publish_display_telemetry();
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_display_config_result(true, false, 0, true, "Reverted to previous display settings");
        }
        log::info("[DisplayLayout] Reverted display configuration");
        return true;
    }

int WlrootsBackend::handle_display_identify_timeout(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        tinexus::ipcd::protocol::DisplayIdentifyStatePayload pld{};
        pld.visible = 0;
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_display_identify(pld);
        }
        return 0;
    }

bool WlrootsBackend::identify_displays() noexcept {
        tinexus::ipcd::protocol::DisplayIdentifyStatePayload pld{};
        pld.visible = 1;
        struct wlr_output* prim = get_primary_output();
        uint8_t idx = 0;
        for (const auto& o_ptr : m_outputs) {
            if (!o_ptr || !o_ptr->get_wlr_output() || !o_ptr->get_wlr_output()->enabled) continue;
            if (idx >= tinexus::ipcd::protocol::kMaxDisplayLayoutOutputs) break;
            struct wlr_output* o = o_ptr->get_wlr_output();
            auto& entry = pld.entries[idx];
            if (o->name) std::strncpy(entry.connector, o->name, sizeof(entry.connector) - 1);
            if (m_output_layout) {
                struct wlr_box box{};
                wlr_output_layout_get_box(m_output_layout, o, &box);
                entry.x = box.x;
                entry.y = box.y;
                entry.width = box.width;
                entry.height = box.height;
            }
            entry.index = static_cast<uint8_t>(idx + 1);
            entry.primary = (prim && prim == o) ? 1 : 0;
            ++idx;
        }
        pld.count = idx;
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_display_identify(pld);
        }
        if (!m_display_identify_timer && m_display) {
            if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                m_display_identify_timer = wl_event_loop_add_timer(loop, handle_display_identify_timeout, this);
            }
        }
        if (m_display_identify_timer) {
            wl_event_source_timer_update(m_display_identify_timer, 2500);
        }
        return true;
    }

void WlrootsBackend::on_output_destroyed(TinexusOutput* dead_out) {
        if (m_shutting_down || !dead_out) return;
        struct wlr_output* dead_wlr = dead_out->get_wlr_output();
        if (dead_wlr && dead_wlr->name) {
            m_last_logged_work_areas.erase(dead_wlr->name);
        }
        log::info("[Backend] Output hot-unplugged: '{}'",
                  (dead_wlr && dead_wlr->name) ? dead_wlr->name : "unknown");

        if (m_output_layout && dead_wlr) {
            wlr_output_layout_remove(m_output_layout, dead_wlr);
        }
        remove_splash_curtain_for_output(dead_wlr);
        if (m_snap_preview_output == dead_wlr) {
            set_snap_preview_output(nullptr);
            m_snap_preview_visible = false;
            m_snap_preview_mode = SnapMode::None;
            m_snap_preview_animating = false;
            m_snap_preview_spring.reset(0.0, 0.0);
        }

        for (auto it = m_outputs.begin(); it != m_outputs.end(); ++it) {
            if (it->get() == dead_out) {
                m_outputs.erase(it);
                break;
            }
        }
        dead_out = nullptr;

        struct wlr_output* fallback = get_primary_output();
        if (m_outputs.size() == 1 && m_outputs.front() && m_outputs.front()->get_wlr_output()) {
            struct wlr_output* rem = m_outputs.front()->get_wlr_output();
            m_projection_mode = static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend);
            m_projection_external.clear();
            if (!rem->enabled) {
                m_outputs.front()->enable();
            }
            layout_attach_output_at(rem, 0, 0);
            fallback = rem;
        } else if (!m_outputs.empty()) {
            // If the active Single output was unplugged (or zero outputs remain enabled), recover safely.
            bool any_enabled = false;
            for (const auto& op : m_outputs) {
                if (op && op->get_wlr_output() && op->get_wlr_output()->enabled) {
                    any_enabled = true;
                    break;
                }
            }
            if (!any_enabled && m_outputs.front() && m_outputs.front()->get_wlr_output()) {
                m_projection_mode = static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend);
                m_projection_external.clear();
                for (const auto& op : m_outputs) {
                    if (op && op->get_wlr_output() && !op->get_wlr_output()->enabled) {
                        op->enable();
                    }
                }
                apply_display_projection(m_projection_mode, {});
                fallback = get_primary_output();
            } else if (dead_wlr && dead_wlr->name && m_projection_external == dead_wlr->name) {
                m_projection_external.clear();
                for (const auto& op : m_outputs) {
                    if (op && op->get_wlr_output() && op->get_wlr_output()->enabled && op->get_wlr_output()->name) {
                        m_projection_external = op->get_wlr_output()->name;
                        break;
                    }
                }
            }
        }
        for (auto* layer_w : m_layer_surfaces) {
            if (layer_w && layer_w->layer_surface &&
                (layer_w->layer_surface->output == dead_wlr || layer_w->layer_surface->output == nullptr)) {
                set_layer_surface_output(layer_w, fallback);
            }
        }
        for (auto& ls : m_lock_surfaces) {
            if (ls && ls->lock_surface && ls->lock_surface->output &&
                ls->lock_surface->output != dead_wlr && ls->scene_tree) {
                struct wlr_box box{};
                wlr_output_layout_get_box(m_output_layout, ls->lock_surface->output, &box);
                wlr_scene_node_set_position(&ls->scene_tree->node, box.x, box.y);
            }
        }
        update_lock_cover_geometry();

        if (fallback) {
            rearrange_layers(fallback);
            WorkArea wa = get_output_work_area(fallback);
            OutputGeometry out_geom = get_output_geometry(fallback);
            for (auto& top : m_toplevels) {
                if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
                auto* assigned = static_cast<struct wlr_output*>(top->state_machine.geometry().assigned_output);
                bool orphaned = (assigned == dead_wlr) ||
                                (m_output_layout && !wlr_output_layout_output_at(m_output_layout,
                                    top->scene_tree->node.x + 16, top->scene_tree->node.y + 16));
                if (orphaned) {
                    set_wrapper_assigned_output(top.get(), fallback);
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
                        wlr_fractional_scale_v1_notify_scale(top->toplevel->base->surface, fallback->scale);
                    }
                }
            }
            for (auto& xw : m_xwayland_surfaces) {
                if (!xw || !xw->xsurface || !xw->scene_tree) continue;
                auto* assigned = static_cast<struct wlr_output*>(xw->state_machine.geometry().assigned_output);
                bool orphaned = (assigned == dead_wlr) ||
                                (m_output_layout && !wlr_output_layout_output_at(m_output_layout,
                                    xw->scene_tree->node.x + 16, xw->scene_tree->node.y + 16));
                if (orphaned) {
                    set_wrapper_assigned_output(xw.get(), fallback);
                    if (xw->is_fullscreen) {
                        WindowBox fb = out_geom.full_box();
                        wlr_scene_node_set_position(&xw->scene_tree->node, fb.x, fb.y);
                        wlr_xwayland_surface_configure(xw->xsurface, fb.x, fb.y, fb.width, fb.height);
                    } else if (xw->is_maximized) {
                        wlr_scene_node_set_position(&xw->scene_tree->node, wa.x, wa.y);
                        wlr_xwayland_surface_configure(xw->xsurface, wa.x, wa.y, wa.width, wa.height);
                    } else if (wa.width > 0 && wa.height > 0) {
                        int32_t cw = xw->xsurface->width > 0 ? xw->xsurface->width : 800;
                        int32_t ch = xw->xsurface->height > 0 ? xw->xsurface->height : 600;
                        int32_t nx = std::clamp(xw->scene_tree->node.x, wa.x, wa.x + std::max(0, wa.width - cw));
                        int32_t ny = std::clamp(xw->scene_tree->node.y, wa.y, wa.y + std::max(0, wa.height - ch));
                        wlr_scene_node_set_position(&xw->scene_tree->node, nx, ny);
                        wlr_xwayland_surface_configure(xw->xsurface, nx, ny, cw, ch);
                    }
                }
            }
            if (m_cursor) {
                wlr_cursor_warp_closest(m_cursor, nullptr, m_cursor->x, m_cursor->y);
            }
        }

        update_background_fill();
        update_workspace_viewport();
        publish_display_telemetry();
    }

struct wlr_output* WlrootsBackend::get_output_for_toplevel(ToplevelWrapper* wrapper) const {
        if (!m_output_layout) return nullptr;

        int32_t wx = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
        int32_t wy = wrapper->scene_tree ? wrapper->scene_tree->node.y : 0;
        int32_t ww = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.width : 0;
        int32_t wh = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->current.geometry.height : 0;
        if (ww <= 0) ww = 800;
        if (wh <= 0) wh = 600;

        double cx = wx + (ww / 2.0);
        double cy = wy + (wh / 2.0);

        struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, cx, cy);
        if (!out) {
            out = wlr_output_layout_get_center_output(m_output_layout);
        }
        if (!out) {
            out = get_primary_output();
        }
        return out;
    }

OutputGeometry WlrootsBackend::get_output_geometry(struct wlr_output* out) const {
        OutputGeometry geom{};
        if (!out || !m_output_layout) return geom;

        geom.output = out;
        if (out->name) {
            geom.connector = out->name;
        }

        struct wlr_box out_box{0, 0, 0, 0};
        wlr_output_layout_get_box(m_output_layout, out, &out_box);
        geom.global_x = out_box.x;
        geom.global_y = out_box.y;

        int32_t eff_w = 0, eff_h = 0;
        wlr_output_effective_resolution(out, &eff_w, &eff_h);
        if (eff_w <= 0) eff_w = out_box.width;
        if (eff_h <= 0) eff_h = out_box.height;

        geom.logical_width = eff_w;
        geom.logical_height = eff_h;
        geom.scale = out->scale > 0.0 ? out->scale : 1.0;
        geom.refresh_mhz = out->refresh > 0 ? static_cast<uint32_t>(out->refresh) : 60000;

        int32_t top_margin = 0;
        int32_t bottom_margin = 0;
        int32_t left_margin = 0;
        int32_t right_margin = 0;

        for (const auto* layer : m_layer_surfaces) {
            if (!layer || !layer->layer_surface) continue;

            // STRICT Multi-monitor isolation:
            // A layer surface exclusively belongs to its assigned output.
            struct wlr_output* layer_out = resolve_output_for_layer_surface(layer->layer_surface);
            if (layer_out != out) {
                continue; // Do not apply reservations across displays!
            }

            if (!layer->layer_surface->surface || !layer->layer_surface->surface->mapped) {
                continue;
            }

            int32_t zone = layer->layer_surface->current.exclusive_zone;
            if (zone <= 0) {
                continue; // Non-exclusive surface
            }

            uint32_t anchor = layer->layer_surface->current.anchor;
            const auto& margins = layer->layer_surface->current.margin;

            const bool has_top = (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) != 0;
            const bool has_bottom = (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM) != 0;
            const bool has_left = (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT) != 0;
            const bool has_right = (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT) != 0;

            // Fullscreen layer surfaces spanning all 4 edges do not reserve edge margins
            if (has_top && has_bottom && has_left && has_right) {
                continue;
            }

            // Proper geometry-aware edge exclusive reservations
            if (has_top && !has_bottom) {
                top_margin = std::max(top_margin, zone + margins.top);
            } else if (has_bottom && !has_top) {
                bottom_margin = std::max(bottom_margin, zone + margins.bottom);
            } else if (has_left && !has_right) {
                left_margin = std::max(left_margin, zone + margins.left);
            } else if (has_right && !has_left) {
                right_margin = std::max(right_margin, zone + margins.right);
            }
        }
        // Note: bottom_margin is dynamically dictated by active layer-shell surfaces (e.g. tinexus-dock).

        geom.work_x = geom.global_x + left_margin;
        geom.work_y = geom.global_y + top_margin;
        geom.work_width = std::max(0, geom.logical_width - left_margin - right_margin);
        geom.work_height = std::max(0, geom.logical_height - top_margin - bottom_margin);
        geom.sync_compat();

        return geom;
    }

WorkArea WlrootsBackend::get_output_work_area(struct wlr_output* out) const {
        return get_output_geometry(out).work_area();
    }

WorkArea WlrootsBackend::adjust_work_area_for_frame(const WorkArea& wa, bool has_frame) noexcept {
        if (!has_frame) return wa;
        constexpr int32_t kFrameBorderW = 2;
        constexpr int32_t kFrameOverheadH = DecorationAssetCache::kTitlebarHeight + 2; // 28px titlebar + 2px borders
        return WorkArea{
            wa.x,
            wa.y,
            std::max(100, wa.width - kFrameBorderW),
            std::max(100, wa.height - kFrameOverheadH)
        };
    }

void WlrootsBackend::update_xwayland_workareas() {
        if (!m_xwayland || !m_xwayland_is_ready) return;
        // Guard against lazy Xwayland exit/crash: wlroots destroys xwm on
        // WL_EVENT_HANGUP/WL_EVENT_ERROR and sets xwayland->xwm = NULL without
        // emitting server->events.destroy, and wlr_xwayland_set_workareas()
        // dereferences xwm unconditionally.
        if (!m_xwayland->xwm) {
            m_xwayland_is_ready = false;
            m_last_xwayland_workareas.clear();
            return;
        }
        if (!wlr_xwayland_get_xwm_connection(m_xwayland)) {
            m_xwayland_is_ready = false;
            m_last_xwayland_workareas.clear();
            return;
        }
        std::vector<struct wlr_box> boxes;
        boxes.reserve(m_outputs.size());
        for (const auto& o : m_outputs) {
            if (!o) continue;
            struct wlr_output* wlr_out = o->get_wlr_output();
            if (!wlr_out || !wlr_out->enabled) continue;
            WorkArea wa = get_output_work_area(wlr_out);
            if (wa.width > 0 && wa.height > 0) {
                boxes.push_back(wlr_box{wa.x, wa.y, wa.width, wa.height});
            }
        }
        if (boxes.empty()) return;
        bool unchanged = (boxes.size() == m_last_xwayland_workareas.size());
        for (size_t i = 0; unchanged && i < boxes.size(); ++i) {
            const auto& a = boxes[i];
            const auto& b = m_last_xwayland_workareas[i];
            if (a.x != b.x || a.y != b.y || a.width != b.width || a.height != b.height) {
                unchanged = false;
            }
        }
        if (unchanged) return;
        wlr_xwayland_set_workareas(m_xwayland, boxes.data(), boxes.size());
        m_last_xwayland_workareas = std::move(boxes);
    }

void WlrootsBackend::elevate_window_node(struct wlr_scene_tree* scene_tree) {
        if (!scene_tree || !m_scene_tree_fullscreen) return;
        wlr_scene_node_reparent(&scene_tree->node, m_scene_tree_fullscreen);
        wlr_scene_node_raise_to_top(&scene_tree->node);
        log::info("[FullscreenDebug] elevate_window_node: node={}, parent={}, m_scene_tree_fullscreen={}",
                  static_cast<void*>(&scene_tree->node),
                  static_cast<void*>(scene_tree->node.parent),
                  static_cast<void*>(m_scene_tree_fullscreen));
    }

void WlrootsBackend::restore_window_node(struct wlr_scene_tree* scene_tree, uint32_t workspace_id) {
        if (!scene_tree) return;
        struct wlr_scene_tree* ws_tree = WorkspaceManager::instance().get_workspace_scene_tree(workspace_id);
        if (!ws_tree) ws_tree = m_scene_tree_normal;
        if (ws_tree) {
            wlr_scene_node_reparent(&scene_tree->node, ws_tree);
        }
    }

bool WlrootsBackend::has_exclusive_overlay_surface(struct wlr_surface* exclude) const noexcept {
        if (m_is_locked) return false;
        for (const auto* ls : m_layer_surfaces) {
            if (!ls || !ls->layer_surface || !ls->layer_surface->surface) continue;
            if (ls->layer_surface->surface == exclude) continue;
            if (!ls->layer_surface->surface->mapped) continue;
            if (ls->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY &&
                ls->layer_surface->current.keyboard_interactive ==
                    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
                return true;
            }
        }
        return false;
    }

void WlrootsBackend::rearrange_layers(struct wlr_output* out) {
        if (!out || !m_output_layout) return;
        struct wlr_box full_area{};
        wlr_output_layout_get_box(m_output_layout, out, &full_area);
        if (full_area.width <= 0 || full_area.height <= 0) {
            wlr_output_effective_resolution(out, &full_area.width, &full_area.height);
        }
        if (full_area.width <= 0 || full_area.height <= 0) return;

        struct wlr_box usable_area = full_area;

        // Configure TOP before BOTTOM so exclusive zones (top bar, dock) shrink usable_area
        // before LayerBottom desktop surfaces receive their configure bounds.
        const enum zwlr_layer_shell_v1_layer order[] = {
            ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
            ZWLR_LAYER_SHELL_V1_LAYER_TOP,
            ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
            ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
        };

        for (auto layer : order) {
            for (auto* item : m_layer_surfaces) {
                if (!item || !item->layer_surface || !item->scene_layer) continue;
                if (item->layer_surface->output == out && item->layer_surface->current.layer == layer) {
                    wlr_scene_layer_surface_v1_configure(item->scene_layer, &full_area, &usable_area);
                    if (item->layer_surface->surface) {
                        wlr_fractional_scale_v1_notify_scale(item->layer_surface->surface, out->scale);
                    }
                    if (layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY &&
                        item->layer_surface->surface && item->layer_surface->surface->mapped &&
                        item->layer_surface->current.keyboard_interactive ==
                            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE &&
                        item->scene_layer->tree) {
                        wlr_scene_node_raise_to_top(&item->scene_layer->tree->node);
                    }
                }
            }
        }

        recalculate_output_work_area(out);
    }

void WlrootsBackend::recalculate_output_work_area(struct wlr_output* out) {
        if (!out) return;
        WorkArea wa = get_output_work_area(out);
        if (wa.width <= 0 || wa.height <= 0) return;
        const std::string wa_key = out->name ? out->name : "unknown";
        auto& last_wa = m_last_logged_work_areas[wa_key];
        const bool wa_changed = (last_wa.x != wa.x || last_wa.y != wa.y ||
                                 last_wa.width != wa.width || last_wa.height != wa.height);
        if (wa_changed) {
            last_wa = wa;
            log::info("[Output] Recalculating work area for output '{}': {}x{} at ({}, {})",
                      wa_key, wa.width, wa.height, wa.x, wa.y);
        } else {
            log::debug("[Output] Recalculating work area for output '{}': {}x{} at ({}, {})",
                       wa_key, wa.width, wa.height, wa.x, wa.y);
            return;
        }

        for (auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
            struct wlr_output* top_out = get_output_for_toplevel(top.get());
            if (top_out == out) {
                if (is_xdg_surface_initialized(top->toplevel->base) && xdg_shell_version(top->toplevel) >= 4) {
                    wlr_xdg_toplevel_set_bounds(top->toplevel, std::max(100, wa.width), std::max(100, wa.height));
                }
                if (top->is_maximized && !top->is_fullscreen) {
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, top->frame != nullptr);
                    wlr_scene_node_set_position(&top->scene_tree->node, wa.x, wa.y);
                    if (is_xdg_surface_initialized(top->toplevel->base)) {
                        wlr_xdg_toplevel_set_size(top->toplevel, std::max(0, client_wa.width), std::max(0, client_wa.height));
                        wlr_xdg_surface_schedule_configure(top->toplevel->base);
                    }
                    top->state_machine.update_work_area(wa);
                }
            }
        }

        for (auto& xwrap : m_xwayland_surfaces) {
            if (!xwrap || !xwrap->xsurface || !xwrap->scene_tree) continue;
            if (xwrap->is_maximized && !xwrap->is_fullscreen) {
                struct wlr_output* x_out = get_output_for_xwayland(xwrap.get());
                if (!x_out && !m_outputs.empty()) x_out = m_outputs.front()->get_wlr_output();
                if (x_out == out) {
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, xwrap->frame != nullptr);
                    wlr_scene_node_set_position(&xwrap->scene_tree->node, wa.x, wa.y);
                    wlr_xwayland_surface_configure(xwrap->xsurface, wa.x, wa.y, client_wa.width, client_wa.height);
                    if (xwrap->frame) {
                        xwrap->frame->update_geometry(client_wa.width, client_wa.height);
                    }
                    xwrap->state_machine.update_work_area(wa);
                }
            }
        }
        update_xwayland_workareas();
        schedule_workspace_windows_notify();
    }

void WlrootsBackend::handle_new_output(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_output_listener);
        auto* wlr_out = static_cast<struct wlr_output*>(data);
        if (!self || !wlr_out) return;
        const char* out_name = wlr_out->name ? wlr_out->name : "unknown";

        auto output = std::make_unique<TinexusOutput>(wlr_out, self->m_wlr_allocator, self->m_wlr_renderer, self->m_scene);
        if (output->initialize()) {
            struct wlr_output_layout_output* lo = wlr_output_layout_add_auto(self->m_output_layout, wlr_out);

            // CRITICAL: Register this output with the scene graph and link layout positioning.
            struct wlr_scene_output* scene_out = wlr_scene_output_create(self->m_scene, wlr_out);
            if (!scene_out) {
                log::error("[Backend] Failed to create scene output for '{}'", out_name);
            } else {
                if (self->m_scene_output_layout && lo) {
                    wlr_scene_output_layout_add_output(self->m_scene_output_layout, lo, scene_out);
                }
                log::info("[Backend] Scene output registered and layout-linked for '{}'", out_name);
            }

            // Register overlay scene output for composite delegate rendering
            if (self->m_overlay_scene) {
                struct wlr_scene_output* ov_scene_out = wlr_scene_output_create(self->m_overlay_scene, wlr_out);
                if (ov_scene_out && self->m_overlay_scene_layout && lo) {
                    wlr_scene_output_layout_add_output(self->m_overlay_scene_layout, lo, ov_scene_out);
                    log::info("[Backend] Overlay scene output registered for '{}'", out_name);
                }
            }

            output->set_destroy_callback([self](TinexusOutput* dead_out) {
                if (self && !self->m_shutting_down) {
                    self->on_output_destroyed(dead_out);
                }
            });
            output->set_composite_delegate(self);

            self->m_outputs.push_back(std::move(output));
            // Load/migrate saved per-monitor layout profile BEFORE creating initial boot curtains
            // so splash curtains, workspace viewport, and lock cover match the real scale from frame 1.
            {
                const auto cur_prof = self->capture_current_layout_profile();
                if (const auto* saved = self->m_display_store.find_profile(cur_prof.profile_key)) {
                    float canonical_scale = 1.0f;
                    bool found_primary = false;
                    for (const auto& e : saved->entries) {
                        if (e.enabled && e.primary) {
                            canonical_scale = e.scale;
                            found_primary = true;
                            break;
                        }
                    }
                    if (!found_primary) {
                        for (const auto& e : saved->entries) {
                            if (e.enabled) {
                                canonical_scale = e.scale;
                                break;
                            }
                        }
                    }
                    std::string sync_err;
                    if (DisplayConfigStore::sync_legacy_scale_in_settings(
                            DisplayConfigStore::default_legacy_settings_path(), canonical_scale, &sync_err)) {
                        log::info("[DisplayConfig] Healed disagreeing legacy scale in settings.toml to {:.2f}",
                                  canonical_scale);
                    } else if (!sync_err.empty()) {
                        log::error("[DisplayConfig] Failed to heal legacy scale in settings.toml: {}", sync_err);
                        if (TinexusServer::instance()) {
                            TinexusServer::instance()->notify_display_config_result(
                                false, false, 0, false, "Could not sync legacy display scale: " + sync_err);
                        }
                    }
                    self->apply_profile_immediate(*saved);
                    self->update_lock_cover_geometry();
                    self->ensure_splash_curtains();
                    return;
                }
                if (self->m_display_store.empty() && self->m_legacy_display_settings.present &&
                    self->m_outputs.size() == 1) {
                    const auto migrated = self->m_display_store.build_migrated_profile(
                        cur_prof.profile_key, cur_prof.entries, self->m_legacy_display_settings);
                    self->m_display_store.upsert_profile(migrated);
                    std::string save_err;
                    if (!self->m_display_store.save_atomic({}, &save_err)) {
                        log::error("[DisplayConfig] Failed to save migrated displays.toml profile '{}': {}",
                                   migrated.profile_key, save_err);
                        if (TinexusServer::instance()) {
                            TinexusServer::instance()->notify_display_config_result(
                                false, false, 0, false, "Display profile could not be saved: " + save_err);
                        }
                    }
                    self->apply_profile_immediate(migrated);
                    self->update_lock_cover_geometry();
                    self->ensure_splash_curtains();
                    return;
                }
            }
            // Decision 2: always cover hotplugged outputs immediately if locked or under boot curtain.
            self->update_lock_cover_geometry();
            self->ensure_splash_curtains();
            if (self->m_outputs.size() >= 2 && self->m_projection_mode != 0) {
                self->apply_display_projection(self->m_projection_mode, self->m_projection_external);
                return;
            }
            self->update_background_fill();
            self->update_workspace_viewport();
            self->publish_display_telemetry();

            // Reconfigure any layer surfaces onto outputs cleanly using output layout bounds
            for (auto* layer_w : self->m_layer_surfaces) {
                if (!layer_w || !layer_w->layer_surface) continue;
                if (!layer_w->layer_surface->output) {
                    set_layer_surface_output(layer_w, wlr_out);
                }
            }
            self->rearrange_layers(wlr_out);

            // Hotplug geometry & fractional-scale synchronization
            for (const auto& w : self->m_toplevels) {
                if (!w || !w->toplevel || !w->toplevel->base) continue;
                if (w->frame) {
                    int32_t cur_w = w->toplevel->base->current.geometry.width;
                    int32_t cur_h = w->toplevel->base->current.geometry.height;
                    if (cur_w > 0 && cur_h > 0) {
                        w->frame->update_geometry(cur_w, cur_h);
                    }
                }
                if (struct wlr_output* top_out = self->get_output_for_toplevel(w.get())) {
                    if (w->toplevel->base->surface) {
                        wlr_fractional_scale_v1_notify_scale(w->toplevel->base->surface, top_out->scale);
                    }
                }
            }
            for (const auto& xw : self->m_xwayland_surfaces) {
                if (xw && xw->frame && xw->xsurface) {
                    int32_t cur_w = xw->xsurface->width;
                    int32_t cur_h = xw->xsurface->height;
                    if (cur_w > 0 && cur_h > 0) {
                        xw->frame->update_geometry(cur_w, cur_h);
                    }
                }
            }
        } else {
            log::error("[Backend] Failed to initialize TinexusOutput for '{}'", out_name);
        }
    }


void WlrootsBackend::touch_focus_mru(WindowWrapperBase* w) noexcept {
        if (!w) return;
        std::erase(m_focus_mru, w);
        m_focus_mru.insert(m_focus_mru.begin(), w);
    }

void WlrootsBackend::remove_focus_mru(WindowWrapperBase* w) noexcept {
        if (!w) return;
        std::erase(m_focus_mru, w);
        m_show_desktop.remove_window(w->stable_id);
        const uint64_t wid = reinterpret_cast<uint64_t>(w);
        if (m_pending_close_window_id == wid) {
            cancel_pending_close();
        }
        if (tinexus::comp::remove_from_alttab_snapshot(m_alttab_snapshot, m_alttab_index, w) &&
            !m_shutting_down) {
            if (m_alttab_total_eligible > 0) --m_alttab_total_eligible;
            if (m_alttab_snapshot.empty()) {
                m_alttab_total_eligible = 0;
                m_thumb_slow_mode = false;
                cancel_pending_close();
            }
            broadcast_alttab_state(!m_alttab_snapshot.empty());
        }
    }

bool WlrootsBackend::is_window_eligible_for_alttab(WindowWrapperBase* base) const noexcept {
        if (!base) return false;
        auto& ws_mgr = WorkspaceManager::instance();
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) return false;
            if (!w->toplevel->base->surface->mapped || w->is_closing) return false;
            if (w->toplevel->base->surface == m_lock_surface) return false;
            if (has_mapped_live_parent(w)) return false;
            const char* aid = w->toplevel->app_id;
            if (aid && (std::string_view(aid) == "tinexus-launcher" ||
                        std::string_view(aid) == "launcher" ||
                        std::string_view(aid) == tinexus::common::dbus::service::Launcher)) {
                return false;
            }
            const Workspace* ws = ws_mgr.get_workspace(w->workspace_id);
            return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
        }
        if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (!xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped || xw->is_closing) return false;
            const Workspace* ws = ws_mgr.get_workspace(xw->workspace_id);
            return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
        }
        return false;
    }

uint32_t WlrootsBackend::resolve_wrapper_workspace_id(WindowWrapperBase* base) const noexcept {
        if (!base) return 0;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<ToplevelWrapper*>(base)->workspace_id;
        }
        if (base->wrapper_type == WrapperType::Xwayland) {
            return static_cast<XwaylandWrapper*>(base)->workspace_id;
        }
        return 0;
    }

void WlrootsBackend::focus_wrapper_any(WindowWrapperBase* base) noexcept {
        if (!base) return;
        m_in_alttab = true;
        activate_wrapper_common(base);
        m_in_alttab = false;
    }

void WlrootsBackend::activate_wrapper_common(WindowWrapperBase* base) noexcept {
        if (!base) return;
        const uint32_t target_ws = resolve_wrapper_workspace_id(base);
        auto& ws_mgr = WorkspaceManager::instance();
        if (target_ws != 0 && target_ws != ws_mgr.active_workspace_id() && ws_mgr.get_workspace(target_ws)) {
            const bool prev_suppress = m_suppress_workspace_focus_sync;
            m_suppress_workspace_focus_sync = true;
            ws_mgr.switch_workspace(target_ws);
            m_suppress_workspace_focus_sync = prev_suppress;
        }
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            auto* w = static_cast<ToplevelWrapper*>(base);
            if (w->state_machine.state() == WindowState::Minimized) {
                toplevel_set_minimized(w, false);
            }
            focus_toplevel(w);
        } else if (base->wrapper_type == WrapperType::Xwayland) {
            auto* xw = static_cast<XwaylandWrapper*>(base);
            if (xw->state_machine.state() == WindowState::Minimized) {
                xwayland_set_minimized(xw, false);
            }
            focus_xwayland(xw);
        }
    }

void WlrootsBackend::broadcast_alttab_state(bool visible) noexcept {
        update_thumb_timer_state();
        if (!TinexusServer::instance()) return;
        tinexus::ipcd::protocol::AltTabStatePayload pld{};
        pld.visible = (visible && !m_alttab_snapshot.empty() && !m_is_locked) ? 1 : 0;
        const size_t cnt = pld.visible
            ? std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries)
            : 0;
        pld.count = static_cast<uint8_t>(cnt);
        pld.total_count = static_cast<uint8_t>(std::min<uint32_t>(
            std::max<uint32_t>(m_alttab_total_eligible, static_cast<uint32_t>(cnt)), 255u));
        pld.active_index = (cnt > 0) ? static_cast<uint8_t>(std::min(m_alttab_index, cnt - 1)) : 0;

        for (size_t i = 0; i < cnt; ++i) {
            WindowWrapperBase* base = m_alttab_snapshot[i];
            std::string app_id;
            std::string title;
            const uint64_t win_id = reinterpret_cast<uint64_t>(base);
            if (base && base->wrapper_type == WrapperType::NativeToplevel) {
                auto* w = static_cast<ToplevelWrapper*>(base);
                if (w->toplevel) {
                    app_id = w->toplevel->app_id ? get_canonical_app_id(w->toplevel->app_id) : "application-x-executable";
                    title = w->toplevel->title ? w->toplevel->title : app_id;
                }
            } else if (base && base->wrapper_type == WrapperType::Xwayland) {
                auto* xw = static_cast<XwaylandWrapper*>(base);
                if (xw->xsurface) {
                    const char* cls = xw->xsurface->c_class ? xw->xsurface->c_class : "";
                    app_id = *cls ? get_canonical_app_id(cls) : "xwayland";
                    title = xw->xsurface->title ? xw->xsurface->title : app_id;
                }
            }
            if (app_id.empty()) app_id = "application-x-executable";
            if (title.empty()) title = app_id;
            pld.entries[i].window_id = win_id;
            pld.entries[i].thumb_rev = get_thumb_rev(win_id);
            std::strncpy(pld.entries[i].app_id, app_id.c_str(), sizeof(pld.entries[i].app_id) - 1);
            std::strncpy(pld.entries[i].title, title.c_str(), sizeof(pld.entries[i].title) - 1);
        }
        log::info("[AltTab-Comp] broadcast visible={} count={} active_index={} locked={} snapshot_size={}",
                  static_cast<int>(pld.visible), static_cast<int>(pld.count),
                  static_cast<int>(pld.active_index), m_is_locked, m_alttab_snapshot.size());
        TinexusServer::instance()->notify_alttab_state(pld);
    }

void WlrootsBackend::cycle_focus(bool reverse) noexcept {
        if (m_is_locked) {
            cancel_pending_close();
            m_thumb_slow_mode = false;
            m_alttab_snapshot.clear();
            m_alttab_index = 0;
            m_alttab_total_eligible = 0;
            broadcast_alttab_state(false);
            return;
        }

        if (m_alttab_snapshot.empty()) {
            m_thumb_slow_mode = false;
            uint32_t total_eligible = 0;
            for (WindowWrapperBase* w : m_focus_mru) {
                if (is_window_eligible_for_alttab(w)) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(w);
                    }
                }
            }
            for (const auto& w : m_toplevels) {
                if (w && is_window_eligible_for_alttab(w.get()) &&
                    std::find(m_alttab_snapshot.begin(), m_alttab_snapshot.end(), w.get()) == m_alttab_snapshot.end()) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(w.get());
                    }
                }
            }
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && is_window_eligible_for_alttab(xw.get()) &&
                    std::find(m_alttab_snapshot.begin(), m_alttab_snapshot.end(), xw.get()) == m_alttab_snapshot.end()) {
                    ++total_eligible;
                    if (m_alttab_snapshot.size() < tinexus::ipcd::protocol::kMaxAltTabEntries) {
                        m_alttab_snapshot.push_back(xw.get());
                    }
                }
            }
            m_alttab_total_eligible = total_eligible;
            m_alttab_index = 0;
        }

        if (m_alttab_snapshot.empty()) {
            m_alttab_total_eligible = 0;
            broadcast_alttab_state(false);
            return;
        }

        {
            tinexus::ipcd::protocol::AltTabThumbRevsPayload init_revs{};
            capture_alttab_thumbnails_budgeted(init_revs);
        }

        if (m_alttab_snapshot.size() == 1) {
            m_alttab_index = 0;
            broadcast_alttab_state(true);
            update_thumb_timer_state();
            return;
        }

        const size_t cnt = m_alttab_snapshot.size();
        if (reverse) {
            m_alttab_index = (m_alttab_index == 0) ? (cnt - 1) : (m_alttab_index - 1);
        } else {
            m_alttab_index = (m_alttab_index + 1) % cnt;
        }
        // Keep focus & MRU untouched until Alt is released or HUD tile clicked so
        // mid-hold focus/restacking/workspace events cannot corrupt m_alttab_snapshot.
        broadcast_alttab_state(true);
        update_thumb_timer_state();
    }

void WlrootsBackend::select_alttab_index(uint8_t index, bool commit) noexcept {
        if (m_is_locked || m_alttab_snapshot.empty()) {
            if (commit) {
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                broadcast_alttab_state(false);
            }
            return;
        }
        const size_t cnt = std::min<size_t>(m_alttab_snapshot.size(), tinexus::ipcd::protocol::kMaxAltTabEntries);
        const size_t idx = std::min<size_t>(index, cnt - 1);
        m_alttab_index = idx;
        if (!commit) {
            broadcast_alttab_state(true);
            return;
        }
        WindowWrapperBase* chosen = m_alttab_snapshot[idx];
        cancel_pending_close();
        m_thumb_slow_mode = false;
        m_alttab_snapshot.clear();
        m_alttab_index = 0;
        m_alttab_total_eligible = 0;
        broadcast_alttab_state(false);
        focus_wrapper_any(chosen);
        touch_focus_mru(chosen);
    }

void WlrootsBackend::focus_xwayland(XwaylandWrapper* wrapper) {
        if (m_is_locked) {
            return;
        }
        if (m_active_toplevel != nullptr) {
            if (m_active_toplevel->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_toplevel->foreign_handle, false);
            }
            if (m_active_toplevel->toplevel && is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
            }
            if (m_active_toplevel->frame && m_active_toplevel->toplevel) {
                TinexusDecorationManager::instance().set_toplevel_active(m_active_toplevel->toplevel, false);
            }
            m_active_toplevel = nullptr;
        }
        for (auto& xw : m_xwayland_surfaces) {
            if (xw.get() != wrapper && xw->xsurface) {
                if (xw->foreign_handle) {
                    wlr_foreign_toplevel_handle_v1_set_activated(xw->foreign_handle, false);
                }
                wlr_xwayland_surface_activate(xw->xsurface, false);
                if (xw->frame) {
                    xw->frame->set_active(false);
                }
            }
        }
        m_active_xwayland = wrapper;
        if (wrapper) {
            if (!m_in_alttab) {
                const bool had_alttab = !m_alttab_snapshot.empty();
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                if (had_alttab) broadcast_alttab_state(false);
                touch_focus_mru(wrapper);
            }
        }
        if (wrapper && wrapper->xsurface) {
            log::info("[XWayland] Focus X11 window class='{}' title='{}'",
                      wrapper->xsurface->c_class ? wrapper->xsurface->c_class : "unknown",
                      wrapper->xsurface->title ? wrapper->xsurface->title : "untitled");
            if (wrapper->scene_tree) {
                const uint64_t xw_id = reinterpret_cast<uint64_t>(wrapper);
                auto git = m_active_diffusions.find(xw_id);
                if (git != m_active_diffusions.end() && git->second && git->second->diffusion_tree) {
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                    wlr_scene_node_raise_to_top(&git->second->diffusion_tree->node);
                } else if (has_pending_max_diffusion(xw_id)) {
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                } else {
                    wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
                    wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                }
                raise_active_detached_diffusions();
            }
            if (wrapper->frame) {
                wrapper->frame->set_active(true);
            }
            wlr_xwayland_surface_activate(wrapper->xsurface, true);
            wlr_xwayland_surface_restack(wrapper->xsurface, nullptr, XCB_STACK_MODE_ABOVE);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, true);
            }
            if (wrapper->xsurface->surface) {
                FocusManager::instance().set_keyboard_focus(wrapper->xsurface->surface);
            }
            std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
            std::string title_str = wrapper->xsurface->title ? wrapper->xsurface->title : app_id_str;
            if (TinexusServer::instance()) {
                if (!app_id_str.empty()) {
                    TinexusServer::instance()->notify_app_focus_changed(app_id_str, 1);
                }
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            }
        } else {
            FocusManager::instance().set_keyboard_focus(nullptr);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_focused_window("", "", false, false);
            }
        }
    }

void WlrootsBackend::xwayland_set_minimized(XwaylandWrapper* wrapper, bool minimized,
                                bool focus_on_restore,
                                bool from_show_desktop,
                                bool suppress_fallback_focus) {
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
        int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        const int32_t total_w = cur_w + (wrapper->frame ? 2 : 0);
        const int32_t total_h = cur_h + (wrapper->frame ? 30 : 0);
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (minimized) {
            if (wrapper->state_machine.state() == WindowState::Minimized) return;
            capture_window_thumbnail(wrapper, true);
            if (wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = cur_w;
                wrapper->saved_height = cur_h;
                wrapper->state_machine.update_floating_geometry(
                    wrapper->saved_x, wrapper->saved_y, cur_w, cur_h);
            }
            const int32_t start_x = wrapper->scene_tree->node.x;
            const int32_t start_y = wrapper->scene_tree->node.y;
            const bool started_diffusion = try_start_tray_diffusion_for_xwayland(
                wrapper, app_id_str, true, start_x, start_y);
            if (!started_diffusion) {
                AnimationManager::instance().cancel_animation(anim_id);
                cleanup_diffusion_state(anim_id, false);
            }
            wrapper->state_machine.request_minimize();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, false);
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, true);
            }
            wlr_xwayland_surface_set_minimized(wrapper->xsurface, true);
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_minimized(app_id_str);

            if (!started_diffusion) {
                constexpr double kEndScale = 0.88;
                const int32_t end_x = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kEndScale) * 0.5));
                const int32_t end_y = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kEndScale) * 0.5));

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Minimize,
                    .curve = AnimationCurve::EaseInCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {end_x, end_y, total_w, total_h},
                    .start_opacity = 1.0,
                    .target_opacity = 0.0,
                    .start_scale = 1.0,
                    .target_scale = kEndScale,
                    .use_spring = false,
                    .on_step = [wrapper, start_x, start_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, start_x, start_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (m_active_xwayland == wrapper) {
                m_active_xwayland = nullptr;
                if (!suppress_fallback_focus) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                }
            }
        } else {
            if (wrapper->state_machine.state() != WindowState::Minimized) return;
            if (!from_show_desktop) {
                m_show_desktop.remove_window(wrapper->stable_id);
            }
            const auto& cg = wrapper->state_machine.geometry().current_geom;
            const int32_t rest_x = (cg.width > 0 && cg.height > 0) ? cg.x : wrapper->scene_tree->node.x;
            const int32_t rest_y = (cg.width > 0 && cg.height > 0) ? cg.y : wrapper->scene_tree->node.y;

            const bool started_diffusion = try_start_tray_diffusion_for_xwayland(
                wrapper, app_id_str, false, rest_x, rest_y);

            wrapper->state_machine.request_restore();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, false);
            }
            wlr_xwayland_surface_set_minimized(wrapper->xsurface, false);
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);

            if (!started_diffusion) {
                constexpr double kStartScale = 0.88;
                const int32_t start_x = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t start_y = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));

                wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;
                wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Restore,
                    .curve = AnimationCurve::EaseOutCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {rest_x, rest_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = false,
                    .on_step = [wrapper, rest_x, rest_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, rest_x, rest_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, rest_x, rest_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (focus_on_restore) {
                focus_xwayland(wrapper);
            } else if (wrapper->scene_tree) {
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
                wlr_xwayland_surface_restack(wrapper->xsurface, nullptr, XCB_STACK_MODE_ABOVE);
            }
        }
    }

void WlrootsBackend::set_layer_surfaces_enabled(bool enabled) {
        int count = 0;
        for (auto* wrapper : m_layer_surfaces) {
            if (wrapper && wrapper->layer_surface && wrapper->scene_layer && wrapper->scene_layer->tree) {
                if (!enabled && wrapper->layer_surface->surface == m_lock_surface) {
                    continue; // Never disable the lock surface itself!
                }
                if (enabled && (!wrapper->layer_surface->surface || !wrapper->layer_surface->surface->mapped)) {
                    continue; // Do not re-enable unmapped overlays (e.g. hidden RestInTray or closed popups)
                }
                wlr_scene_node_set_enabled(&wrapper->scene_layer->tree->node, enabled);
                count++;
            }
        }
        log::info("[LockState] {} {} layer-shell surfaces", 
            enabled ? "Restoring" : "Hiding", count);
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_wrapper_for_xdg_toplevel(const struct wlr_xdg_toplevel* t) const noexcept {
        if (!t) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel == t) return w.get();
        }
        return nullptr;
    }

bool WlrootsBackend::is_toplevel_mapped_live(const ToplevelWrapper* w) noexcept {
        return w && !w->is_closing &&
               w->state_machine.state() != WindowState::Closing &&
               w->toplevel && w->toplevel->base &&
               w->toplevel->base->surface &&
               w->toplevel->base->surface->mapped &&
               w->scene_tree != nullptr;
    }

bool WlrootsBackend::is_toplevel_modal(const ToplevelWrapper* w) noexcept {
        if (!w || !w->toplevel) return false;
        if (w->dialog) return w->dialog->modal;
        struct wlr_xdg_dialog_v1* d = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(w->toplevel);
        return d && d->modal;
    }

bool WlrootsBackend::has_mapped_live_parent(const ToplevelWrapper* w) const noexcept {
        if (!w || !w->toplevel || !w->toplevel->parent) return false;
        ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(w->toplevel->parent);
        if (!is_toplevel_mapped_live(p)) return false;
        const Workspace* ws = WorkspaceManager::instance().get_workspace(p->workspace_id);
        return ws != nullptr && (ws->kind == WorkspaceKind::Desktop || ws->kind == WorkspaceKind::Fullscreen);
    }

std::vector<WlrootsBackend::ToplevelWrapper*> WlrootsBackend::collect_descendants(const ToplevelWrapper* root,
                                                      bool modal_only,
                                                      bool include_minimized) const {
        std::vector<ToplevelWrapper*> out;
        if (!root || !root->toplevel) return out;
        std::vector<const ToplevelWrapper*> visited{root};
        std::vector<const ToplevelWrapper*> queue{root};
        size_t qi = 0;
        while (qi < queue.size()) {
            const ToplevelWrapper* cur = queue[qi++];
            for (const auto& cand : m_toplevels) {
                ToplevelWrapper* child = cand.get();
                if (!child || !child->toplevel || child->toplevel->parent != cur->toplevel) continue;
                if (std::find(visited.begin(), visited.end(), child) != visited.end()) continue;
                visited.push_back(child);
                queue.push_back(child);
                if (!is_toplevel_mapped_live(child)) continue;
                if (!include_minimized && child->state_machine.state() == WindowState::Minimized) continue;
                if (modal_only && !is_toplevel_modal(child)) continue;
                out.push_back(child);
            }
        }
        return out;
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_blocking_modal_descendant(const ToplevelWrapper* root) const {
        auto modals = collect_descendants(root, true, false);
        if (modals.empty()) return nullptr;
        // Prefer the most recently focused modal dialog.
        for (WindowWrapperBase* mru : m_focus_mru) {
            if (!mru || mru->wrapper_type != WrapperType::NativeToplevel) continue;
            auto* w = static_cast<ToplevelWrapper*>(mru);
            if (std::find(modals.begin(), modals.end(), w) != modals.end()) return w;
        }
        return modals.back();
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_root_ancestor(ToplevelWrapper* w) const noexcept {
        if (!w || !w->toplevel) return w;
        std::vector<ToplevelWrapper*> seen{w};
        ToplevelWrapper* cur = w;
        while (cur && cur->toplevel && cur->toplevel->parent) {
            ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(cur->toplevel->parent);
            if (!p || !is_toplevel_mapped_live(p)) break;
            if (std::find(seen.begin(), seen.end(), p) != seen.end()) break;
            seen.push_back(p);
            cur = p;
        }
        return cur;
    }

void WlrootsBackend::raise_active_detached_diffusions() noexcept {
        for (const auto& [id, st] : m_active_diffusions) {
            (void)id;
            if (st && st->diffusion_tree && (st->real_scene_tree == nullptr || st->is_close)) {
                wlr_scene_node_raise_to_top(&st->diffusion_tree->node);
            }
        }
    }

void WlrootsBackend::raise_family_above(ToplevelWrapper* anchor) {
        if (!anchor || !anchor->scene_tree) return;
        ToplevelWrapper* root = find_root_ancestor(anchor);
        if (!root || !root->scene_tree) root = anchor;
        auto raise_respecting_diffusion = [this](ToplevelWrapper* w) {
            if (!w || !w->scene_tree) return;
            const uint64_t wid = reinterpret_cast<uint64_t>(w);
            auto git = m_active_diffusions.find(wid);
            if (git != m_active_diffusions.end() && git->second && git->second->diffusion_tree) {
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
                wlr_scene_node_raise_to_top(&git->second->diffusion_tree->node);
            } else if (has_pending_max_diffusion(wid)) {
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
            } else {
                wlr_scene_node_set_enabled(&w->scene_tree->node, true);
                wlr_scene_node_raise_to_top(&w->scene_tree->node);
            }
        };
        if (root->state_machine.state() != WindowState::Minimized) {
            raise_respecting_diffusion(root);
        }
        auto all = collect_descendants(root, false, false);
        // Non-modal children stay above parent; modal dialogs always stay topmost in the family.
        for (ToplevelWrapper* c : all) {
            if (c != anchor && !is_toplevel_modal(c) && c->scene_tree) {
                raise_respecting_diffusion(c);
            }
        }
        if (anchor != root && !is_toplevel_modal(anchor) && anchor->scene_tree &&
            anchor->state_machine.state() != WindowState::Minimized) {
            raise_respecting_diffusion(anchor);
        }
        for (ToplevelWrapper* c : all) {
            if (is_toplevel_modal(c) && c->scene_tree) {
                raise_respecting_diffusion(c);
            }
        }
        raise_active_detached_diffusions();
    }

void WlrootsBackend::detach_xdg_dialog(ToplevelWrapper* w) noexcept {
        if (!w) return;
        if (w->dialog_set_modal.link.next) {
            wl_list_remove(&w->dialog_set_modal.link);
            w->dialog_set_modal.link.next = nullptr;
        }
        if (w->dialog_destroy.link.next) {
            wl_list_remove(&w->dialog_destroy.link);
            w->dialog_destroy.link.next = nullptr;
        }
        w->dialog = nullptr;
    }

void WlrootsBackend::attach_xdg_dialog(ToplevelWrapper* w, struct wlr_xdg_dialog_v1* dlg) noexcept {
        if (!w || !dlg) return;
        if (w->dialog == dlg) return;
        detach_xdg_dialog(w);
        w->dialog = dlg;

        w->dialog_set_modal.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* tw = wl_container_of(l, tw, dialog_set_modal);
            if (!tw || !tw->backend || !tw->dialog) return;
            log::info("[XDGDialog] set_modal={} app_id='{}' has_parent={} mapped={}",
                      tw->dialog->modal,
                      (tw->toplevel && tw->toplevel->app_id) ? tw->toplevel->app_id : "unknown",
                      (tw->toplevel && tw->toplevel->parent != nullptr),
                      is_toplevel_mapped_live(tw));
            if (tw->dialog->modal && is_toplevel_mapped_live(tw)) {
                tw->backend->raise_family_above(tw);
                if (tw->toplevel && tw->toplevel->parent) {
                    ToplevelWrapper* parent = tw->backend->find_wrapper_for_xdg_toplevel(tw->toplevel->parent);
                    if (parent && tw->backend->m_active_toplevel == parent) {
                        tw->backend->focus_toplevel(tw);
                    }
                }
            }
        };
        wl_signal_add(&dlg->events.set_modal, &w->dialog_set_modal);

        w->dialog_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            ToplevelWrapper* tw = wl_container_of(l, tw, dialog_destroy);
            if (!tw) return;
            detach_xdg_dialog(tw);
        };
        wl_signal_add(&dlg->events.destroy, &w->dialog_destroy);
    }

void WlrootsBackend::handle_xdg_new_dialog(struct wl_listener* l, void* data) {
        WlrootsBackend* self = wl_container_of(l, self, m_xdg_new_dialog);
        auto* dlg = static_cast<struct wlr_xdg_dialog_v1*>(data);
        if (!self || !dlg || !dlg->xdg_toplevel) return;
        ToplevelWrapper* w = self->find_wrapper_for_xdg_toplevel(dlg->xdg_toplevel);
        if (!w) return;
        self->attach_xdg_dialog(w, dlg);
        log::info("[XDGDialog] Attached xdg_dialog_v1 (modal={}) to app_id='{}'",
                  dlg->modal, (w->toplevel && w->toplevel->app_id) ? w->toplevel->app_id : "unknown");
        if (dlg->modal && is_toplevel_mapped_live(w)) {
            self->raise_family_above(w);
        }
    }

void WlrootsBackend::focus_toplevel(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->surface) {
            if (m_active_toplevel != nullptr) {
                if (m_active_toplevel->toplevel && is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
                }
                m_active_toplevel = nullptr;
            }
            FocusManager::instance().set_keyboard_focus(nullptr);
            return;
        }

        // If a mapped modal dialog is open for this window, redirect focus to it instead of
        // letting the parent steal focus or rise above its modal dialog.
        if (ToplevelWrapper* blocking = find_blocking_modal_descendant(wrapper)) {
            if (blocking != wrapper) {
                wrapper = blocking;
            }
        }

        if (m_is_locked) {
            // When locked, ONLY the lock surface pointer is permitted to receive focus
            if (m_lock_surface == nullptr || wrapper->toplevel->base->surface != m_lock_surface) {
                return;
            }
        }
        if (wrapper->state_machine.state() == WindowState::Minimized) {
            wrapper->state_machine.request_restore();
            if (wrapper->scene_tree) {
                wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
            }
            log::info("[Window] Restored minimized window upon focus");
            std::string app_id_str = (wrapper->toplevel && wrapper->toplevel->app_id) ? wrapper->toplevel->app_id : "";
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);
        }
        if (m_active_toplevel != nullptr && m_active_toplevel != wrapper) {
            if (m_active_toplevel->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_toplevel->foreign_handle, false);
            }
            if (m_active_toplevel->toplevel) {
                if (is_xdg_surface_initialized(m_active_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_activated(m_active_toplevel->toplevel, false);
                }
                if (m_active_toplevel->frame) {
                    TinexusDecorationManager::instance().set_toplevel_active(m_active_toplevel->toplevel, false);
                }
            }
        }
        if (m_active_xwayland != nullptr) {
            if (m_active_xwayland->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(m_active_xwayland->foreign_handle, false);
            }
            if (m_active_xwayland->xsurface) {
                wlr_xwayland_surface_activate(m_active_xwayland->xsurface, false);
            }
            if (m_active_xwayland->frame) {
                m_active_xwayland->frame->set_active(false);
            }
            m_active_xwayland = nullptr;
        }
        m_active_toplevel = wrapper;
        if (wrapper) {
            if (!m_in_alttab) {
                const bool had_alttab = !m_alttab_snapshot.empty();
                cancel_pending_close();
                m_thumb_slow_mode = false;
                m_alttab_snapshot.clear();
                m_alttab_index = 0;
                m_alttab_total_eligible = 0;
                if (had_alttab) broadcast_alttab_state(false);
                touch_focus_mru(wrapper);
            }
        }
        log::info("[Window] Focus window app_id='{}' title='{}'",
                  wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                  wrapper->toplevel->title ? wrapper->toplevel->title : "untitled");
        if (wrapper->scene_tree) {
            raise_family_above(wrapper);
        }
        if (is_xdg_surface_initialized(wrapper->toplevel->base)) {
            wlr_xdg_toplevel_set_activated(wrapper->toplevel, true);
        }
        if (wrapper->frame && wrapper->toplevel) {
            TinexusDecorationManager::instance().set_toplevel_active(wrapper->toplevel, true);
        }
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, true);
        }
        FocusManager::instance().set_keyboard_focus(wrapper->toplevel->base->surface);

        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        std::string title_str = wrapper->toplevel->title ? wrapper->toplevel->title : app_id_str;
        if (TinexusServer::instance()) {
            if (!app_id_str.empty()) {
                TinexusServer::instance()->notify_app_focus_changed(app_id_str, 1);
            }
            TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
        }
    }

bool WlrootsBackend::wrapper_matches_app_id(const WindowWrapperBase* base,
                                const std::string& app_id) const noexcept {
        if (!base) return false;
        auto& resolver = tinexus::common::DesktopEntryResolver::instance();
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            const auto* w = static_cast<const ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->app_id || w->is_closing) return false;
            return resolver.matches_app_id_exact(app_id, w->toplevel->app_id);
        }
        const auto* xw = static_cast<const XwaylandWrapper*>(base);
        if (!xw->xsurface || !xw->xsurface->c_class || xw->is_closing) return false;
        return resolver.matches_app_id_exact(app_id, xw->xsurface->c_class);
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_best_window_by_app_id(const std::string& app_id) const noexcept {
        if (app_id.empty()) return nullptr;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();

        // 1. Most recently used matching window on the active workspace
        for (WindowWrapperBase* w : m_focus_mru) {
            if (wrapper_matches_app_id(w, app_id) &&
                resolve_wrapper_workspace_id(w) == active_ws) {
                return w;
            }
        }
        // 2. Most recently used matching window on any workspace
        for (WindowWrapperBase* w : m_focus_mru) {
            if (wrapper_matches_app_id(w, app_id)) {
                return w;
            }
        }
        // 3. Fallback scan if a mapped window has not entered MRU yet
        for (const auto& w : m_toplevels) {
            if (wrapper_matches_app_id(w.get(), app_id) &&
                resolve_wrapper_workspace_id(w.get()) == active_ws) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (wrapper_matches_app_id(xw.get(), app_id) &&
                resolve_wrapper_workspace_id(xw.get()) == active_ws) {
                return xw.get();
            }
        }
        for (const auto& w : m_toplevels) {
            if (wrapper_matches_app_id(w.get(), app_id)) {
                return w.get();
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (wrapper_matches_app_id(xw.get(), app_id)) {
                return xw.get();
            }
        }
        return nullptr;
    }

void WlrootsBackend::focus_app(const std::string& app_id) noexcept {
        if (WindowWrapperBase* target = find_best_window_by_app_id(app_id)) {
            activate_wrapper_common(target);
        }
    }

bool WlrootsBackend::has_app(const std::string& app_id) const noexcept {
        return find_best_window_by_app_id(app_id) != nullptr;
    }

bool WlrootsBackend::restore_window_by_app_id(const std::string& app_id) noexcept {
        WindowWrapperBase* target = find_best_window_by_app_id(app_id);
        if (!target) return false;
        activate_wrapper_common(target);
        return true;
    }

WlrootsBackend::WindowWrapperBase* WlrootsBackend::find_window_by_stable_id(uint64_t id) const noexcept {
        if (id == 0) return nullptr;
        for (const auto& w : m_toplevels) {
            if (w && w->stable_id == id && !w->is_closing) return w.get();
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (xw && xw->stable_id == id && !xw->is_closing) return xw.get();
        }
        return nullptr;
    }

bool WlrootsBackend::is_wrapper_minimized(const WindowWrapperBase* base) noexcept {
        if (!base) return true;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<const ToplevelWrapper*>(base)->state_machine.state() == WindowState::Minimized;
        }
        return static_cast<const XwaylandWrapper*>(base)->state_machine.state() == WindowState::Minimized;
    }

bool WlrootsBackend::is_wrapper_fullscreen(const WindowWrapperBase* base) noexcept {
        if (!base) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            return static_cast<const ToplevelWrapper*>(base)->is_fullscreen;
        }
        return static_cast<const XwaylandWrapper*>(base)->is_fullscreen;
    }

bool WlrootsBackend::is_wrapper_mapped_and_eligible(WindowWrapperBase* base, uint32_t active_ws) const noexcept {
        if (!base) return false;
        if (resolve_wrapper_workspace_id(base) != active_ws) return false;
        if (base->wrapper_type == WrapperType::NativeToplevel) {
            const auto* w = static_cast<const ToplevelWrapper*>(base);
            if (!w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped || w->is_closing) return false;
            return w->state_machine.state() != WindowState::Minimized;
        }
        const auto* xw = static_cast<const XwaylandWrapper*>(base);
        if (!xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped || xw->is_closing) return false;
        return xw->state_machine.state() != WindowState::Minimized;
    }

void WlrootsBackend::show_desktop_minimize() noexcept {
        if (m_is_locked || m_shell_appgrid_blur_active || !m_alttab_snapshot.empty()) return;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();

        std::vector<WindowWrapperBase*> bottom_to_top;
        auto push_unique = [&](WindowWrapperBase* w) {
            if (std::find(bottom_to_top.begin(), bottom_to_top.end(), w) == bottom_to_top.end()) {
                bottom_to_top.push_back(w);
            }
        };
        // Non-MRU mapped windows first (lowest), then reverse MRU (oldest -> most recent).
        for (const auto& w : m_toplevels) {
            if (is_wrapper_mapped_and_eligible(w.get(), active_ws) &&
                std::find(m_focus_mru.begin(), m_focus_mru.end(), w.get()) == m_focus_mru.end()) {
                push_unique(w.get());
            }
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (is_wrapper_mapped_and_eligible(xw.get(), active_ws) &&
                std::find(m_focus_mru.begin(), m_focus_mru.end(), xw.get()) == m_focus_mru.end()) {
                push_unique(xw.get());
            }
        }
        for (auto it = m_focus_mru.rbegin(); it != m_focus_mru.rend(); ++it) {
            if (is_wrapper_mapped_and_eligible(*it, active_ws)) {
                push_unique(*it);
            }
        }
        if (bottom_to_top.empty()) {
            return;
        }

        uint64_t focused_id = 0;
        if (m_active_toplevel && is_wrapper_mapped_and_eligible(m_active_toplevel, active_ws)) {
            focused_id = m_active_toplevel->stable_id;
        } else if (m_active_xwayland && is_wrapper_mapped_and_eligible(m_active_xwayland, active_ws)) {
            focused_id = m_active_xwayland->stable_id;
        }

        std::vector<tinexus::comp::ShowDesktopEntry> batch;
        batch.reserve(bottom_to_top.size());
        for (WindowWrapperBase* w : bottom_to_top) {
            batch.push_back({w->stable_id, is_wrapper_fullscreen(w)});
        }
        m_show_desktop.add_minimized(active_ws, batch, focused_id);

        for (WindowWrapperBase* w : bottom_to_top) {
            if (w->wrapper_type == WrapperType::NativeToplevel) {
                toplevel_set_minimized(static_cast<ToplevelWrapper*>(w), true, true, false, true);
            } else {
                xwayland_set_minimized(static_cast<XwaylandWrapper*>(w), true, false, false, true);
            }
        }
        FocusManager::instance().set_keyboard_focus(nullptr);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_focused_window("", "", false, false);
        }
        log::info("[Gesture] Show desktop: minimized {} window(s) on workspace {}", batch.size(), active_ws);
    }

void WlrootsBackend::show_desktop_restore() noexcept {
        if (m_is_locked || m_shell_appgrid_blur_active || !m_alttab_snapshot.empty()) return;
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        auto plan = m_show_desktop.take_restore_plan(active_ws);
        if (plan.entries.empty()) {
            return;
        }

        // Preserve any new window that is currently focused & non-minimized on this workspace.
        WindowWrapperBase* keep_on_top = nullptr;
        if (m_active_toplevel && is_wrapper_mapped_and_eligible(m_active_toplevel, active_ws)) {
            keep_on_top = m_active_toplevel;
        } else if (m_active_xwayland && is_wrapper_mapped_and_eligible(m_active_xwayland, active_ws)) {
            keep_on_top = m_active_xwayland;
        }
        if (keep_on_top) {
            const uint64_t keep_id = keep_on_top->stable_id;
            const bool was_in_plan = std::any_of(
                plan.entries.begin(), plan.entries.end(),
                [&](const auto& e) { return e.window_id == keep_id; });
            if (was_in_plan) keep_on_top = nullptr;
        }

        WindowWrapperBase* last_restored = nullptr;
        WindowWrapperBase* preferred_restored = nullptr;

        for (const auto& entry : plan.entries) {
            WindowWrapperBase* w = find_window_by_stable_id(entry.window_id);
            if (!w || !is_wrapper_minimized(w)) continue;
            if (w->wrapper_type == WrapperType::NativeToplevel) {
                auto* tw = static_cast<ToplevelWrapper*>(w);
                toplevel_set_minimized(tw, false, true, false, true);
                if (entry.was_fullscreen && !tw->is_fullscreen) {
                    toplevel_set_fullscreen(tw, true);
                }
            } else {
                auto* xw = static_cast<XwaylandWrapper*>(w);
                xwayland_set_minimized(xw, false, false, true);
                if (entry.was_fullscreen && !xw->is_fullscreen) {
                    xwayland_set_fullscreen(xw, true);
                }
            }
            last_restored = w;
            if (w->stable_id == plan.preferred_focus_id) {
                preferred_restored = w;
            }
        }

        if (keep_on_top) {
            // Keep the newly opened window strictly on top and focused.
            if (keep_on_top->wrapper_type == WrapperType::NativeToplevel) {
                focus_toplevel(static_cast<ToplevelWrapper*>(keep_on_top));
            } else {
                focus_xwayland(static_cast<XwaylandWrapper*>(keep_on_top));
            }
        } else if (WindowWrapperBase* target = preferred_restored ? preferred_restored : last_restored) {
            if (target->wrapper_type == WrapperType::NativeToplevel) {
                focus_toplevel(static_cast<ToplevelWrapper*>(target));
            } else {
                focus_xwayland(static_cast<XwaylandWrapper*>(target));
            }
        }
        log::info("[Gesture] Restore desktop: processed {} window(s) on workspace {} (keep_new_top={})",
                  plan.entries.size(), active_ws, keep_on_top != nullptr);
    }

bool WlrootsBackend::minimize_window_by_app_id(const std::string& app_id) noexcept {
        std::string canonical = get_canonical_app_id(app_id);
        for (const auto& w : m_toplevels) {
            if (w->toplevel && w->toplevel->app_id &&
                (std::string(w->toplevel->app_id) == app_id ||
                 get_canonical_app_id(w->toplevel->app_id) == canonical)) {
                if (w->state_machine.state() != WindowState::Minimized) {
                    toplevel_set_minimized(w.get(), true);
                }
                return true;
            }
        }
        for (const auto& w : m_xwayland_surfaces) {
            if (w->xsurface && w->xsurface->c_class &&
                (std::string(w->xsurface->c_class) == app_id ||
                 get_canonical_app_id(w->xsurface->c_class) == canonical)) {
                if (w->state_machine.state() != WindowState::Minimized) {
                    xwayland_set_minimized(w.get(), true);
                }
                return true;
            }
        }
        return false;
    }

void WlrootsBackend::fill_workspace_windows_payload(tinexus::ipcd::protocol::WorkspaceWindowsPayload& out) const noexcept {
        out = tinexus::ipcd::protocol::WorkspaceWindowsPayload{};
        auto& ws_mgr = WorkspaceManager::instance();
        out.active_workspace_id = ws_mgr.active_workspace_id();

        int32_t ref_w = 1920;
        int32_t ref_h = 1080;
        if (!m_outputs.empty() && m_outputs.front() && m_outputs.front()->get_wlr_output()) {
            OutputGeometry og = get_output_geometry(m_outputs.front()->get_wlr_output());
            if (og.logical_width > 0 && og.logical_height > 0) {
                ref_w = og.logical_width;
                ref_h = og.logical_height;
            }
        }
        out.output_width = ref_w;
        out.output_height = ref_h;

        auto append_entry = [&](uint64_t win_id, uint32_t ws_id, int32_t wx, int32_t wy,
                                int32_t ww, int32_t wh, bool focused, bool minimized, bool fullscreen,
                                bool maximized, bool has_ssd,
                                const std::string& app_id, const std::string& title) {
            if (out.count >= 24) return;
            auto& ent = out.entries[out.count++];
            ent = tinexus::ipcd::protocol::WorkspaceWindowEntry{};
            ent.window_id = win_id;
            ent.workspace_id = ws_id;
            ent.x = wx;
            ent.y = wy;
            ent.width = std::max<int32_t>(120, ww);
            ent.height = std::max<int32_t>(80, wh);
            ent.thumb_rev = get_thumb_rev(win_id);
            ent.is_focused = focused ? 1 : 0;
            ent.is_minimized = minimized ? 1 : 0;
            ent.is_fullscreen = fullscreen ? 1 : 0;
            ent.reserved = (maximized ? tinexus::ipcd::protocol::kWsWinFlagMaximized : 0u) |
                           (has_ssd   ? tinexus::ipcd::protocol::kWsWinFlagHasSsd   : 0u);
            if (!app_id.empty()) {
                std::strncpy(ent.app_id, app_id.c_str(), sizeof(ent.app_id) - 1);
            }
            if (!title.empty()) {
                std::strncpy(ent.title, title.c_str(), sizeof(ent.title) - 1);
            }
        };

        auto is_excluded_workspace_window = [](const char* raw_aid, const char* raw_ttl) -> bool {
            auto is_excluded_token = [](const char* raw) -> bool {
                if (!raw || !raw[0]) return false;
                const std::string low = tinexus::common::desktop::strip_desktop_suffix(
                    tinexus::common::desktop::to_lower(tinexus::common::desktop::trim_sv(raw)));
                return low == "tinexus-launcher" ||
                       low == "launcher" ||
                       low == "io.tinexus.shell.launcher" ||
                       low == "tinexus-dock" ||
                       low == "dock" ||
                       low == "io.tinexus.shell.dock" ||
                       low == "restintray" ||
                       low == "restintraywindow" ||
                       low == "restintraypopupwindow" ||
                       low == "tinexus-shell" ||
                       low == "io.tinexus.shell" ||
                       low == "io.tinexus.shell.topbar" ||
                       low == "tinexus-polkit-agent";
            };
            return is_excluded_token(raw_aid) || is_excluded_token(raw_ttl);
        };

        for (const auto& w : m_toplevels) {
            if (!w || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface) continue;
            if (!w->toplevel->base->surface->mapped || w->is_closing) continue;
            if (w->toplevel->base->surface == m_lock_surface) continue;
            const char* raw_aid = w->toplevel->app_id ? w->toplevel->app_id : "";
            const char* raw_ttl = w->toplevel->title ? w->toplevel->title : "";
            if (is_excluded_workspace_window(raw_aid, raw_ttl)) {
                continue;
            }
            const bool is_min = (w->state_machine.state() == WindowState::Minimized);
            const bool is_max = w->is_maximized || (w->state_machine.state() == WindowState::Maximized);
            const bool has_ssd = (w->frame != nullptr && !w->is_fullscreen);
            const int32_t wx = w->scene_tree ? w->scene_tree->node.x : w->saved_x;
            const int32_t wy = w->scene_tree ? w->scene_tree->node.y : w->saved_y;
            const int32_t gw = (w->toplevel->base->current.geometry.width > 0)
                ? w->toplevel->base->current.geometry.width
                : (w->saved_width > 0 ? w->saved_width : 800);
            const int32_t gh = (w->toplevel->base->current.geometry.height > 0)
                ? w->toplevel->base->current.geometry.height
                : (w->saved_height > 0 ? w->saved_height : 600);
            const int32_t ww = gw + (has_ssd ? 2 : 0);
            const int32_t wh = gh + (has_ssd ? 30 : 0);
            const std::string aid = raw_aid[0] ? get_canonical_app_id(raw_aid) : "application-x-executable";
            const std::string ttl = raw_ttl[0] ? raw_ttl : aid;
            // Keep each window in its real Space (including Dedicated Fullscreen Spaces >= 100)
            // so Overview renders every fullscreen app inside its own dedicated space card.
            append_entry(reinterpret_cast<uint64_t>(w.get()), w->workspace_id, wx, wy, ww, wh,
                         m_active_toplevel == w.get(), is_min, w->is_fullscreen, is_max, has_ssd, aid, ttl);
        }

        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || !xw->xsurface || !xw->xsurface->surface) continue;
            if (!xw->xsurface->surface->mapped || xw->is_closing) continue;
            const char* raw_cls = xw->xsurface->c_class ? xw->xsurface->c_class : "";
            const char* raw_ttl = xw->xsurface->title ? xw->xsurface->title : "";
            if (is_excluded_workspace_window(raw_cls, raw_ttl)) {
                continue;
            }
            const bool is_min = (xw->state_machine.state() == WindowState::Minimized);
            const bool is_max = xw->is_maximized;
            const bool has_ssd = (xw->frame != nullptr && !xw->is_fullscreen);
            const int32_t wx = xw->scene_tree ? xw->scene_tree->node.x : xw->xsurface->x;
            const int32_t wy = xw->scene_tree ? xw->scene_tree->node.y : xw->xsurface->y;
            const int32_t gw = xw->xsurface->width > 0 ? xw->xsurface->width : (xw->saved_width > 0 ? xw->saved_width : 800);
            const int32_t gh = xw->xsurface->height > 0 ? xw->xsurface->height : (xw->saved_height > 0 ? xw->saved_height : 600);
            const int32_t ww = gw + (has_ssd ? 2 : 0);
            const int32_t wh = gh + (has_ssd ? 30 : 0);
            const std::string aid = (xw->xsurface->c_class && xw->xsurface->c_class[0])
                ? get_canonical_app_id(xw->xsurface->c_class) : "application-x-executable";
            const std::string ttl = (xw->xsurface->title && xw->xsurface->title[0]) ? xw->xsurface->title : aid;
            // Keep each XWayland window in its real Space (including Dedicated Fullscreen Spaces).
            append_entry(reinterpret_cast<uint64_t>(xw.get()), xw->workspace_id, wx, wy, ww, wh,
                         m_active_xwayland == xw.get(), is_min, xw->is_fullscreen, is_max, has_ssd, aid, ttl);
        }
    }

bool WlrootsBackend::move_window_to_workspace(uint64_t window_id, uint32_t target_workspace_id) noexcept {
        auto& ws_mgr = WorkspaceManager::instance();
        const Workspace* target_ws = ws_mgr.get_workspace(target_workspace_id);
        if (!target_ws || target_ws->kind != WorkspaceKind::Desktop) {
            return false;
        }
        struct wlr_scene_tree* target_tree = ws_mgr.get_workspace_scene_tree(target_workspace_id);
        if (!target_tree) return false;

        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_fullscreen) {
                toplevel_set_fullscreen(w.get(), false);
            }
            if (w->workspace_id == target_workspace_id) return true;
            // Capture the window's last valid frame BEFORE moving it into an inactive workspace tree.
            capture_window_thumbnail(w.get(), true);
            const uint32_t prev_ws = w->workspace_id;
            w->workspace_id = target_workspace_id;
            w->restore_workspace_id = target_workspace_id;
            ws_mgr.add_window_to_workspace(target_workspace_id, window_id);
            restore_window_node(w->scene_tree, target_workspace_id);
            for (ToplevelWrapper* child : collect_descendants(w.get(), false, true)) {
                child->workspace_id = target_workspace_id;
                child->restore_workspace_id = target_workspace_id;
                ws_mgr.add_window_to_workspace(target_workspace_id, reinterpret_cast<uint64_t>(child));
                if (child->scene_tree) restore_window_node(child->scene_tree, target_workspace_id);
            }
            wlr_scene_node_set_enabled(&target_tree->node,
                                       target_ws->is_active || ws_mgr.has_active_animation());
            if (prev_ws == ws_mgr.active_workspace_id() && m_active_toplevel == w.get()) {
                if (w->frame) TinexusDecorationManager::instance().set_toplevel_active(w->toplevel, false);
                m_active_toplevel = nullptr;
                restore_top_window_focus();
            }
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            schedule_workspace_windows_notify();
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Moved native toplevel {} from workspace {} to {}",
                      window_id, prev_ws, target_workspace_id);
            return true;
        }

        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_fullscreen) {
                xwayland_set_fullscreen(xw.get(), false);
            }
            if (xw->workspace_id == target_workspace_id) return true;
            // Capture the window's last valid frame BEFORE moving it into an inactive workspace tree.
            capture_window_thumbnail(xw.get(), true);
            const uint32_t prev_ws = xw->workspace_id;
            xw->workspace_id = target_workspace_id;
            xw->restore_workspace_id = target_workspace_id;
            ws_mgr.add_window_to_workspace(target_workspace_id, window_id);
            restore_window_node(xw->scene_tree, target_workspace_id);
            wlr_scene_node_set_enabled(&target_tree->node,
                                       target_ws->is_active || ws_mgr.has_active_animation());
            if (prev_ws == ws_mgr.active_workspace_id() && m_active_xwayland == xw.get()) {
                m_active_xwayland = nullptr;
                restore_top_window_focus();
            }
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Moved XWayland window {} from workspace {} to {}",
                      window_id, prev_ws, target_workspace_id);
            return true;
        }
        return false;
    }

bool WlrootsBackend::close_window_by_id(uint64_t window_id) noexcept {
        if (m_is_locked || window_id == 0) {
            return false;
        }
        auto arm_pending_close = [this, window_id]() {
            if (!m_alttab_snapshot.empty() && m_pending_close_timer) {
                m_pending_close_window_id = window_id;
                wl_event_source_timer_update(m_pending_close_timer, 1500);
            }
        };
        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_closing || !w->toplevel) return false;
            if (ToplevelWrapper* modal = find_blocking_modal_descendant(w.get())) {
                log::info("[XDGDialog] Blocked close_window_by_id on parent with active modal child");
                focus_toplevel(modal);
                return false;
            }
            arm_pending_close();
            wlr_xdg_toplevel_send_close(w->toplevel);
            log::info("[Workspace] Requested graceful close for native toplevel {}", window_id);
            return true;
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_closing || !xw->xsurface) return false;
            arm_pending_close();
            wlr_xwayland_surface_close(xw->xsurface);
            log::info("[Workspace] Requested graceful close for XWayland window {}", window_id);
            return true;
        }
        return false;
    }

bool WlrootsBackend::focus_window_by_id(uint64_t window_id) noexcept {
        if (m_is_locked || window_id == 0) {
            return false;
        }
        for (const auto& w : m_toplevels) {
            if (!w || reinterpret_cast<uint64_t>(w.get()) != window_id) continue;
            if (w->is_closing || !w->toplevel || !w->toplevel->base || !w->toplevel->base->surface ||
                !w->toplevel->base->surface->mapped) {
                return false;
            }
            if (w->workspace_id > 0 && w->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
                WorkspaceManager::instance().switch_workspace(w->workspace_id);
            }
            if (w->state_machine.state() == WindowState::Minimized) {
                toplevel_set_minimized(w.get(), false);
            }
            focus_toplevel(w.get());
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Focused native toplevel {} (ws={})", window_id, w->workspace_id);
            return true;
        }
        for (const auto& xw : m_xwayland_surfaces) {
            if (!xw || reinterpret_cast<uint64_t>(xw.get()) != window_id) continue;
            if (xw->is_closing || !xw->xsurface || !xw->xsurface->surface || !xw->xsurface->surface->mapped) {
                return false;
            }
            if (xw->workspace_id > 0 && xw->workspace_id != WorkspaceManager::instance().active_workspace_id()) {
                WorkspaceManager::instance().switch_workspace(xw->workspace_id);
            }
            if (xw->state_machine.state() == WindowState::Minimized) {
                xwayland_set_minimized(xw.get(), false);
            }
            focus_xwayland(xw.get());
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
            }
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
            log::info("[Workspace] Focused XWayland window {} (ws={})", window_id, xw->workspace_id);
            return true;
        }
        return false;
    }

void WlrootsBackend::snap_active_window(SnapMode mode) noexcept {
        if (m_active_toplevel) {
            toplevel_set_snap(m_active_toplevel, mode);
        }
    }

void WlrootsBackend::maximize_active_window() noexcept {
        if (m_active_xwayland) {
            xwayland_set_maximized(m_active_xwayland, true);
        } else if (m_active_toplevel) {
            toplevel_set_maximized(m_active_toplevel, true);
        }
    }

void WlrootsBackend::restore_active_window() noexcept {
        if (m_active_xwayland) {
            if (m_active_xwayland->is_maximized) {
                xwayland_set_maximized(m_active_xwayland, false);
            } else if (m_active_xwayland->state_machine.snap_mode() != SnapMode::None) {
                m_active_xwayland->state_machine.request_restore();
            }
        } else if (m_active_toplevel) {
            if (m_active_toplevel->state_machine.state() == WindowState::Maximized) {
                toplevel_set_maximized(m_active_toplevel, false);
            } else if (m_active_toplevel->state_machine.snap_mode() != SnapMode::None) {
                toplevel_restore_snap(m_active_toplevel);
            }
        }
    }

void WlrootsBackend::fullscreen_active_window() noexcept {
        if (m_active_xwayland) {
            xwayland_set_fullscreen(m_active_xwayland, !m_active_xwayland->is_fullscreen);
        } else if (m_active_toplevel) {
            toplevel_set_fullscreen(m_active_toplevel, !m_active_toplevel->is_fullscreen);
        }
    }

bool WlrootsBackend::toggle_launcher() noexcept {
        bool signaled = false;

        // 1. First attempt to signal running launcher instance via local socket
        const std::vector<std::string> candidates = {
            tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-launcher-single",
        };

        for (const auto& sock_path : candidates) {
            int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (s < 0) continue;

            struct timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 100000; // 100ms timeout
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(s, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
                const char* msg = "toggle\n";
                ssize_t wres = ::send(s, msg, std::strlen(msg), MSG_NOSIGNAL);
                (void)wres;
                ::close(s);
                log::info("[Backend] Sent toggle to running launcher via socket at {}", sock_path);
                signaled = true;
                break;
            }
            ::close(s);
        }

        // 2. Assert keyboard focus to the launcher layer-surface AFTER sending IPC toggle
        for (const auto* w : m_layer_surfaces) {
            if (w && w->layer_surface) {
                const char* ns = w->layer_surface->wl_namespace;
                if (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0)) {
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (w->layer_surface->surface && w->layer_surface->surface->mapped) {
                        log::info("[Backend] Asserting keyboard focus to launcher surface={}",
                                  static_cast<void*>(w->layer_surface->surface));
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    return true;
                }
            }
        }

        if (signaled) {
            return true;
        }

        // 3. Check toplevels
        for (const auto& w : m_toplevels) {
            if (w && w->toplevel && w->toplevel->app_id) {
                std::string aid(w->toplevel->app_id);
                if (aid == "tinexus-launcher" || aid == "launcher" || aid == tinexus::common::dbus::service::Launcher) {
                    log::info("[Backend] Closing existing launcher instance via XDG close");
                    wlr_xdg_toplevel_send_close(w->toplevel);
                    return true;
                }
            }
        }
        return false;
    }

void WlrootsBackend::toplevel_set_maximized(ToplevelWrapper* wrapper, bool maximize, bool animate) {
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->initialized || !wrapper->scene_tree) return;

        if (maximize) {
            if (wrapper->state_machine.state() == WindowState::Maximized) {
                wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
                return;
            }
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }

            struct wlr_output* out = get_output_for_toplevel(wrapper);
            if (!out) {
                log::warn("[Window] Cannot maximize window: no active output found");
                return;
            }

            WorkArea work_area = get_output_work_area(out);
            if (work_area.width <= 0 || work_area.height <= 0) {
                log::warn("[Window] Invalid output work area for maximize");
                return;
            }

            const int32_t frame_dw = wrapper->frame ? 2 : 0;
            const int32_t frame_dh = wrapper->frame ? 30 : 0;
            int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
            int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
            if (cur_w <= 0) cur_w = 800;
            if (cur_h <= 0) cur_h = 600;

            uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                cur_w + frame_dw, cur_h + frame_dh};
            bool has_geom_anim = false;
            if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                prev_anim && !prev_anim->finished &&
                prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                (prev_anim->type == WindowAnimationType::Maximize ||
                 prev_anim->type == WindowAnimationType::Unmaximize ||
                 prev_anim->type == WindowAnimationType::Snap)) {
                start_box = prev_anim->current_geom;
                has_geom_anim = true;
            }

            // Sync current scene position to floating geometry before maximize,
            // unless a geometry animation is still moving the window toward normal_geom.
            if (!has_geom_anim &&
                wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree->node.x,
                    wrapper->scene_tree->node.y,
                    cur_w,
                    cur_h
                );
            }

            set_wrapper_assigned_output(wrapper, out);
            wrapper->state_machine.request_maximize(work_area);
            wrapper->is_maximized = true;
            if (wrapper->frame && !animate) {
                wrapper->frame->set_tiled(false);
                wrapper->frame->set_maximized(true);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, true);
            }

            // Update legacy saved fields for backward compatibility
            wrapper->saved_x = wrapper->state_machine.geometry().normal_geom.x;
            wrapper->saved_y = wrapper->state_machine.geometry().normal_geom.y;
            wrapper->saved_width = wrapper->state_machine.geometry().normal_geom.width;
            wrapper->saved_height = wrapper->state_machine.geometry().normal_geom.height;

            const WorkArea client_wa = adjust_work_area_for_frame(work_area, wrapper->frame != nullptr);
            log::info("[Window] Maximize window to {}x{} (client={}x{}) at ({}, {}) on output '{}'",
                      work_area.width, work_area.height, client_wa.width, client_wa.height,
                      work_area.x, work_area.y, out->name ? out->name : "unknown");

            if (xdg_shell_version(wrapper->toplevel) >= 2) {
                wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
            }
            wlr_xdg_toplevel_set_maximized(wrapper->toplevel, true);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, client_wa.width), std::max(0, client_wa.height));

            WindowBox target_box{work_area.x, work_area.y, work_area.width, work_area.height};
            if (animate) {
                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Maximize,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.240,
                    .start_geom = start_box,
                    .target_geom = target_box,
                    .start_opacity = 1.0,
                    .target_opacity = 1.0,
                    .start_scale = 1.0,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [wrapper](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                        }
                    },
                    .on_complete = [wrapper, target_box](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            if (wrapper->frame) {
                                wrapper->frame->set_tiled(false);
                                wrapper->frame->set_maximized(true);
                            }
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                });
            } else {
                AnimationManager::instance().cancel_animation(anim_id);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
            }
        } else {
            if (wrapper->state_machine.state() != WindowState::Maximized) {
                wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
                return;
            }

            const int32_t frame_dw = wrapper->frame ? 2 : 0;
            const int32_t frame_dh = wrapper->frame ? 30 : 0;
            int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
            int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
            if (cur_w <= 0) cur_w = 800;
            uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                cur_w + frame_dw, cur_h + frame_dh};
            if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                prev_anim && !prev_anim->finished &&
                prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                (prev_anim->type == WindowAnimationType::Maximize ||
                 prev_anim->type == WindowAnimationType::Unmaximize ||
                 prev_anim->type == WindowAnimationType::Snap)) {
                start_box = prev_anim->current_geom;
            }

            wrapper->state_machine.request_restore();
            wrapper->is_maximized = false;
            if (wrapper->frame) {
                wrapper->frame->set_maximized(false);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
            }

            auto norm = wrapper->state_machine.geometry().normal_geom;
            if (norm.width <= 0 || norm.height <= 0) {
                norm.x = wrapper->saved_x;
                norm.y = wrapper->saved_y;
            }
            if (norm.width <= 0) norm.width = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
            if (norm.height <= 0) norm.height = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
            log::info("[Window] Restore maximized window to {}x{} at ({}, {})",
                      norm.width, norm.height, norm.x, norm.y);

            if (xdg_shell_version(wrapper->toplevel) >= 2) {
                wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
            }
            wlr_xdg_toplevel_set_maximized(wrapper->toplevel, false);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));

            WindowBox target_box{norm.x, norm.y, norm.width + frame_dw, norm.height + frame_dh};
            if (animate) {
                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Unmaximize,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.240,
                    .start_geom = start_box,
                    .target_geom = target_box,
                    .start_opacity = 1.0,
                    .target_opacity = 1.0,
                    .start_scale = 1.0,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [wrapper](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                        }
                    },
                    .on_complete = [wrapper, target_box](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                });
            } else {
                AnimationManager::instance().cancel_animation(anim_id);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
            }
        }
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
        schedule_workspace_windows_notify();
    }

void WlrootsBackend::xwayland_set_maximized(XwaylandWrapper* wrapper, bool maximize, bool animate) {
        if (!wrapper || !wrapper->xsurface) return;
        if (maximize) {
            if (wrapper->is_maximized) return;
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            struct wlr_output* out = get_output_for_xwayland(wrapper);
            if (!out && !m_outputs.empty()) {
                out = m_outputs.front()->get_wlr_output();
            }
            if (out) {
                WorkArea wa = get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0) {
                    if (wrapper->scene_tree) {
                        wrapper->saved_x = wrapper->scene_tree->node.x;
                        wrapper->saved_y = wrapper->scene_tree->node.y;
                    }
                    wrapper->saved_width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                    wrapper->saved_height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                    wrapper->is_maximized = true;
                    if (wrapper->foreign_handle) {
                        wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, true);
                    }

                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    wlr_xwayland_surface_set_maximized(wrapper->xsurface, true, true);
                    wlr_xwayland_surface_configure(wrapper->xsurface, wa.x, wa.y, client_wa.width, client_wa.height);
                    if (wrapper->frame && !animate) {
                        wrapper->frame->set_tiled(false);
                        wrapper->frame->set_maximized(true);
                        wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                    }
                    if (wrapper->scene_tree) {
                        const int32_t frame_dw = wrapper->frame ? 2 : 0;
                        const int32_t frame_dh = wrapper->frame ? 30 : 0;
                        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
                        WindowBox start_box{wrapper->saved_x, wrapper->saved_y,
                                            wrapper->saved_width + frame_dw, wrapper->saved_height + frame_dh};
                        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                            prev_anim && !prev_anim->finished &&
                            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                            (prev_anim->type == WindowAnimationType::Maximize ||
                             prev_anim->type == WindowAnimationType::Unmaximize ||
                             prev_anim->type == WindowAnimationType::Snap)) {
                            start_box = prev_anim->current_geom;
                        }
                        WindowBox target_box{wa.x, wa.y, wa.width, wa.height};
                        if (animate) {
                            AnimationManager::instance().start_animation({
                                .window_id = anim_id,
                                .target_handle = wrapper,
                                .type = WindowAnimationType::Maximize,
                                .start_geom = start_box,
                                .target_geom = target_box,
                                .use_spring = true,
                                .spring_stiffness = 420.0,
                                .spring_damping = 39.5,
                                .on_step = [wrapper](const WindowAnimation& a) {
                                    if (wrapper && wrapper->scene_tree) {
                                        apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                                    }
                                },
                                .on_complete = [wrapper, target_box, client_wa](const WindowAnimation&) {
                                    if (wrapper && wrapper->scene_tree) {
                                        if (wrapper->frame) {
                                            wrapper->frame->set_tiled(false);
                                            wrapper->frame->set_maximized(true);
                                            wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                                        }
                                        wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                                    }
                                }
                            });
                        } else {
                            AnimationManager::instance().cancel_animation(anim_id);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        }
                    }
                    log::info("[XWayland] Maximized window to {}x{} at ({}, {})", wa.width, wa.height, wa.x, wa.y);
                }
            }
        } else {
            if (!wrapper->is_maximized) return;
            wrapper->is_maximized = false;
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
            }
            wlr_xwayland_surface_set_maximized(wrapper->xsurface, false, false);
            int32_t rx = wrapper->saved_x;
            int32_t ry = wrapper->saved_y;
            int32_t rw = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
            int32_t rh = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
            wlr_xwayland_surface_configure(wrapper->xsurface, rx, ry, rw, rh);
            if (wrapper->frame) {
                wrapper->frame->set_maximized(false);
                if (!animate) {
                    wrapper->frame->update_geometry(rw, rh);
                }
            }
            if (wrapper->scene_tree) {
                const int32_t frame_dw = wrapper->frame ? 2 : 0;
                const int32_t frame_dh = wrapper->frame ? 30 : 0;
                const int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                const int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
                WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                                    cur_w + frame_dw, cur_h + frame_dh};
                if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
                    prev_anim && !prev_anim->finished &&
                    prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
                    (prev_anim->type == WindowAnimationType::Maximize ||
                     prev_anim->type == WindowAnimationType::Unmaximize ||
                     prev_anim->type == WindowAnimationType::Snap)) {
                    start_box = prev_anim->current_geom;
                }
                WindowBox target_box{rx, ry, rw + frame_dw, rh + frame_dh};
                if (animate) {
                    AnimationManager::instance().start_animation({
                        .window_id = anim_id,
                        .target_handle = wrapper,
                        .type = WindowAnimationType::Unmaximize,
                        .start_geom = start_box,
                        .target_geom = target_box,
                        .use_spring = true,
                        .spring_stiffness = 420.0,
                        .spring_damping = 39.5,
                        .on_step = [wrapper](const WindowAnimation& a) {
                            if (wrapper && wrapper->scene_tree) {
                                apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                            }
                        },
                        .on_complete = [wrapper, target_box, rw, rh](const WindowAnimation&) {
                            if (wrapper && wrapper->scene_tree) {
                                if (wrapper->frame) {
                                    wrapper->frame->update_geometry(rw, rh);
                                }
                                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                            }
                        }
                    });
                } else {
                    AnimationManager::instance().cancel_animation(anim_id);
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
            log::info("[XWayland] Restored window to {}x{} at ({}, {})", rw, rh, rx, ry);
        }
        schedule_workspace_windows_notify();
    }

void WlrootsBackend::xwayland_set_fullscreen(XwaylandWrapper* wrapper, bool fullscreen) {
        log::info("[FullscreenDebug] xwayland_set_fullscreen() called: wrapper={}, class='{}', requested_fullscreen={}, is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->xsurface && wrapper->xsurface->c_class) ? wrapper->xsurface->c_class : "unknown",
                  fullscreen,
                  wrapper ? wrapper->is_fullscreen : false);
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        const bool proto_stuck = !fullscreen && wrapper->xsurface->fullscreen;
        if (wrapper->is_fullscreen == fullscreen && !proto_stuck) {
            if (fullscreen) {
                uint32_t fs_id = WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper));
                if (fs_id != 0) WorkspaceManager::instance().switch_workspace(fs_id);
            }
            return;
        }
        wrapper->is_fullscreen = fullscreen;

        if (fullscreen) {
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            if (!wrapper->is_maximized) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
                wrapper->saved_height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
                wrapper->state_machine.update_floating_geometry(wrapper->saved_x, wrapper->saved_y,
                                                               wrapper->saved_width, wrapper->saved_height);
            }
            wrapper->was_maximized_before_fullscreen = wrapper->is_maximized;
            const auto* cur_ws = WorkspaceManager::instance().get_workspace(wrapper->workspace_id);
            if (!cur_ws || cur_ws->kind != WorkspaceKind::Fullscreen) {
                wrapper->restore_workspace_id = wrapper->workspace_id;
            }
            struct wlr_output* out = get_output_for_xwayland(wrapper);
            if (!out && !m_outputs.empty()) out = m_outputs.front()->get_wlr_output();
            if (!out) return;
            OutputGeometry out_geom = get_output_geometry(out);
            WindowBox output_box = out_geom.full_box();
            wrapper->state_machine.request_fullscreen(output_box);

            struct wlr_scene_tree* fs_tree = m_scene_tree_normal ? wlr_scene_tree_create(m_scene_tree_normal) : nullptr;
            std::string label = (wrapper->xsurface->c_class && wrapper->xsurface->c_class[0])
                ? get_canonical_app_id(wrapper->xsurface->c_class)
                : ((wrapper->xsurface->title && wrapper->xsurface->title[0]) ? wrapper->xsurface->title : "Fullscreen");
            m_suppress_workspace_focus_sync = true;
            uint32_t fs_ws_id = WorkspaceManager::instance().promote_to_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->restore_workspace_id,
                wrapper->was_maximized_before_fullscreen,
                label,
                fs_tree);
            wrapper->workspace_id = fs_ws_id;
            m_suppress_workspace_focus_sync = false;
            if (fs_tree) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, fs_tree);
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
            } else {
                elevate_window_node(wrapper->scene_tree);
            }

            wlr_scene_node_set_position(&wrapper->scene_tree->node, output_box.x, output_box.y);
            wlr_xwayland_surface_configure(wrapper->xsurface, output_box.x, output_box.y, output_box.width, output_box.height);
            wlr_xwayland_surface_set_fullscreen(wrapper->xsurface, true);
            if (wrapper->frame) {
                wrapper->frame->set_fullscreen(true);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, true);
            }
            focus_xwayland(wrapper);
            mark_output_overlay_dirty(get_output_for_xwayland(wrapper), true);
            log::info("[XWayland] Fullscreen window to {}x{} at ({}, {})", output_box.width, output_box.height, output_box.x, output_box.y);
        } else {
            m_suppress_workspace_focus_sync = true;
            const uint32_t restore_ws = WorkspaceManager::instance().exit_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->scene_tree,
                wrapper->restore_workspace_id,
                m_scene_tree_normal);
            wrapper->workspace_id = restore_ws;
            m_suppress_workspace_focus_sync = false;

            wlr_xwayland_surface_set_fullscreen(wrapper->xsurface, false);
            if (wrapper->frame) {
                wrapper->frame->set_fullscreen(false);
            }
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, false);
            }
            // KI-062: do not steal focus when a background fullscreen Space exits fullscreen.
            if (restore_ws == WorkspaceManager::instance().active_workspace_id()) {
                focus_xwayland(wrapper);
            }

            const bool restore_max = wrapper->is_maximized || wrapper->was_maximized_before_fullscreen;
            wrapper->was_maximized_before_fullscreen = false;
            if (restore_max) {
                wrapper->is_maximized = false;
                xwayland_set_maximized(wrapper, true, false);
            } else {
                wrapper->state_machine.request_restore();
                int32_t rx = wrapper->saved_x;
                int32_t ry = wrapper->saved_y;
                int32_t rw = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
                int32_t rh = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
                wlr_scene_node_set_position(&wrapper->scene_tree->node, rx, ry);
                wlr_xwayland_surface_configure(wrapper->xsurface, rx, ry, rw, rh);
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(rw, rh);
                }
                log::info("[XWayland] Restored fullscreen window to {}x{} at ({}, {})", rw, rh, rx, ry);
            }
            mark_output_overlay_dirty(get_output_for_xwayland(wrapper), true);
        }
    }

void WlrootsBackend::xwayland_set_snap(XwaylandWrapper* wrapper, SnapMode mode) {
        if (!wrapper || !wrapper->xsurface || !wrapper->scene_tree) return;
        if (mode == SnapMode::None) {
            return;
        }
        if (mode == SnapMode::Top) {
            xwayland_set_maximized(wrapper, true);
            return;
        }

        struct wlr_output* out = get_output_for_xwayland(wrapper);
        if (!out && !m_outputs.empty()) {
            out = m_outputs.front()->get_wlr_output();
        }
        if (!out) return;
        WorkArea work_area = get_output_work_area(out);
        if (work_area.width <= 0 || work_area.height <= 0) return;

        if (wrapper->state_machine.state() == WindowState::Normal &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
            int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
            wrapper->saved_x = wrapper->scene_tree->node.x;
            wrapper->saved_y = wrapper->scene_tree->node.y;
            wrapper->saved_width = cur_w;
            wrapper->saved_height = cur_h;
            wrapper->state_machine.update_floating_geometry(
                wrapper->saved_x,
                wrapper->saved_y,
                cur_w,
                cur_h
            );
        }

        set_wrapper_assigned_output(wrapper, out);
        wrapper->state_machine.request_snap(mode, work_area);

        WindowBox snap_box = wrapper->state_machine.geometry().snap_geom;
        log::info("[XWayland] Snap window (mode={}) to {}x{} at ({}, {}) on output '{}'",
                  static_cast<int>(mode), snap_box.width, snap_box.height, snap_box.x, snap_box.y,
                  out->name ? out->name : "unknown");

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        const int32_t cur_w = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        const int32_t cur_h = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        wrapper->is_maximized = false;
        wlr_xwayland_surface_set_maximized(wrapper->xsurface, false, false);
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
        }
        const WorkArea client_snap = adjust_work_area_for_frame(
            WorkArea{snap_box.x, snap_box.y, snap_box.width, snap_box.height},
            wrapper->frame != nullptr);
        wlr_xwayland_surface_configure(wrapper->xsurface, snap_box.x, snap_box.y, client_snap.width, client_snap.height);
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
        }
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Snap,
            .start_geom = start_box,
            .target_geom = snap_box,
            .use_spring = true,
            .spring_stiffness = 420.0,
            .spring_damping = 39.5,
            .on_step = [wrapper](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                }
            },
            .on_complete = [wrapper, snap_box, client_snap](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    if (wrapper->frame) {
                        wrapper->frame->set_tiled(true);
                        wrapper->frame->update_geometry(client_snap.width, client_snap.height);
                    }
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, snap_box.x, snap_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::toplevel_set_snap(ToplevelWrapper* wrapper, SnapMode mode) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        if (mode == SnapMode::None) {
            toplevel_restore_snap(wrapper);
            return;
        }
        if (mode == SnapMode::Top) {
            toplevel_set_maximized(wrapper, true);
            return;
        }

        struct wlr_output* out = get_output_for_toplevel(wrapper);
        if (!out) return;
        WorkArea work_area = get_output_work_area(out);
        if (work_area.width <= 0 || work_area.height <= 0) return;

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
        int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
        if (cur_w <= 0) cur_w = 800;
        if (cur_h <= 0) cur_h = 600;

        if (wrapper->state_machine.state() == WindowState::Normal &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            wrapper->state_machine.update_floating_geometry(
                wrapper->scene_tree->node.x,
                wrapper->scene_tree->node.y,
                cur_w,
                cur_h
            );
        }

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        set_wrapper_assigned_output(wrapper, out);
        wrapper->state_machine.request_snap(mode, work_area);

        WindowBox snap_box = wrapper->state_machine.geometry().snap_geom;
        log::info("[Window] Snap window (mode={}) to {}x{} at ({}, {}) on output '{}'",
                  static_cast<int>(mode), snap_box.width, snap_box.height, snap_box.x, snap_box.y,
                  out->name ? out->name : "unknown");

        uint32_t tiled_edges = WLR_EDGE_NONE;
        switch (mode) {
            case SnapMode::Left:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::Right:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::TopLeft:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_TOP;
                break;
            case SnapMode::TopRight:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_TOP;
                break;
            case SnapMode::BottomLeft:
                tiled_edges = WLR_EDGE_LEFT | WLR_EDGE_BOTTOM;
                break;
            case SnapMode::BottomRight:
                tiled_edges = WLR_EDGE_RIGHT | WLR_EDGE_BOTTOM;
                break;
            default:
                break;
        }

        wrapper->is_maximized = false;
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_maximized(wrapper->foreign_handle, false);
        }
        wlr_xdg_toplevel_set_maximized(wrapper->toplevel, false);
        if (xdg_shell_version(wrapper->toplevel) >= 2) {
            wlr_xdg_toplevel_set_tiled(wrapper->toplevel, tiled_edges);
        }
        const WorkArea client_snap = adjust_work_area_for_frame(
            WorkArea{snap_box.x, snap_box.y, snap_box.width, snap_box.height},
            wrapper->frame != nullptr);
        wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, client_snap.width), std::max(0, client_snap.height));
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
        }

        WindowBox target_box = snap_box;
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Snap,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.240,
            .start_geom = start_box,
            .target_geom = target_box,
            .start_opacity = 1.0,
            .target_opacity = 1.0,
            .start_scale = 1.0,
            .target_scale = 1.0,
            .use_spring = true,
            .spring_stiffness = 420.0,
            .spring_damping = 39.5,
            .on_step = [wrapper](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                }
            },
            .on_complete = [wrapper, target_box](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    if (wrapper->frame) {
                        wrapper->frame->set_tiled(true);
                    }
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                    apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                }
            }
        });

        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::toplevel_restore_snap(ToplevelWrapper* wrapper, bool animate) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        if (wrapper->state_machine.snap_mode() == SnapMode::None) return;

        const int32_t frame_dw = wrapper->frame ? 2 : 0;
        const int32_t frame_dh = wrapper->frame ? 30 : 0;
        int32_t cur_w = wrapper->toplevel->base->current.geometry.width;
        int32_t cur_h = wrapper->toplevel->base->current.geometry.height;
        if (cur_w <= 0) cur_w = 800;
        if (cur_h <= 0) cur_h = 600;
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        WindowBox start_box{wrapper->scene_tree->node.x, wrapper->scene_tree->node.y,
                            cur_w + frame_dw, cur_h + frame_dh};
        if (const WindowAnimation* prev_anim = AnimationManager::instance().get_animation(anim_id);
            prev_anim && !prev_anim->finished &&
            prev_anim->current_geom.width > 0 && prev_anim->current_geom.height > 0 &&
            (prev_anim->type == WindowAnimationType::Maximize ||
             prev_anim->type == WindowAnimationType::Unmaximize ||
             prev_anim->type == WindowAnimationType::Snap)) {
            start_box = prev_anim->current_geom;
        }

        wrapper->state_machine.request_restore();
        wrapper->is_maximized = false;
        const auto& norm = wrapper->state_machine.geometry().normal_geom;
        log::info("[Window] Restore snapped window to {}x{} at ({}, {})",
                  norm.width, norm.height, norm.x, norm.y);

        if (xdg_shell_version(wrapper->toplevel) >= 2) {
            wlr_xdg_toplevel_set_tiled(wrapper->toplevel, WLR_EDGE_NONE);
        }
        wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));
        if (wrapper->frame) {
            wrapper->frame->set_maximized(false);
            wrapper->frame->set_tiled(false);
        }

        WindowBox target_box{norm.x, norm.y, norm.width + frame_dw, norm.height + frame_dh};
        if (animate) {
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Snap,
                .curve = AnimationCurve::EaseDecelerate,
                .duration_sec = 0.240,
                .start_geom = start_box,
                .target_geom = target_box,
                .start_opacity = 1.0,
                .target_opacity = 1.0,
                .start_scale = 1.0,
                .target_scale = 1.0,
                .use_spring = true,
                .spring_stiffness = 420.0,
                .spring_damping = 39.5,
                .on_step = [wrapper](const WindowAnimation& a) {
                    if (wrapper && wrapper->scene_tree) {
                        apply_geom_morph_visual(wrapper, a.current_geom, a.current_opacity);
                    }
                },
                .on_complete = [wrapper, target_box](const WindowAnimation&) {
                    if (wrapper && wrapper->scene_tree) {
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                    }
                }
            });
        } else {
            AnimationManager::instance().cancel_animation(anim_id);
            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_box.x, target_box.y);
            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
        }

        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::toplevel_set_minimized(ToplevelWrapper* wrapper, bool minimize,
                                bool sync_family,
                                bool focus_on_restore,
                                bool from_show_desktop,
                                bool suppress_fallback_focus) {
        if (!wrapper || !wrapper->scene_tree) return;
        if (sync_family) {
            auto children = collect_descendants(wrapper, false, true);
            for (ToplevelWrapper* child : children) {
                toplevel_set_minimized(child, minimize, false, focus_on_restore, from_show_desktop, suppress_fallback_focus);
            }
            if (!minimize && wrapper->toplevel && wrapper->toplevel->parent) {
                if (ToplevelWrapper* p = find_wrapper_for_xdg_toplevel(wrapper->toplevel->parent)) {
                    if (p->state_machine.state() == WindowState::Minimized) {
                        toplevel_set_minimized(p, false, false, focus_on_restore, from_show_desktop, suppress_fallback_focus);
                    }
                }
            }
        }
        std::string app_id_str = (wrapper->toplevel && wrapper->toplevel->app_id) ?
                                 get_canonical_app_id(wrapper->toplevel->app_id) : "";
        int32_t cur_w = (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.width > 0)
                            ? wrapper->toplevel->base->current.geometry.width
                            : (wrapper->saved_width > 0 ? wrapper->saved_width : 800);
        int32_t cur_h = (wrapper->toplevel && wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.height > 0)
                            ? wrapper->toplevel->base->current.geometry.height
                            : (wrapper->saved_height > 0 ? wrapper->saved_height : 600);
        const int32_t total_w = cur_w + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = cur_h + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);
        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);

        if (minimize) {
            if (wrapper->state_machine.state() == WindowState::Minimized) return;

            capture_window_thumbnail(wrapper, true);

            if (wrapper->state_machine.state() == WindowState::Normal &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree->node.x,
                    wrapper->scene_tree->node.y,
                    cur_w,
                    cur_h
                );
            }

            const int32_t start_x = wrapper->scene_tree->node.x;
            const int32_t start_y = wrapper->scene_tree->node.y;
            const bool started_diffusion = try_start_tray_diffusion_for_toplevel(
                wrapper, app_id_str, true, start_x, start_y);
            if (!started_diffusion) {
                AnimationManager::instance().cancel_animation(anim_id);
                cleanup_diffusion_state(anim_id, false);
            }

            wrapper->state_machine.request_minimize();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_activated(wrapper->foreign_handle, false);
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, true);
            }
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_minimized(app_id_str);

            if (!started_diffusion) {
                constexpr double kEndScale = 0.88;
                const int32_t end_x = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kEndScale) * 0.5));
                const int32_t end_y = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kEndScale) * 0.5));
                log::info("[Window] Minimizing '{}' via uniform ScaleFade (1.0x -> 0.88x, 160ms)", app_id_str);

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Minimize,
                    .curve = AnimationCurve::EaseInCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {end_x, end_y, total_w, total_h},
                    .start_opacity = 1.0,
                    .target_opacity = 0.0,
                    .start_scale = 1.0,
                    .target_scale = kEndScale,
                    .use_spring = false,
                    .on_step = [wrapper, start_x, start_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = start_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = start_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, start_x, start_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (m_active_toplevel == wrapper) {
                m_active_toplevel = nullptr;
                if (!suppress_fallback_focus) {
                    ToplevelWrapper* next_focus = nullptr;
                    const uint32_t cur_ws = WorkspaceManager::instance().active_workspace_id();
                    for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                        if (it->get() != wrapper &&
                            it->get()->workspace_id == cur_ws &&
                            !it->get()->is_closing &&
                            it->get()->state_machine.state() != WindowState::Minimized) {
                            next_focus = it->get();
                            break;
                        }
                    }
                    focus_toplevel(next_focus);
                }
            }
        } else {
            if (wrapper->state_machine.state() != WindowState::Minimized) return;
            if (!from_show_desktop) {
                m_show_desktop.remove_window(wrapper->stable_id);
            }

            const auto& cg = wrapper->state_machine.geometry().current_geom;
            const int32_t rest_x = (cg.width > 0 && cg.height > 0) ? cg.x : wrapper->scene_tree->node.x;
            const int32_t rest_y = (cg.width > 0 && cg.height > 0) ? cg.y : wrapper->scene_tree->node.y;

            // Resolve RestInTray icon anchor & start diffusion BEFORE notifying dock so m_dock_icons is still populated.
            const bool started_diffusion = try_start_tray_diffusion_for_toplevel(
                wrapper, app_id_str, false, rest_x, rest_y);

            wrapper->state_machine.request_restore();
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_minimized(wrapper->foreign_handle, false);
            }
            if (TinexusServer::instance()) TinexusServer::instance()->notify_window_restored(app_id_str);

            if (!started_diffusion) {
                constexpr double kStartScale = 0.88;
                const int32_t start_x = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t start_y = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));
                log::info("[Window] Restoring '{}' via uniform ScaleFade (0.88x -> 1.0x, 160ms)", app_id_str);

                wlr_scene_node_set_position(&wrapper->scene_tree->node, start_x, start_y);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;
                wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Restore,
                    .curve = AnimationCurve::EaseOutCubic,
                    .duration_sec = 0.160,
                    .start_geom = {start_x, start_y, total_w, total_h},
                    .target_geom = {rest_x, rest_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = false,
                    .on_step = [wrapper, rest_x, rest_y, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t sx = rest_x + static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t sy = rest_y + static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, sx, sy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, rest_x, rest_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, rest_x, rest_y);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }

            if (focus_on_restore) {
                focus_toplevel(wrapper);
            } else if (wrapper->scene_tree) {
                raise_family_above(wrapper);
            }
        }
    }

void WlrootsBackend::set_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy, void *user_data) {
        double opacity = *static_cast<double*>(user_data);
        wlr_scene_buffer_set_opacity(buffer, static_cast<float>(opacity));
    }

void WlrootsBackend::apply_window_tree_opacity(ToplevelWrapper* wrapper, double opacity) {
        if (!wrapper || !wrapper->scene_tree) return;
        wrapper->opacity = opacity;
        wlr_scene_node_for_each_buffer(&wrapper->scene_tree->node, set_buffer_opacity, &wrapper->opacity);
        if (wrapper->backend) {
            for (auto* p : wrapper->backend->m_popups) {
                if (p && p->popup && p->scene_tree && wrapper->toplevel && wrapper->toplevel->base) {
                    struct wlr_xdg_surface* root = wlr_xdg_surface_try_from_wlr_surface(p->popup->parent);
                    if (root && root->surface == wrapper->toplevel->base->surface) {
                        wlr_scene_node_for_each_buffer(&p->scene_tree->node, set_buffer_opacity, &wrapper->opacity);
                    }
                }
            }
        }
    }

void WlrootsBackend::close_toplevel_with_fade(ToplevelWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->is_closing || !wrapper->toplevel) return;
        if (ToplevelWrapper* modal = find_blocking_modal_descendant(wrapper)) {
            log::info("[XDGDialog] Blocked close on parent while modal dialog is active");
            focus_toplevel(modal);
            return;
        }
        wrapper->is_closing = true;
        wrapper->state_machine.mark_closing();
        wrapper->opacity = 1.0;

        const bool diffusion_close = is_toplevel_eligible_for_close_diffusion(wrapper);
        if (diffusion_close) {
            cache_pending_close_snapshot_for_toplevel(wrapper);
        }

        // Notify the client immediately so apps receive close without waiting
        wlr_xdg_toplevel_send_close(wrapper->toplevel);

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (diffusion_close) {
            // Keep the window crisp while waiting for unmap; if the client declines close
            // (e.g. unsaved prompt), reset is_closing after 180 ms and discard the cached
            // snapshot so the eventual close captures a fresh image.
            const std::weak_ptr<bool> alive = m_alive_token;
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Close,
                .curve = AnimationCurve::Linear,
                .duration_sec = 0.180,
                .use_spring = false,
                .use_monotonic_clock = true,
                .on_complete = [this, alive, wrapper, anim_id](const WindowAnimation&) {
                    if (auto tok = alive.lock(); tok && *tok) {
                        discard_pending_close_snapshot(anim_id);
                    }
                    if (wrapper && wrapper->scene_tree) {
                        wrapper->is_closing = false;
                        wrapper->opacity = 1.0;
                    }
                }
            });
            return;
        }

        const int32_t base_x = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
        const int32_t base_y = wrapper->scene_tree ? wrapper->scene_tree->node.y : 0;
        const int32_t cw = (wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.width > 0)
                               ? wrapper->toplevel->base->current.geometry.width : 800;
        const int32_t ch = (wrapper->toplevel->base && wrapper->toplevel->base->current.geometry.height > 0)
                               ? wrapper->toplevel->base->current.geometry.height : 600;
        const int32_t total_w = cw + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = ch + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);

        log::info("[Window] Initiating spring close transition");
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Close,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.180,
            .start_opacity = 1.0,
            .target_opacity = 0.0,
            .start_scale = 1.0,
            .target_scale = 0.94,
            .use_spring = true,
            .spring_stiffness = 440.0,
            .spring_damping = 40.5,
            .on_step = [wrapper, base_x, base_y, total_w, total_h](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                    const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x + ox, base_y + oy);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                    wrapper->opacity = a.current_opacity;
                }
            },
            .on_complete = [wrapper, base_x, base_y](const WindowAnimation&) {
                // If the client declined close (e.g., confirmation prompt), restore visibility & allow re-closing
                if (wrapper && wrapper->scene_tree) {
                    wrapper->is_closing = false;
                    wrapper->opacity = 1.0;
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x, base_y);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::close_xwayland_with_fade(XwaylandWrapper* wrapper) noexcept {
        if (!wrapper || wrapper->is_closing || !wrapper->xsurface) return;
        wrapper->is_closing = true;
        wrapper->state_machine.mark_closing();
        wrapper->opacity = 1.0;

        const bool diffusion_close = is_xwayland_eligible_for_close_diffusion(wrapper);
        if (diffusion_close) {
            cache_pending_close_snapshot_for_xwayland(wrapper);
        }

        // Send X11 close / WM_DELETE_WINDOW immediately
        wlr_xwayland_surface_close(wrapper->xsurface);

        uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (diffusion_close) {
            const std::weak_ptr<bool> alive = m_alive_token;
            AnimationManager::instance().start_animation({
                .window_id = anim_id,
                .target_handle = wrapper,
                .type = WindowAnimationType::Close,
                .curve = AnimationCurve::Linear,
                .duration_sec = 0.180,
                .use_spring = false,
                .use_monotonic_clock = true,
                .on_complete = [this, alive, wrapper, anim_id](const WindowAnimation&) {
                    if (auto tok = alive.lock(); tok && *tok) {
                        discard_pending_close_snapshot(anim_id);
                    }
                    if (wrapper && wrapper->scene_tree) {
                        wrapper->is_closing = false;
                        wrapper->opacity = 1.0;
                    }
                }
            });
            return;
        }
        const int32_t base_x = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
        const int32_t base_y = wrapper->scene_tree ? wrapper->scene_tree->node.y : 0;
        const int32_t cw = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        const int32_t ch = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        const int32_t total_w = cw + (wrapper->frame && !wrapper->is_fullscreen ? 2 : 0);
        const int32_t total_h = ch + (wrapper->frame && !wrapper->is_fullscreen ? 30 : 0);

        log::info("[Window] Initiating spring close transition for X11 window");
        AnimationManager::instance().start_animation({
            .window_id = anim_id,
            .target_handle = wrapper,
            .type = WindowAnimationType::Close,
            .curve = AnimationCurve::EaseDecelerate,
            .duration_sec = 0.180,
            .start_opacity = 1.0,
            .target_opacity = 0.0,
            .start_scale = 1.0,
            .target_scale = 0.94,
            .use_spring = true,
            .spring_stiffness = 440.0,
            .spring_damping = 40.5,
            .on_step = [wrapper, base_x, base_y, total_w, total_h](const WindowAnimation& a) {
                if (wrapper && wrapper->scene_tree) {
                    const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                    const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x + ox, base_y + oy);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                    wrapper->opacity = a.current_opacity;
                }
            },
            .on_complete = [wrapper, base_x, base_y](const WindowAnimation&) {
                if (wrapper && wrapper->scene_tree) {
                    wrapper->is_closing = false;
                    wrapper->opacity = 1.0;
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, base_x, base_y);
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
                }
            }
        });
    }

void WlrootsBackend::close_active_window() noexcept {
        (void)try_close_active_window();
    }

bool WlrootsBackend::try_close_active_window() noexcept {
        const uint32_t active_ws = WorkspaceManager::instance().active_workspace_id();
        auto matches_active_ws = [active_ws](const auto* w) {
            if (!w) return false;
            return w->workspace_id == active_ws ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == active_ws;
        };

        if (m_active_xwayland && matches_active_ws(m_active_xwayland)) {
            if (!m_active_xwayland->is_closing) {
                close_xwayland_with_fade(m_active_xwayland);
            }
            return true;
        }
        if (m_active_toplevel &&
            m_active_toplevel->state_machine.state() != WindowState::Minimized &&
            matches_active_ws(m_active_toplevel)) {
            if (!m_active_toplevel->is_closing) {
                close_toplevel_with_fade(m_active_toplevel);
            }
            return true;
        }

        // Dedicated Fullscreen Space (workspace_id >= 100) or focus-less workspace fallback:
        // Resolve the Space owner window directly so Alt+F4 closes it without opening the Power Dialog.
        if (const Workspace* ws = WorkspaceManager::instance().active_workspace()) {
            if (ws->kind == WorkspaceKind::Fullscreen && ws->owner_window_id != 0) {
                for (const auto& w : m_toplevels) {
                    if (w && reinterpret_cast<uint64_t>(w.get()) == ws->owner_window_id) {
                        if (!w->is_closing) {
                            close_toplevel_with_fade(w.get());
                        }
                        return true;
                    }
                }
                for (const auto& xw : m_xwayland_surfaces) {
                    if (xw && reinterpret_cast<uint64_t>(xw.get()) == ws->owner_window_id) {
                        if (!xw->is_closing) {
                            close_xwayland_with_fade(xw.get());
                        }
                        return true;
                    }
                }
            }
        }

        if (active_ws >= 100) {
            for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                const auto& w = *it;
                if (w && w->state_machine.state() != WindowState::Minimized && matches_active_ws(w.get())) {
                    if (!w->is_closing) {
                        close_toplevel_with_fade(w.get());
                    }
                    return true;
                }
            }
            for (auto it = m_xwayland_surfaces.rbegin(); it != m_xwayland_surfaces.rend(); ++it) {
                const auto& xw = *it;
                if (xw && xw->state_machine.state() != WindowState::Minimized && matches_active_ws(xw.get())) {
                    if (!xw->is_closing) {
                        close_xwayland_with_fade(xw.get());
                    }
                    return true;
                }
            }
        }
        return false;
    }

void WlrootsBackend::sync_focus_for_workspace(uint32_t ws_id) noexcept {
        sync_dock_layer_visibility();
        if (m_suppress_workspace_focus_sync) {
            return;
        }
        auto on_ws_top = [ws_id](const ToplevelWrapper* w) {
            if (!w) return false;
            return w->workspace_id == ws_id ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == ws_id;
        };
        auto on_ws_xw = [ws_id](const XwaylandWrapper* w) {
            if (!w) return false;
            return w->workspace_id == ws_id ||
                   WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(w)) == ws_id;
        };

        if (m_active_toplevel && !on_ws_top(m_active_toplevel)) {
            m_active_toplevel = nullptr;
        }
        if (m_active_xwayland && !on_ws_xw(m_active_xwayland)) {
            m_active_xwayland = nullptr;
        }
        if (!m_active_toplevel && !m_active_xwayland) {
            ToplevelWrapper* top_ws = nullptr;
            for (const auto& w : m_toplevels) {
                if (w && on_ws_top(w.get()) &&
                    w->state_machine.state() != WindowState::Minimized &&
                    !w->is_closing) {
                    top_ws = w.get();
                }
            }
            if (top_ws && top_ws->toplevel && top_ws->toplevel->base && top_ws->toplevel->base->surface) {
                m_active_toplevel = top_ws;
                FocusManager::instance().set_keyboard_focus(top_ws->toplevel->base->surface);
                if (TinexusServer::instance()) {
                    std::string app_id_str = top_ws->toplevel->app_id ? get_canonical_app_id(top_ws->toplevel->app_id) : "";
                    std::string title_str = top_ws->toplevel->title ? top_ws->toplevel->title : app_id_str;
                    TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, top_ws->is_fullscreen);
                }
                return;
            }
            XwaylandWrapper* xw_ws = nullptr;
            for (const auto& xw : m_xwayland_surfaces) {
                if (xw && on_ws_xw(xw.get()) &&
                    xw->state_machine.state() != WindowState::Minimized &&
                    !xw->is_closing) {
                    xw_ws = xw.get();
                }
            }
            if (xw_ws && xw_ws->xsurface && xw_ws->xsurface->surface) {
                m_active_xwayland = xw_ws;
                FocusManager::instance().set_keyboard_focus(xw_ws->xsurface->surface);
                if (TinexusServer::instance()) {
                    std::string app_id_str = xw_ws->xsurface->c_class ? get_canonical_app_id(xw_ws->xsurface->c_class) : "";
                    std::string title_str = xw_ws->xsurface->title ? xw_ws->xsurface->title : app_id_str;
                    TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, xw_ws->is_fullscreen);
                }
            } else {
                FocusManager::instance().set_keyboard_focus(nullptr);
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_focused_window("", "", false, false);
                }
            }
        }
    }

SnapMode WlrootsBackend::detect_snap_zone(double cx, double cy, struct wlr_output* out) const {
        if (!out) return SnapMode::None;
        OutputGeometry out_geom = get_output_geometry(out);
        if (out_geom.logical_width <= 0 || out_geom.logical_height <= 0) return SnapMode::None;

        const int edge_thresh = 16;
        const int corner_thresh = 64;

        // Top edge trigger: activate snap when cursor reaches the usable work area boundary (below TopBar) + threshold tolerance
        const int32_t top_trigger_boundary = out_geom.work_y + edge_thresh;
        if (cy <= top_trigger_boundary) {
            if (cx <= out_geom.global_x + corner_thresh) return SnapMode::TopLeft;
            if (cx >= out_geom.global_x + out_geom.logical_width - corner_thresh) return SnapMode::TopRight;
            return SnapMode::Top;
        }
        if (cy >= out_geom.global_y + out_geom.logical_height - edge_thresh) {
            if (cx <= out_geom.global_x + corner_thresh) return SnapMode::BottomLeft;
            if (cx >= out_geom.global_x + out_geom.logical_width - corner_thresh) return SnapMode::BottomRight;
            return SnapMode::None;
        }
        if (cx <= out_geom.global_x + edge_thresh) {
            if (cy <= out_geom.global_y + corner_thresh) return SnapMode::TopLeft;
            if (cy >= out_geom.global_y + out_geom.logical_height - corner_thresh) return SnapMode::BottomLeft;
            return SnapMode::Left;
        }
        if (cx >= out_geom.global_x + out_geom.logical_width - edge_thresh) {
            if (cy <= out_geom.global_y + corner_thresh) return SnapMode::TopRight;
            if (cy >= out_geom.global_y + out_geom.logical_height - corner_thresh) return SnapMode::BottomRight;
            return SnapMode::Right;
        }

        return SnapMode::None;
    }

void WlrootsBackend::toplevel_set_fullscreen(ToplevelWrapper* wrapper, bool fullscreen) {
        log::info("[FullscreenDebug] toplevel_set_fullscreen() called: wrapper={}, app_id='{}', requested_fullscreen={}, is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->toplevel && wrapper->toplevel->app_id) ? wrapper->toplevel->app_id : "unknown",
                  fullscreen,
                  wrapper ? wrapper->is_fullscreen : false);
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->initialized || !wrapper->scene_tree) return;
        const bool protocol_stuck_fs = !fullscreen &&
            (wrapper->toplevel->current.fullscreen || wrapper->toplevel->requested.fullscreen);
        if (wrapper->is_fullscreen == fullscreen && !protocol_stuck_fs) {
            if (fullscreen) {
                uint32_t fs_id = WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper));
                if (fs_id != 0) WorkspaceManager::instance().switch_workspace(fs_id);
                struct wlr_output* out = get_output_for_toplevel(wrapper);
                OutputGeometry out_geom = get_output_geometry(out);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, out_geom.global_x, out_geom.global_y);
            }
            wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
            return;
        }
        wrapper->is_fullscreen = fullscreen;
        if (fullscreen) {
            const uint64_t pre_anim_id = reinterpret_cast<uint64_t>(wrapper);
            if (has_active_diffusion(pre_anim_id)) {
                AnimationManager::instance().cancel_animation(pre_anim_id);
                cleanup_diffusion_state(pre_anim_id, true);
            }
            if (!wrapper->is_maximized) {
                wrapper->saved_x = wrapper->scene_tree->node.x;
                wrapper->saved_y = wrapper->scene_tree->node.y;
                wrapper->saved_width = wrapper->toplevel->base->current.geometry.width;
                wrapper->saved_height = wrapper->toplevel->base->current.geometry.height;
                if (wrapper->saved_width <= 0 && wrapper->toplevel->base->surface) {
                    wrapper->saved_width = wrapper->toplevel->base->surface->current.width;
                }
                if (wrapper->saved_height <= 0 && wrapper->toplevel->base->surface) {
                    wrapper->saved_height = wrapper->toplevel->base->surface->current.height;
                }
                if (wrapper->saved_width <= 0) wrapper->saved_width = 800;
                if (wrapper->saved_height <= 0) wrapper->saved_height = 600;
                wrapper->state_machine.update_floating_geometry(wrapper->saved_x, wrapper->saved_y, wrapper->saved_width, wrapper->saved_height);
            }
            wrapper->was_maximized_before_fullscreen = wrapper->is_maximized;
            const auto* cur_ws = WorkspaceManager::instance().get_workspace(wrapper->workspace_id);
            if (!cur_ws || cur_ws->kind != WorkspaceKind::Fullscreen) {
                wrapper->restore_workspace_id = wrapper->workspace_id;
            }
            struct wlr_output* out = get_output_for_toplevel(wrapper);
            OutputGeometry out_geom = get_output_geometry(out);
            WindowBox output_box = out_geom.full_box();
            wrapper->state_machine.request_fullscreen(output_box);

            struct wlr_scene_tree* fs_tree = m_scene_tree_normal ? wlr_scene_tree_create(m_scene_tree_normal) : nullptr;
            std::string label = (wrapper->toplevel->app_id && wrapper->toplevel->app_id[0])
                ? get_canonical_app_id(wrapper->toplevel->app_id)
                : ((wrapper->toplevel->title && wrapper->toplevel->title[0]) ? wrapper->toplevel->title : "Fullscreen");
            m_suppress_workspace_focus_sync = true;
            uint32_t fs_ws_id = WorkspaceManager::instance().promote_to_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->restore_workspace_id,
                wrapper->was_maximized_before_fullscreen,
                label,
                fs_tree);
            wrapper->workspace_id = fs_ws_id;
            m_suppress_workspace_focus_sync = false;
            if (fs_tree) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, fs_tree);
                wlr_scene_node_raise_to_top(&wrapper->scene_tree->node);
            } else {
                elevate_window_node(wrapper->scene_tree);
            }

            log::info("[Window] Fullscreen window to {}x{} at ({}, {})", output_box.width, output_box.height, output_box.x, output_box.y);
            wlr_scene_node_set_position(&wrapper->scene_tree->node, output_box.x, output_box.y);
            wlr_xdg_toplevel_set_fullscreen(wrapper->toplevel, true);
            wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, output_box.width), std::max(0, output_box.height));
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, true);
            }
            focus_toplevel(wrapper);
            mark_output_overlay_dirty(get_output_for_toplevel(wrapper), true);
        } else {
            m_suppress_workspace_focus_sync = true;
            const uint32_t restore_ws = WorkspaceManager::instance().exit_fullscreen_space(
                reinterpret_cast<uint64_t>(wrapper),
                wrapper->scene_tree,
                wrapper->restore_workspace_id,
                m_scene_tree_normal);
            wrapper->workspace_id = restore_ws;
            m_suppress_workspace_focus_sync = false;

            // Always clear XDG FULLSCREEN bit first even when restoring to Maximized
            wlr_xdg_toplevel_set_fullscreen(wrapper->toplevel, false);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_fullscreen(wrapper->foreign_handle, false);
            }
            if (wrapper->frame && wrapper->toplevel) {
                TinexusDecorationManager::instance().set_toplevel_fullscreen(wrapper->toplevel, false);
            }

            const bool restore_max = wrapper->is_maximized || wrapper->was_maximized_before_fullscreen;
            wrapper->was_maximized_before_fullscreen = false;
            if (restore_max) {
                wrapper->is_maximized = false;
                toplevel_set_maximized(wrapper, true, false);
            } else {
                wrapper->state_machine.request_restore();
                auto norm = wrapper->state_machine.geometry().normal_geom;
                if (norm.width <= 0) norm.width = wrapper->saved_width > 0 ? wrapper->saved_width : 800;
                if (norm.height <= 0) norm.height = wrapper->saved_height > 0 ? wrapper->saved_height : 600;
                log::info("[Window] Restore fullscreen window to {}x{} at ({}, {})", norm.width, norm.height, norm.x, norm.y);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, norm.x, norm.y);
                wlr_xdg_toplevel_set_size(wrapper->toplevel, std::max(0, norm.width), std::max(0, norm.height));
            }
            // KI-062: do not steal focus when a background fullscreen Space exits fullscreen.
            if (restore_ws == WorkspaceManager::instance().active_workspace_id()) {
                focus_toplevel(wrapper);
            }
            mark_output_overlay_dirty(get_output_for_toplevel(wrapper), true);
        }
        if (fullscreen && wrapper->frame && wrapper->toplevel) {
            TinexusDecorationManager::instance().set_toplevel_fullscreen(wrapper->toplevel, true);
        }
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
    }

void WlrootsBackend::begin_interactive_move(ToplevelWrapper* wrapper) {
        if (!wrapper || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Move;
        m_grabbed_toplevel = wrapper;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        elevate_window_node(wrapper->scene_tree);
        log::info("[Window] Started interactive move grab");
    }

void WlrootsBackend::begin_interactive_resize(ToplevelWrapper* wrapper, uint32_t edges) {
        if (!wrapper || !wrapper->toplevel || !is_xdg_surface_initialized(wrapper->toplevel->base) || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Resize;
        m_grabbed_toplevel = wrapper;
        m_grab_edges = edges;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_geobox = wrapper->toplevel->base->current.geometry;
        if (m_grab_geobox.width <= 0) {
            m_grab_geobox.width = 800;
        }
        if (m_grab_geobox.height <= 0) {
            m_grab_geobox.height = 600;
        }

        wlr_xdg_toplevel_set_resizing(wrapper->toplevel, true);
        wlr_xdg_surface_schedule_configure(wrapper->toplevel->base);
        set_cursor_for_resize_edges(edges);
        log::info("[Window] Started interactive resize grab (edges={})", edges);
    }

void WlrootsBackend::handle_toplevel_request_move(struct wl_listener* listener, void* data) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_move);
        wrapper->backend->begin_interactive_move(wrapper);
    }

void WlrootsBackend::handle_toplevel_request_resize(struct wl_listener* listener, void* data) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_resize);
        auto* event = static_cast<struct wlr_xdg_toplevel_resize_event*>(data);
        wrapper->backend->begin_interactive_resize(wrapper, event->edges);
    }

void WlrootsBackend::begin_xwayland_interactive_move(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->scene_tree) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Move;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_xwayland = wrapper;
        m_grabbed_toplevel = nullptr;
        elevate_window_node(wrapper->scene_tree);
        log::info("[XWayland] Started interactive move grab for wrapper {}", static_cast<void*>(wrapper));
    }

void WlrootsBackend::begin_xwayland_interactive_resize(XwaylandWrapper* wrapper, uint32_t edges) {
        if (!wrapper || !wrapper->scene_tree || !wrapper->xsurface) return;
        AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(wrapper));
        apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, 1.0, 1.0);
        wrapper->opacity = 1.0;
        m_cursor_mode = CursorMode::Resize;
        m_grab_x = m_cursor->x;
        m_grab_y = m_cursor->y;
        m_grab_geo_x = wrapper->scene_tree->node.x;
        m_grab_geo_y = wrapper->scene_tree->node.y;
        m_grab_geobox.width = wrapper->xsurface->width > 0 ? wrapper->xsurface->width : 800;
        m_grab_geobox.height = wrapper->xsurface->height > 0 ? wrapper->xsurface->height : 600;
        m_grab_edges = edges;
        m_grab_xwayland = wrapper;
        m_grabbed_toplevel = nullptr;

        set_cursor_for_resize_edges(edges);
        log::info("[XWayland] Started interactive resize grab (edges={})", edges);
    }

void WlrootsBackend::handle_xwayland_server_start(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_server_start);
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        log::info("[XWayland] Server starting; cleared readiness state.");
    }

void WlrootsBackend::handle_xwayland_server_destroy(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_server_destroy);
        if (self->m_xwayland_server_start.link.next) {
            wl_list_remove(&self->m_xwayland_server_start.link);
            self->m_xwayland_server_start.link.next = nullptr;
        }
        if (self->m_xwayland_server_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_server_destroy.link);
            self->m_xwayland_server_destroy.link.next = nullptr;
        }
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        log::info("[XWayland] Server destroyed; cleared readiness state.");
    }

void WlrootsBackend::handle_xwayland_destroy_event(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_destroy);
        if (self->m_xwayland_ready.link.next) {
            wl_list_remove(&self->m_xwayland_ready.link);
            self->m_xwayland_ready.link.next = nullptr;
        }
        if (self->m_xwayland_new_surface.link.next) {
            wl_list_remove(&self->m_xwayland_new_surface.link);
            self->m_xwayland_new_surface.link.next = nullptr;
        }
        if (self->m_xwayland_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_destroy.link);
            self->m_xwayland_destroy.link.next = nullptr;
        }
        if (self->m_xwayland_server_start.link.next) {
            wl_list_remove(&self->m_xwayland_server_start.link);
            self->m_xwayland_server_start.link.next = nullptr;
        }
        if (self->m_xwayland_server_destroy.link.next) {
            wl_list_remove(&self->m_xwayland_server_destroy.link);
            self->m_xwayland_server_destroy.link.next = nullptr;
        }
        self->m_xwayland_is_ready = false;
        self->m_last_xwayland_workareas.clear();
        self->m_xwayland = nullptr;
        log::info("[XWayland] XWayland destroyed.");
    }

void WlrootsBackend::handle_xwayland_ready(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_ready);
        const char* disp = self->m_xwayland ? self->m_xwayland->display_name : nullptr;
        log::info("[XWayland] Server is READY on DISPLAY='{}'", disp ? disp : "null");
        if (disp) {
            self->propagate_display_env(disp);
        }
        if (self->m_xwayland) {
            self->m_xwayland_is_ready = true;
            self->m_last_xwayland_workareas.clear();
            if (self->m_seat) {
                wlr_xwayland_set_seat(self->m_xwayland, self->m_seat);
                log::info("[XWayland] Bound seat0 to XWayland for clipboard & selection sync.");
            }
            self->update_xwayland_workareas();
        }
        if (self->m_cursor_mgr && self->m_xwayland) {
            struct wlr_xcursor* xc = wlr_xcursor_manager_get_xcursor(self->m_cursor_mgr, "default", 1.0f);
            if (xc && xc->image_count > 0) {
                struct wlr_xcursor_image* img = xc->images[0];
                wlr_xwayland_set_cursor(self->m_xwayland, img->buffer, img->width * 4,
                                        img->width, img->height, img->hotspot_x, img->hotspot_y);
            }
        }
    }

void WlrootsBackend::handle_xwayland_associate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, associate);
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        if (!xsurface || !xsurface->surface) return;

        log::info("[XWayland] Surface associate: class='{}' title='{}'",
                  xsurface->c_class ? xsurface->c_class : "",
                  xsurface->title ? xsurface->title : "");

        wrapper->map.notify = handle_xwayland_map;
        wl_signal_add(&xsurface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = handle_xwayland_unmap;
        wl_signal_add(&xsurface->surface->events.unmap, &wrapper->unmap);

        struct wlr_scene_tree* parent = WorkspaceManager::instance().get_workspace_scene_tree(wrapper->workspace_id);
        if (!parent) parent = wrapper->backend->m_scene_tree_normal;
        if (!parent) parent = &wrapper->backend->m_scene->tree;

        wrapper->client_scene_tree = wlr_scene_subsurface_tree_create(parent, xsurface->surface);
        wrapper->scene_tree = wrapper->client_scene_tree;
        if (wrapper->client_scene_tree) {
            wrapper->client_scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
                XwaylandWrapper* wrap = wl_container_of(l, wrap, client_scene_tree_destroy);
                safe_remove_listener(wrap->client_scene_tree_destroy);
                if (wrap->xsurface && wrap->xsurface->data == wrap->client_scene_tree) {
                    wrap->xsurface->data = nullptr;
                }
                if (wrap->scene_tree == wrap->client_scene_tree) {
                    wrap->scene_tree = nullptr;
                }
                wrap->client_scene_tree = nullptr;
            };
            wl_signal_add(&wrapper->client_scene_tree->node.events.destroy, &wrapper->client_scene_tree_destroy);
            xsurface->data = wrapper->client_scene_tree;
            wlr_scene_node_set_position(&wrapper->client_scene_tree->node, xsurface->x, xsurface->y);
        }
    }

void WlrootsBackend::handle_xwayland_dissociate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, dissociate);
        log::info("[XWayland] Surface dissociate");
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->frame) {
            wrapper->backend->detach_xwayland_ssd_frame(wrapper);
        }
        safe_remove_listener(wrapper->client_scene_tree_destroy);
        if (wrapper->scene_tree) {
            wlr_scene_node_destroy(&wrapper->scene_tree->node);
            wrapper->scene_tree = nullptr;
        }
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->client_scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        wrapper->client_scene_tree = nullptr;
    }

void WlrootsBackend::handle_xwayland_map(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, map);
        wrapper->close_diffusion_triggered = false;
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        const char* app_class = xsurface->c_class ? xsurface->c_class : "x11-app";
        log::info("[XWayland] Toplevel mapped — class='{}' title='{}' ({}, {}) {}x{}",
                  app_class, xsurface->title ? xsurface->title : "",
                  xsurface->x, xsurface->y, xsurface->width, xsurface->height);

        int32_t init_w = xsurface->width > 0 ? xsurface->width : 800;
        int32_t init_h = xsurface->height > 0 ? xsurface->height : 600;

        struct wlr_output* out = wrapper->backend->get_output_for_xwayland(wrapper);
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            WorkArea wa = wrapper->backend->get_output_work_area(out);
            if (wa.width > 0 && wa.height > 0) {
                int32_t cur_x = xsurface->x;
                int32_t cur_y = xsurface->y;
                if (cur_x == 0 && cur_y == 0) {
                    const auto [cx, cy] = wrapper->backend->compute_cascade_position(
                        out, init_w, init_h, wrapper->workspace_id, wrapper);
                    cur_x = cx;
                    cur_y = cy;
                } else {
                    int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                    int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                    cur_x = std::clamp(cur_x, wa.x, std::max(wa.x, max_x));
                    cur_y = std::clamp(cur_y, wa.y, std::max(wa.y, max_y));
                }
                if (wrapper->scene_tree) {
                    wlr_scene_node_set_position(&wrapper->scene_tree->node, cur_x, cur_y);
                }
                wlr_xwayland_surface_configure(xsurface, cur_x, cur_y, init_w, init_h);
            }
        }

        // Attach SSD frame (Decoration-2: VLC/XWayland support)
        if (!wrapper->frame) {
            wrapper->backend->attach_xwayland_ssd_frame(wrapper);
        }

        if (wrapper->scene_tree &&
            !wrapper->is_maximized && !wrapper->is_fullscreen &&
            wrapper->state_machine.snap_mode() == SnapMode::None) {
            wrapper->state_machine.update_floating_geometry(
                wrapper->scene_tree->node.x,
                wrapper->scene_tree->node.y,
                init_w,
                init_h
            );
        }

        std::string app_id_str = get_canonical_app_id(app_class);
        const bool is_transient = (xsurface->parent != nullptr) || xsurface->override_redirect;
        const bool diffusion_eligible = !is_transient && !wrapper->is_fullscreen &&
                                    !wrapper->backend->m_is_locked &&
                                    wrapper->backend->matches_pending_launch(app_id_str);
        const uint32_t launch_target_ws = (!is_transient && !wrapper->is_fullscreen && wrapper->backend)
            ? wrapper->backend->take_pending_launch_workspace(app_id_str)
            : 0;
        if (wrapper->backend) {
            wrapper->backend->clear_pending_launch_for_app(app_id_str);
        }
        bool launched_in_bg_ws = false;
        const bool launched_from_overview = (launch_target_ws > 0);
        if (launch_target_ws > 0 && wrapper->backend && wrapper->scene_tree) {
            auto& ws_mgr = WorkspaceManager::instance();
            const Workspace* target_ws = ws_mgr.get_workspace(launch_target_ws);
            struct wlr_scene_tree* target_tree = ws_mgr.get_workspace_scene_tree(launch_target_ws);
            if (target_ws && target_ws->kind == WorkspaceKind::Desktop && target_tree) {
                if (wrapper->workspace_id != launch_target_ws) {
                    wrapper->workspace_id = launch_target_ws;
                    wrapper->restore_workspace_id = launch_target_ws;
                    ws_mgr.add_window_to_workspace(launch_target_ws, reinterpret_cast<uint64_t>(wrapper));
                    wrapper->backend->restore_window_node(wrapper->scene_tree, launch_target_ws);
                    wlr_scene_node_set_enabled(&target_tree->node,
                                               target_ws->is_active || ws_mgr.has_active_animation());
                    log::info("[Workspace] Routed newly mapped XWayland window '{}' directly to workspace {}",
                              app_id_str, launch_target_ws);
                }
                launched_in_bg_ws = (launch_target_ws != ws_mgr.active_workspace_id());
            }
        }
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_started(app_id_str);
        }

        if (wrapper->scene_tree && !wrapper->backend->m_is_locked && !wrapper->is_fullscreen) {
            const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            const int32_t total_w = init_w + (wrapper->frame ? 2 : 0);
            const int32_t total_h = init_h + (wrapper->frame ? 30 : 0);
            if (launched_in_bg_ws || launched_from_overview) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(init_w, init_h);
                }
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                wrapper->opacity = 1.0;
            } else {
            bool started_diffusion = false;
            if (diffusion_eligible && out && wrapper->backend) {
                if (wrapper->is_maximized) {
                    const WorkArea wa = wrapper->backend->get_output_work_area(out);
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    int32_t buf_w = init_w;
                    int32_t buf_h = init_h;
                    get_scene_tree_max_buffer_size(wrapper->scene_tree, buf_w, buf_h);
                    const bool size_ready = (wa.width > 0 && wa.height > 0 &&
                                             std::abs(init_w - client_wa.width) <= 2 &&
                                             std::abs(init_h - client_wa.height) <= 2 &&
                                             std::abs(buf_w - client_wa.width) <= 2 &&
                                             std::abs(buf_h - client_wa.height) <= 2);
                    if (size_ready) {
                        AnimationManager::instance().cancel_animation(anim_id);
                        if (wrapper->frame) {
                            wrapper->frame->update_geometry(init_w, init_h);
                        }
                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, wa.x, wa.y);
                        const DiffusionRect max_rect{
                            static_cast<double>(wa.x),
                            static_cast<double>(wa.y),
                            static_cast<double>(wa.width),
                            static_cast<double>(wa.height)
                        };
                        started_diffusion = wrapper->backend->start_diffusion_open_animation(
                            anim_id, wrapper->scene_tree, out, max_rect, DiffusionPadding{}, 0, 0, true);
                    } else if (wa.width > 0 && wa.height > 0) {
                        wrapper->backend->defer_maximized_diffusion(
                            anim_id, wrapper->scene_tree, out, wa, client_wa, true);
                        started_diffusion = true;
                    }
                } else {
                    if (wrapper->frame) {
                        wrapper->frame->update_geometry(init_w, init_h);
                    }
                    const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                             wrapper->frame->shadow_tree->node.enabled);
                    const DiffusionPadding pad = has_shadow
                        ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowTop),
                                       static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowBottom)}
                        : DiffusionPadding{};
                    const DiffusionRect win_rect{
                        static_cast<double>(wrapper->scene_tree->node.x),
                        static_cast<double>(wrapper->scene_tree->node.y),
                        static_cast<double>(total_w),
                        static_cast<double>(total_h)
                    };
                    started_diffusion = wrapper->backend->start_diffusion_open_animation(
                        anim_id, wrapper->scene_tree, out, win_rect, pad, 0, 0, true);
                }
            }
            if (!started_diffusion) {
                const int32_t target_x = wrapper->scene_tree->node.x;
                const int32_t target_y = wrapper->scene_tree->node.y;
                constexpr double kStartScale = 0.94;
                constexpr int32_t kOpenLiftPx = 10;
                const int32_t init_ox = static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t init_oy = static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));

                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x + init_ox, target_y + kOpenLiftPx + init_oy);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Open,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.250,
                    .start_geom = {target_x, target_y + kOpenLiftPx, total_w, total_h},
                    .target_geom = {target_x, target_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [wrapper, total_w, total_h](const WindowAnimation& a) {
                        if (wrapper && wrapper->scene_tree) {
                            const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                            const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, a.current_geom.x + ox, a.current_geom.y + oy);
                            apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, a.current_scale, a.current_opacity);
                            wrapper->opacity = a.current_opacity;
                        }
                    },
                    .on_complete = [wrapper, target_x, target_y](const WindowAnimation&) {
                        if (wrapper && wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x, target_y);
                            apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                            wrapper->opacity = 1.0;
                        }
                    }
                });
            }
            }
        }

        if (wrapper->backend && wrapper->backend->m_foreign_toplevel_mgr && !wrapper->foreign_handle) {
            wrapper->backend->setup_foreign_toplevel_for_xwayland(wrapper);
        }

        if (wrapper->backend && wrapper->xsurface && wrapper->xsurface->parent) {
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, nullptr, wrapper->xsurface->parent);
        }
        if (launched_in_bg_ws || launched_from_overview) {
            wrapper->backend->capture_window_thumbnail(wrapper, true);
            wrapper->backend->schedule_workspace_windows_notify();
            wrapper->backend->mark_all_outputs_overlay_dirty(true);
            wrapper->backend->schedule_all_outputs_frame();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        } else {
            wrapper->backend->focus_xwayland(wrapper);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_xwayland_unmap(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        log::info("[XWayland] Toplevel unmapped");
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (wrapper->backend) {
            wrapper->backend->try_start_close_diffusion_for_xwayland(wrapper);
            wrapper->backend->discard_pending_close_snapshot(anim_id);
            wrapper->backend->cleanup_diffusion_state(anim_id, false);
        }
        AnimationManager::instance().cancel_animation(anim_id);
        if (wrapper->frame) {
            wrapper->backend->detach_xwayland_ssd_frame(wrapper);
        }
        if (wrapper->scene_tree) {
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
        }
    }

void WlrootsBackend::handle_xwayland_request_configure(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_configure);
        auto* ev = static_cast<struct wlr_xwayland_surface_configure_event*>(data);
        const WindowAnimation* active_anim =
            AnimationManager::instance().get_animation(reinterpret_cast<uint64_t>(wrapper));
        const bool morph_anim_active = active_anim && !active_anim->finished &&
            (active_anim->type == WindowAnimationType::Maximize ||
             active_anim->type == WindowAnimationType::Unmaximize ||
             active_anim->type == WindowAnimationType::Snap);
        if (wrapper && wrapper->backend && wrapper->is_maximized && !wrapper->is_fullscreen) {
            struct wlr_output* out = wrapper->backend->get_output_for_xwayland(wrapper);
            if (!out && !wrapper->backend->m_outputs.empty()) {
                out = wrapper->backend->m_outputs.front()->get_wlr_output();
            }
            if (out) {
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0) {
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    wlr_xwayland_surface_configure(ev->surface, wa.x, wa.y, client_wa.width, client_wa.height);
                    if (morph_anim_active) {
                        apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
                    } else {
                        if (wrapper->scene_tree) {
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, wa.x, wa.y);
                        }
                        if (wrapper->frame) {
                            wrapper->frame->update_geometry(client_wa.width, client_wa.height);
                        }
                    }
                    return;
                }
            }
        }
        wlr_xwayland_surface_configure(ev->surface, ev->x, ev->y, ev->width, ev->height);
        if (morph_anim_active) {
            apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
        } else {
            if (wrapper->scene_tree) {
                wlr_scene_node_set_position(&wrapper->scene_tree->node, ev->x, ev->y);
            }
            if (wrapper->frame && ev->width > 0 && ev->height > 0) {
                wrapper->frame->update_geometry(ev->width, ev->height);
            }
        }
    }

void WlrootsBackend::handle_xwayland_request_move(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_move);
        wrapper->backend->begin_xwayland_interactive_move(wrapper);
    }

void WlrootsBackend::handle_xwayland_request_resize(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_resize);
        auto* ev = static_cast<struct wlr_xwayland_resize_event*>(data);
        wrapper->backend->begin_xwayland_interactive_resize(wrapper, ev ? ev->edges : 0);
    }

void WlrootsBackend::handle_xwayland_request_maximize(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_maximize);
        bool should_max = !wrapper->is_maximized;
        const bool is_mapped = (wrapper->xsurface && wrapper->xsurface->surface && wrapper->xsurface->surface->mapped);
        wrapper->backend->xwayland_set_maximized(wrapper, should_max, is_mapped);
    }

void WlrootsBackend::handle_xwayland_request_fullscreen(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_fullscreen);
        const bool requested = (wrapper && wrapper->xsurface) ? wrapper->xsurface->fullscreen : false;
        log::info("[FullscreenDebug] handle_xwayland_request_fullscreen: wrapper={}, class='{}', requested={}, current_is_fullscreen={}",
                  static_cast<void*>(wrapper),
                  (wrapper && wrapper->xsurface && wrapper->xsurface->c_class) ? wrapper->xsurface->c_class : "unknown",
                  requested,
                  wrapper ? wrapper->is_fullscreen : false);
        if (wrapper && wrapper->backend) {
            wrapper->backend->xwayland_set_fullscreen(wrapper, requested);
        }
    }

void WlrootsBackend::handle_xwayland_request_minimize(struct wl_listener* listener, void* data) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_minimize);
        auto* ev = static_cast<struct wlr_xwayland_minimize_event*>(data);
        wrapper->backend->xwayland_set_minimized(wrapper, ev ? ev->minimize : true);
    }

void WlrootsBackend::handle_xwayland_request_activate(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, request_activate);
        if (wrapper->backend && wrapper->xsurface && wrapper->xsurface->parent) {
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, nullptr, wrapper->xsurface->parent);
        }
        wrapper->backend->focus_xwayland(wrapper);
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
    }

void WlrootsBackend::handle_xwayland_set_title(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, set_title);
        if (wrapper->xsurface && wrapper->xsurface->title) {
            log::debug("[XWayland] Title set to '{}'", wrapper->xsurface->title);
            if (wrapper->foreign_handle) {
                wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, wrapper->xsurface->title);
            }
            if (wrapper->ext_foreign_handle) {
                struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
                ext_st.title = wrapper->xsurface->title;
                ext_st.app_id = wrapper->xsurface->c_class;
                wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
            }
            std::string app_id_str = wrapper->xsurface->c_class ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
            std::string title_str = wrapper->xsurface->title[0] ? std::string(wrapper->xsurface->title) : app_id_str;
            WorkspaceManager::instance().update_fullscreen_space_label(
                reinterpret_cast<uint64_t>(wrapper), title_str);
            if (wrapper->backend && wrapper->backend->m_active_xwayland == wrapper && TinexusServer::instance()) {
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            }
        }
    }

void WlrootsBackend::handle_xwayland_set_class(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, set_class);
        if (wrapper->xsurface && wrapper->xsurface->c_class) {
            log::debug("[XWayland] Class set to '{}'", wrapper->xsurface->c_class);
        }
    }

void WlrootsBackend::handle_xwayland_destroy(struct wl_listener* listener, void* /*data*/) {
        XwaylandWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        WlrootsBackend* backend = wrapper->backend;
        log::info("[XWayland] Toplevel destroyed: wrapper={}", static_cast<void*>(wrapper));

        // Cancel any active open/close fade animation first to prevent UAF callbacks
        const uint64_t xw_anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (backend) {
            backend->try_start_close_diffusion_for_xwayland(wrapper);
            backend->discard_pending_close_snapshot(xw_anim_id);
            backend->cleanup_diffusion_state(xw_anim_id, false);
        }
        AnimationManager::instance().cancel_animation(xw_anim_id);

        if (wrapper->frame && backend) {
            backend->detach_xwayland_ssd_frame(wrapper);
        }
        safe_remove_listener(wrapper->client_scene_tree_destroy);
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->client_scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        wrapper->client_scene_tree = nullptr;

        if (backend) {
            backend->cleanup_foreign_toplevel_xwayland(wrapper);
            backend->release_window_thumbnail(reinterpret_cast<uint64_t>(wrapper));
        }

        std::string app_id_str = (wrapper->xsurface && wrapper->xsurface->c_class)
            ? get_canonical_app_id(wrapper->xsurface->c_class) : "";
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_closed(app_id_str);
        }

        const uint64_t win_id = reinterpret_cast<uint64_t>(wrapper);
        if (WorkspaceManager::instance().find_fullscreen_space_for_window(win_id) != 0) {
            WorkspaceManager::instance().demote_fullscreen_space(win_id, false);
        }
        WorkspaceManager::instance().remove_window_from_workspace(win_id);
        if (wrapper->surface_id != 0) {
            SurfaceManager::instance().remove_surface(wrapper->surface_id);
            wrapper->surface_id = 0;
        }

        if (backend) {
            backend->remove_focus_mru(wrapper);
        }
        if (backend && backend->m_active_xwayland == wrapper) {
            backend->m_active_xwayland = nullptr;
        }
        if (backend && backend->m_grab_xwayland == wrapper) {
            backend->m_grab_xwayland = nullptr;
            backend->m_cursor_mode = CursorMode::Passthrough;
        }

        if (wrapper->associate.link.next) { wl_list_remove(&wrapper->associate.link); wrapper->associate.link.next = nullptr; }
        if (wrapper->dissociate.link.next) { wl_list_remove(&wrapper->dissociate.link); wrapper->dissociate.link.next = nullptr; }
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->destroy.link.next) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_configure.link.next) { wl_list_remove(&wrapper->request_configure.link); wrapper->request_configure.link.next = nullptr; }
        if (wrapper->request_move.link.next) { wl_list_remove(&wrapper->request_move.link); wrapper->request_move.link.next = nullptr; }
        if (wrapper->request_resize.link.next) { wl_list_remove(&wrapper->request_resize.link); wrapper->request_resize.link.next = nullptr; }
        if (wrapper->request_maximize.link.next) { wl_list_remove(&wrapper->request_maximize.link); wrapper->request_maximize.link.next = nullptr; }
        if (wrapper->request_minimize.link.next) { wl_list_remove(&wrapper->request_minimize.link); wrapper->request_minimize.link.next = nullptr; }
        if (wrapper->request_fullscreen.link.next) { wl_list_remove(&wrapper->request_fullscreen.link); wrapper->request_fullscreen.link.next = nullptr; }
        if (wrapper->request_activate.link.next) { wl_list_remove(&wrapper->request_activate.link); wrapper->request_activate.link.next = nullptr; }
        if (wrapper->set_title.link.next) { wl_list_remove(&wrapper->set_title.link); wrapper->set_title.link.next = nullptr; }
        if (wrapper->set_class.link.next) { wl_list_remove(&wrapper->set_class.link); wrapper->set_class.link.next = nullptr; }
        if (wrapper->assigned_output_destroy.link.next) { wl_list_remove(&wrapper->assigned_output_destroy.link); wrapper->assigned_output_destroy.link.next = nullptr; }
        wrapper->tracked_assigned_output = nullptr;

        if (backend) {
            auto& list = backend->m_xwayland_surfaces;
            for (auto it = list.begin(); it != list.end(); ++it) {
                if (it->get() == wrapper) {
                    list.erase(it);
                    break;
                }
            }
            backend->restore_top_window_focus();
        }
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_state();
        }
    }

void WlrootsBackend::handle_unmanaged_associate(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, associate);
        struct wlr_xwayland_surface* xsurface = wrapper->xsurface;
        if (!xsurface || !xsurface->surface) return;
        log::info("[XWayland] Unmanaged associate: ({}, {}) {}x{}",
                  xsurface->x, xsurface->y, xsurface->width, xsurface->height);

        wrapper->map.notify = handle_unmanaged_map;
        wl_signal_add(&xsurface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = handle_unmanaged_unmap;
        wl_signal_add(&xsurface->surface->events.unmap, &wrapper->unmap);

        struct wlr_scene_tree* parent = wrapper->backend->m_scene_tree_top;
        if (!parent) parent = &wrapper->backend->m_scene->tree;

        wrapper->scene_tree = wlr_scene_subsurface_tree_create(parent, xsurface->surface);
        if (wrapper->scene_tree) {
            wrapper->scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
                XwaylandUnmanagedWrapper* wrap = wl_container_of(l, wrap, scene_tree_destroy);
                safe_remove_listener(wrap->scene_tree_destroy);
                if (wrap->xsurface && wrap->xsurface->data == wrap->scene_tree) {
                    wrap->xsurface->data = nullptr;
                }
                wrap->scene_tree = nullptr;
            };
            wl_signal_add(&wrapper->scene_tree->node.events.destroy, &wrapper->scene_tree_destroy);
            xsurface->data = wrapper->scene_tree;
            wlr_scene_node_set_position(&wrapper->scene_tree->node, xsurface->x, xsurface->y);
        }
    }

void WlrootsBackend::handle_unmanaged_dissociate(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, dissociate);
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        safe_remove_listener(wrapper->scene_tree_destroy);
        if (wrapper->scene_tree) {
            wlr_scene_node_destroy(&wrapper->scene_tree->node);
            if (wrapper->xsurface && wrapper->xsurface->data == wrapper->scene_tree) {
                wrapper->xsurface->data = nullptr;
            }
            wrapper->scene_tree = nullptr;
        }
    }

void WlrootsBackend::handle_unmanaged_map(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, map);
        if (wrapper->scene_tree && wrapper->xsurface) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, wrapper->xsurface->x, wrapper->xsurface->y);
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, true);
        }
    }

void WlrootsBackend::handle_unmanaged_unmap(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        if (wrapper->scene_tree) {
            wlr_scene_node_set_enabled(&wrapper->scene_tree->node, false);
        }
    }

void WlrootsBackend::handle_unmanaged_request_configure(struct wl_listener* listener, void* data) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, request_configure);
        auto* ev = static_cast<struct wlr_xwayland_surface_configure_event*>(data);
        wlr_xwayland_surface_configure(ev->surface, ev->x, ev->y, ev->width, ev->height);
        if (wrapper->scene_tree) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, ev->x, ev->y);
        }
    }

void WlrootsBackend::handle_unmanaged_set_geometry(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, set_geometry);
        if (wrapper->scene_tree && wrapper->xsurface) {
            wlr_scene_node_set_position(&wrapper->scene_tree->node, wrapper->xsurface->x, wrapper->xsurface->y);
        }
    }

void WlrootsBackend::handle_unmanaged_destroy(struct wl_listener* listener, void* /*data*/) {
        XwaylandUnmanagedWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        safe_remove_listener(wrapper->scene_tree_destroy);
        if (wrapper->xsurface && wrapper->xsurface->data == wrapper->scene_tree) {
            wrapper->xsurface->data = nullptr;
        }
        if (wrapper->associate.link.next) { wl_list_remove(&wrapper->associate.link); wrapper->associate.link.next = nullptr; }
        if (wrapper->dissociate.link.next) { wl_list_remove(&wrapper->dissociate.link); wrapper->dissociate.link.next = nullptr; }
        if (wrapper->map.link.next) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->destroy.link.next) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_configure.link.next) { wl_list_remove(&wrapper->request_configure.link); wrapper->request_configure.link.next = nullptr; }
        if (wrapper->set_geometry.link.next) { wl_list_remove(&wrapper->set_geometry.link); wrapper->set_geometry.link.next = nullptr; }

        auto& list = wrapper->backend->m_xwayland_unmanaged;
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->get() == wrapper) {
                list.erase(it);
                break;
            }
        }
    }

void WlrootsBackend::handle_xwayland_new_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_xwayland_new_surface);
        auto* xsurface = static_cast<struct wlr_xwayland_surface*>(data);
        if (!xsurface) return;

        if (xsurface->override_redirect) {
            log::info("[XWayland] New unmanaged surface (override_redirect=true)");
            auto unmanaged = std::make_unique<XwaylandUnmanagedWrapper>();
            unmanaged->xsurface = xsurface;
            unmanaged->backend = self;

            unmanaged->associate.notify = handle_unmanaged_associate;
            wl_signal_add(&xsurface->events.associate, &unmanaged->associate);

            unmanaged->dissociate.notify = handle_unmanaged_dissociate;
            wl_signal_add(&xsurface->events.dissociate, &unmanaged->dissociate);

            unmanaged->destroy.notify = handle_unmanaged_destroy;
            wl_signal_add(&xsurface->events.destroy, &unmanaged->destroy);

            unmanaged->request_configure.notify = handle_unmanaged_request_configure;
            wl_signal_add(&xsurface->events.request_configure, &unmanaged->request_configure);

            unmanaged->set_geometry.notify = handle_unmanaged_set_geometry;
            wl_signal_add(&xsurface->events.set_geometry, &unmanaged->set_geometry);

            if (xsurface->surface != nullptr) {
                handle_unmanaged_associate(&unmanaged->associate, nullptr);
            }

            self->m_xwayland_unmanaged.push_back(std::move(unmanaged));
            return;
        }

        const char* app_class = xsurface->c_class ? xsurface->c_class : "x11-window";
        log::info("[XWayland] New managed X11 toplevel (class='{}')", app_class);

        auto wrapper = std::make_unique<XwaylandWrapper>();
        wrapper->xsurface = xsurface;
        wrapper->backend = self;

        wrapper->surface_id = SurfaceManager::instance().create_surface(
            xsurface->pid,
            app_class
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::XwaylandSurface);

        auto& ws_mgr = WorkspaceManager::instance();
        wrapper->workspace_id = ws_mgr.active_workspace_id();
        ws_mgr.add_window_to_workspace(wrapper->workspace_id, reinterpret_cast<uint64_t>(wrapper.get()));

        wrapper->associate.notify = handle_xwayland_associate;
        wl_signal_add(&xsurface->events.associate, &wrapper->associate);

        wrapper->dissociate.notify = handle_xwayland_dissociate;
        wl_signal_add(&xsurface->events.dissociate, &wrapper->dissociate);

        wrapper->destroy.notify = handle_xwayland_destroy;
        wl_signal_add(&xsurface->events.destroy, &wrapper->destroy);

        wrapper->request_configure.notify = handle_xwayland_request_configure;
        wl_signal_add(&xsurface->events.request_configure, &wrapper->request_configure);

        wrapper->request_move.notify = handle_xwayland_request_move;
        wl_signal_add(&xsurface->events.request_move, &wrapper->request_move);

        wrapper->request_resize.notify = handle_xwayland_request_resize;
        wl_signal_add(&xsurface->events.request_resize, &wrapper->request_resize);

        wrapper->request_maximize.notify = handle_xwayland_request_maximize;
        wl_signal_add(&xsurface->events.request_maximize, &wrapper->request_maximize);

        wrapper->request_minimize.notify = handle_xwayland_request_minimize;
        wl_signal_add(&xsurface->events.request_minimize, &wrapper->request_minimize);

        wrapper->request_fullscreen.notify = handle_xwayland_request_fullscreen;
        wl_signal_add(&xsurface->events.request_fullscreen, &wrapper->request_fullscreen);

        wrapper->request_activate.notify = handle_xwayland_request_activate;
        wl_signal_add(&xsurface->events.request_activate, &wrapper->request_activate);

        wrapper->set_title.notify = handle_xwayland_set_title;
        wl_signal_add(&xsurface->events.set_title, &wrapper->set_title);

        wrapper->set_class.notify = handle_xwayland_set_class;
        wl_signal_add(&xsurface->events.set_class, &wrapper->set_class);

        if (xsurface->surface != nullptr) {
            handle_xwayland_associate(&wrapper->associate, nullptr);
        }

        self->m_xwayland_surfaces.push_back(std::move(wrapper));
    }


WlrootsBackend::WlrootsBackend(struct wl_display* display) : m_display(display) {}

WlrootsBackend::~WlrootsBackend() {
        shutdown();
    }

void WlrootsBackend::ensure_own_logind_session_active() noexcept {
        std::string sid;
        if (const char* env_sid = ::getenv("XDG_SESSION_ID"); env_sid && env_sid[0] != '\0') {
            sid = env_sid;
        } else {
            char* raw = nullptr;
            if (::sd_pid_get_session(::getpid(), &raw) >= 0 && raw) {
                sid = raw;
                std::free(raw);
            }
        }
        if (sid.empty()) return;
        sd_bus* sbus = nullptr;
        if (::sd_bus_open_system(&sbus) < 0 || !sbus) {
            if (sbus) ::sd_bus_unref(sbus);
            return;
        }
        sd_bus_error err = SD_BUS_ERROR_NULL;
        int r = ::sd_bus_call_method(
            sbus,
            "org.freedesktop.login1",
            "/org/freedesktop/login1",
            "org.freedesktop.login1.Manager",
            "ActivateSession",
            &err,
            nullptr,
            "s",
            sid.c_str());
        if (r >= 0) {
            log::info("[Session] Requested logind ActivateSession('{}') for VT handoff.", sid);
        } else {
            log::debug("[Session] ActivateSession('{}') returned: {}",
                       sid, err.message ? err.message : std::strerror(-r));
        }
        ::sd_bus_error_free(&err);
        ::sd_bus_unref(sbus);
    }

bool WlrootsBackend::initialize() {
        // Default wlroots logging to WLR_INFO to avoid flooding journald; allow opt-in via WLR_LOG_LEVEL.
        enum wlr_log_importance wlr_level = WLR_INFO;
        const char* wlr_level_name = "WLR_INFO";
        if (const char* env_lvl = std::getenv("WLR_LOG_LEVEL"); env_lvl && env_lvl[0] != '\0') {
            std::string lvl(env_lvl);
            std::transform(lvl.begin(), lvl.end(), lvl.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (lvl == "silent") {
                wlr_level = WLR_SILENT;
                wlr_level_name = "WLR_SILENT";
            } else if (lvl == "error") {
                wlr_level = WLR_ERROR;
                wlr_level_name = "WLR_ERROR";
            } else if (lvl == "debug") {
                wlr_level = WLR_DEBUG;
                wlr_level_name = "WLR_DEBUG";
            }
        }
        wlr_log_init(wlr_level, wlroots_log_callback);
        log::info("[Backend] wlroots logging initialized at {} level.", wlr_level_name);

        // Diagnostic inspection of DRI devices
        if (std::filesystem::exists("/dev/dri")) {
            log::info("[Backend] Scanning /dev/dri directory:");
            for (const auto& entry : std::filesystem::directory_iterator("/dev/dri")) {
                log::info("[Backend]   Device node: {}", entry.path().string());
            }
        } else {
            log::warn("[Backend] /dev/dri directory does not exist!");
        }

        if (std::filesystem::exists("/sys/class/drm")) {
            log::info("[Backend] Scanning /sys/class/drm connectors/cards:");
            for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm")) {
                log::info("[Backend]   DRM sysfs: {}", entry.path().filename().string());
            }
        } else {
            log::warn("[Backend] /sys/class/drm does not exist!");
        }

        log::info("[Backend] Initializing 4-tier wlroots backend + renderer pipeline (execv fallback enabled)...");

        const std::string user_tier_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/fallback_tier";

        auto clear_fallback_tier = [&]() {
            std::error_code ec;
            std::filesystem::remove(user_tier_path, ec);
            ::unsetenv("TINEXUS_DRM_SINGLE_GPU");
        };

        auto read_fallback_tier = [&]() -> int {
            std::ifstream ifs(user_tier_path);
            if (ifs.is_open()) {
                int val = 1;
                if (ifs >> val && val >= 1 && val <= 4) {
                    return val;
                }
            }
            return 1;
        };

        auto write_fallback_tier = [&](int next_tier) {
            try {
                std::filesystem::path p(user_tier_path);
                std::filesystem::create_directories(p.parent_path());
                std::ofstream ofs(user_tier_path, std::ios::trunc);
                if (ofs.is_open()) {
                    ofs << next_tier << "\n";
                    ofs.flush();
                    ofs.close();
                    int fd = ::open(user_tier_path.c_str(), O_RDONLY | O_CLOEXEC);
                    if (fd >= 0) {
                        ::fsync(fd);
                        ::close(fd);
                    }
                }
            } catch (const std::exception& e) {
                log::warn("[Renderer] Failed to write fallback tier '{}': {}", user_tier_path, e.what());
            } catch (...) {
                log::warn("[Renderer] Failed to write fallback tier '{}': unknown exception", user_tier_path);
            }
        };

        auto reexec_for_tier = [&](int next_tier) -> bool {
            write_fallback_tier(next_tier);
            log::warn("[Backend] Cleanly releasing session & re-execing into Tier-{}...", next_tier);

            if (m_wlr_allocator) {
                wlr_allocator_destroy(m_wlr_allocator);
                m_wlr_allocator = nullptr;
            }
            if (m_wlr_renderer) {
                wlr_renderer_destroy(m_wlr_renderer);
                m_wlr_renderer = nullptr;
            }
            if (m_wlr_backend) {
                wlr_backend_destroy(m_wlr_backend);
                m_wlr_backend = nullptr;
            }
            if (m_display) {
                // Destroying wl_display invokes wl_event_loop destroy listeners -> wlr_session_destroy -> libseat_close_seat
                if (auto* srv = TinexusServer::instance()) {
                    srv->release_display_for_reexec();
                } else {
                    wl_display_destroy_clients(m_display);
                    wl_display_destroy(m_display);
                }
                m_display = nullptr;
                m_wlr_session = nullptr;
            }

            std::vector<std::string> cmd_args;
            {
                std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
                if (cmdline.is_open()) {
                    std::string raw((std::istreambuf_iterator<char>(cmdline)), std::istreambuf_iterator<char>());
                    size_t pos = 0;
                    while (pos < raw.size()) {
                        size_t nul = raw.find('\0', pos);
                        if (nul == std::string::npos) nul = raw.size();
                        if (nul > pos) {
                            cmd_args.emplace_back(raw.substr(pos, nul - pos));
                        }
                        pos = nul + 1;
                    }
                }
            }
            if (cmd_args.empty()) {
                cmd_args.emplace_back("/usr/bin/tinexus-comp");
            }

            std::vector<char*> c_argv;
            c_argv.reserve(cmd_args.size() + 1);
            for (auto& s : cmd_args) {
                c_argv.push_back(s.data());
            }
            c_argv.push_back(nullptr);

            for (int fd = 3; fd < 1024; ++fd) {
                ::close(fd);
            }
            if (auto* srv = TinexusServer::instance()) {
                srv->clear_fds_after_reexec_close();
            }

#if defined(TINEXUS_CI_TEST_HOOKS) && !defined(NDEBUG)
            if (const char* fail_exec = ::getenv("TINEXUS_TEST_FAIL_EXEC");
                fail_exec && std::strcmp(fail_exec, "1") == 0) {
                errno = ENOENT;
                log::error("[Backend] CRITICAL: execv('/proc/self/exe') failed during Tier-{} fallback: {} (TINEXUS_TEST_FAIL_EXEC=1)",
                           next_tier, std::strerror(errno));
                clear_fallback_tier();
                return false;
            }
#endif

            ::execv("/proc/self/exe", c_argv.data());
            log::error("[Backend] CRITICAL: execv('/proc/self/exe') failed during Tier-{} fallback: {}",
                       next_tier, std::strerror(errno));
            clear_fallback_tier();
            return false;
        };

        auto try_create_hw_renderer = [](struct wlr_backend* backend) -> struct wlr_renderer* {
            if (!backend) return nullptr;
            struct wlr_renderer* r = wlr_renderer_autocreate(backend);
            if (r) {
                if (!wlr_renderer_is_pixman(r)) {
                    return r;
                }
                log::warn("[Renderer] wlr_renderer_autocreate() silently downgraded to Pixman — rejecting in hardware tier.");
                wlr_renderer_destroy(r);
                r = nullptr;
            }

            int drm_fd = wlr_backend_get_drm_fd(backend);
            if (drm_fd >= 0) {
                log::info("[Renderer] Attempting explicit wlr_gles2_renderer_create_with_drm_fd(fd={})...", drm_fd);
                r = wlr_gles2_renderer_create_with_drm_fd(drm_fd);
                if (r && wlr_renderer_is_pixman(r)) {
                    wlr_renderer_destroy(r);
                    r = nullptr;
                }
            } else {
                log::warn("[Renderer] wlr_backend_get_drm_fd returned {} (no DRM fd available for explicit GLES2).", drm_fd);
            }
            return r;
        };

        auto to_lower_ascii = [](std::string s) -> std::string {
            std::transform(s.begin(), s.end(), s.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        };

        // Collect hardware Vulkan ICD JSON manifests while excluding Mesa Lavapipe (CPU Vulkan),
        // so Tier-3 Zink never masquerades as GPU hardware acceleration over llvmpipe.
        auto collect_hw_vulkan_icd_files = [&]() -> std::string {
            std::string icd_list;
            std::error_code ec;
            for (const char* dir : {"/etc/vulkan/icd.d", "/usr/share/vulkan/icd.d"}) {
                if (!std::filesystem::exists(dir, ec)) continue;
                for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                    if (ec || !entry.is_regular_file(ec)) continue;
                    const std::string fname = to_lower_ascii(entry.path().filename().string());
                    if (entry.path().extension() != ".json") continue;
                    if (fname.find("lvp") != std::string::npos || fname.find("lavapipe") != std::string::npos) {
                        continue;
                    }
                    if (!icd_list.empty()) icd_list.push_back(':');
                    icd_list += entry.path().string();
                }
            }
            return icd_list;
        };

        // Inspect GL_RENDERER/GL_VENDOR from the active wlr_gles2_renderer EGL context
        // to reject software rasterizers (llvmpipe / softpipe / lavapipe).
        std::string detected_gpu_name;
        auto is_software_gles2_renderer = [&](struct wlr_renderer* renderer) -> bool {
            if (!renderer || !wlr_renderer_is_gles2(renderer)) return false;
            struct wlr_egl* egl = wlr_gles2_renderer_get_egl(renderer);
            if (!egl) return false;
            EGLDisplay dpy = wlr_egl_get_display(egl);
            EGLContext ctx = wlr_egl_get_context(egl);
            if (dpy == EGL_NO_DISPLAY || ctx == EGL_NO_CONTEXT) return false;

            EGLDisplay prev_dpy = eglGetCurrentDisplay();
            EGLContext prev_ctx = eglGetCurrentContext();
            EGLSurface prev_draw = eglGetCurrentSurface(EGL_DRAW);
            EGLSurface prev_read = eglGetCurrentSurface(EGL_READ);

            bool is_sw = false;
            if (eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
                const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
                const char* gl_ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
                std::string vendor_s = vendor ? vendor : "";
                std::string ren_s = gl_ren ? gl_ren : "";
                detected_gpu_name = tinexus::hardware::DisplayUtils::sanitize_gpu_name(ren_s);
                log::info("[Renderer] Active GL vendor='{}', renderer='{}'", vendor_s, ren_s);
                std::string lower_ren = to_lower_ascii(ren_s);
                if (lower_ren.find("llvmpipe") != std::string::npos ||
                    lower_ren.find("softpipe") != std::string::npos ||
                    lower_ren.find("lavapipe") != std::string::npos) {
                    is_sw = true;
                }
                if (prev_dpy != EGL_NO_DISPLAY) {
                    eglMakeCurrent(prev_dpy, prev_draw, prev_read, prev_ctx);
                } else {
                    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                }
            }
            return is_sw;
        };

        const int active_tier = read_fallback_tier();
        const char* env_single_gpu = ::getenv("TINEXUS_DRM_SINGLE_GPU");
        const bool single_gpu_fallback = (env_single_gpu && std::strcmp(env_single_gpu, "1") == 0);
        auto narrow_drm_devices_to_primary = [](const char* context_label) -> bool {
            const char* drm_devs = ::getenv("WLR_DRM_DEVICES");
            if (!drm_devs || drm_devs[0] == '\0') {
                return false;
            }
            std::string devs(drm_devs);
            std::string primary_only;
            bool has_secondary = false;
            std::stringstream ss(devs);
            std::string tok;
            while (std::getline(ss, tok, ':')) {
                if (tok.empty()) continue;
                if (primary_only.empty()) {
                    primary_only = tok;
                } else {
                    has_secondary = true;
                    break;
                }
            }
            if (!has_secondary || primary_only.empty()) {
                return false;
            }
            ::setenv("WLR_DRM_DEVICES", primary_only.c_str(), 1);
            log::warn("[Renderer] {}: narrowed WLR_DRM_DEVICES from '{}' to single primary device '{}'",
                      context_label, devs, primary_only);
            return true;
        };
        const char* env_backends = ::getenv("WLR_BACKENDS");
        const bool is_headless_backend = (env_backends && std::strstr(env_backends, "headless") != nullptr);
        const bool is_explicit_nested_backend =
            (env_backends && (std::strstr(env_backends, "x11") != nullptr ||
                              std::strstr(env_backends, "wayland") != nullptr));

        // Never let a stale DISPLAY / WAYLAND_DISPLAY from a prior XWayland crash
        // cause wlr_backend_autocreate() to pick the X11 or Wayland nested backend.
        if (!is_headless_backend && !is_explicit_nested_backend) {
            ::unsetenv("DISPLAY");
            ::unsetenv("WAYLAND_DISPLAY");
        }

        // Default libseat backend to systemd-logind for clean VT & DRM master handoff across sessions
        if (!is_headless_backend && !is_explicit_nested_backend) {
            const char* env_libseat = ::getenv("LIBSEAT_BACKEND");
            if (!env_libseat || env_libseat[0] == '\0') {
                ::setenv("LIBSEAT_BACKEND", "logind", 0);
            }
        }

        // Phase 1 GPU race fix (zero sleeps, never hangs boot):
        // Early systemd hardware-probe can run before async PCI GPU drivers (e.g. nouveau,
        // amdgpu, xe) register /dev/dri/card*. Re-enumerate ready real KMS cards right
        // before wlr_backend_autocreate() so multi-GPU outputs are never dropped.
        // Note: if a GPU appears *after* wlr_backend_autocreate(), wlroots cannot hot-add
        // a new DRM fd to the running backend; the next session start picks it up.
        if (single_gpu_fallback) {
            log::warn("[Backend] Single-primary-GPU fallback active (WLR_DRM_DEVICES='{}'); skipping secondary GPU merge.",
                      ::getenv("WLR_DRM_DEVICES") ? ::getenv("WLR_DRM_DEVICES") : "<unset>");
        } else if (!is_headless_backend && !is_explicit_nested_backend && active_tier < 4) {
            const auto gpus = tinexus::hardware::GraphicsProbe::enumerate_gpus();
            if (!gpus.empty()) {
                std::vector<std::string> existing_list;
                const char* cur_drm_env = ::getenv("WLR_DRM_DEVICES");
                if (cur_drm_env && cur_drm_env[0] != '\0') {
                    std::stringstream ss(cur_drm_env);
                    std::string tok;
                    while (std::getline(ss, tok, ':')) {
                        if (!tok.empty() &&
                            std::filesystem::exists(tok) &&
                            std::find(existing_list.begin(), existing_list.end(), tok) == existing_list.end()) {
                            existing_list.push_back(tok);
                        }
                    }
                }
                std::vector<std::string> merged = existing_list;
                if (merged.empty()) {
                    // Pick primary card using the same universal policy as GraphicsProbe::evaluate().
                    const auto* primary = &gpus.front();
                    for (const auto& g : gpus) {
                        if (g.has_edp && (g.is_intel || g.is_amd)) { primary = &g; break; }
                    }
                    if (!primary->has_edp) {
                        for (const auto& g : gpus) {
                            if (g.has_edp) { primary = &g; break; }
                        }
                    }
                    if (!primary->has_edp && !primary->display_connected) {
                        for (const auto& g : gpus) {
                            if (g.display_connected && (g.is_intel || g.is_amd)) { primary = &g; break; }
                        }
                        if (!primary->display_connected) {
                            for (const auto& g : gpus) {
                                if (g.display_connected) { primary = &g; break; }
                            }
                        }
                    }
                    if (!primary->card_path.empty()) {
                        merged.push_back(primary->card_path);
                    }
                }
                for (const auto& g : gpus) {
                    if (!g.card_path.empty() &&
                        std::filesystem::exists(g.card_path) &&
                        std::find(merged.begin(), merged.end(), g.card_path) == merged.end()) {
                        merged.push_back(g.card_path);
                    }
                }
                if (!merged.empty() && merged != existing_list) {
                    std::string joined;
                    for (size_t i = 0; i < merged.size(); ++i) {
                        if (i > 0) joined.push_back(':');
                        joined += merged[i];
                    }
                    ::setenv("WLR_DRM_DEVICES", joined.c_str(), 1);
                    log::info("[Backend] Refreshed WLR_DRM_DEVICES at startup: '{}' (was '{}')",
                              joined, cur_drm_env ? cur_drm_env : "<unset>");
                }
            }
        }

        // Bounded retry for DRM/seat handoff (logind VT switch or seatd release races)
        auto autocreate_backend_with_retry = [this, is_headless_backend, is_explicit_nested_backend]() -> struct wlr_backend* {
            const char* libseat_backend = ::getenv("LIBSEAT_BACKEND");
            const bool using_seat = (!is_headless_backend && !is_explicit_nested_backend);
            if (using_seat) {
                ensure_own_logind_session_active();
            }
            constexpr int kMaxAttempts = 10;
            constexpr int kBackoffMs[kMaxAttempts] = {0, 50, 100, 150, 200, 300, 400, 500, 700, 900};
            for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
                if (attempt > 0) {
                    if (using_seat && (attempt % 2 == 0)) {
                        ensure_own_logind_session_active();
                    }
                    log::warn("[Backend] Retrying wlr_backend_autocreate (attempt {}/{}, backend='{}') after {}ms...",
                              attempt + 1, kMaxAttempts, libseat_backend ? libseat_backend : "auto", kBackoffMs[attempt]);
                    std::this_thread::sleep_for(std::chrono::milliseconds(kBackoffMs[attempt]));
                }
                struct wlr_backend* bk = wlr_backend_autocreate(wl_display_get_event_loop(m_display), &m_wlr_session);
                if (bk) {
                    if (m_wlr_session && !m_wlr_session->active && using_seat) {
                        ensure_own_logind_session_active();
                        if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                            for (int p = 0; p < 40 && !m_wlr_session->active; ++p) {
                                if (p == 10 || p == 25) {
                                    ensure_own_logind_session_active();
                                }
                                wl_event_loop_dispatch(loop, 50);
                            }
                        }
                        if (!m_wlr_session->active) {
                            log::warn("[Session] wlr_session still inactive at startup; deferring output redraw until logind activates seat.");
                        }
                    }
                    return bk;
                }
                if (!using_seat) {
                    break;
                }
            }
            return nullptr;
        };

        const char* prev_egl_log = ::getenv("EGL_LOG_LEVEL");
        const bool had_egl_log = (prev_egl_log != nullptr);
        const std::string prev_egl_log_val = prev_egl_log ? prev_egl_log : "";

        g_wlr_init_verbose = true;
        ::setenv("EGL_LOG_LEVEL", "debug", 1);

        if (active_tier == 1) {
            // Tier 1: Full Hardware GLES2 + Atomic KMS
            log::info("[Renderer] Tier-1: Native Hardware GLES2 + DRM Atomic KMS...");
            if (!is_headless_backend) {
                ::unsetenv("WLR_RENDERER");
            }
            ::unsetenv("MESA_LOADER_DRIVER_OVERRIDE");
            ::unsetenv("VK_DRIVER_FILES");
            ::unsetenv("VK_ICD_FILENAMES");
            ::unsetenv("LIBGL_ALWAYS_SOFTWARE");
            ::unsetenv("WLR_DRM_NO_ATOMIC");
            ::unsetenv("WLR_NO_HARDWARE_CURSORS");

            m_wlr_backend = autocreate_backend_with_retry();
            if (m_wlr_backend) {
                m_wlr_renderer = is_headless_backend ? wlr_renderer_autocreate(m_wlr_backend)
                                                     : try_create_hw_renderer(m_wlr_backend);
                if (m_wlr_renderer) {
                    (void)is_software_gles2_renderer(m_wlr_renderer);
                    m_wlr_allocator = wlr_allocator_autocreate(m_wlr_backend, m_wlr_renderer);
                }
            }

            if (m_wlr_backend && (!m_wlr_renderer || !m_wlr_allocator) && !is_headless_backend) {
                if (!single_gpu_fallback && narrow_drm_devices_to_primary("Tier-1 multi-GPU fallback")) {
                    log::warn("[Renderer] Tier-1 multi-GPU hardware acceleration failed (backend={}, renderer={}, allocator={}). Triggering clean execv to retry Tier-1 on single primary GPU...",
                              static_cast<void*>(m_wlr_backend),
                              static_cast<void*>(m_wlr_renderer),
                              static_cast<void*>(m_wlr_allocator));
                    ::setenv("TINEXUS_DRM_SINGLE_GPU", "1", 1);
                    return reexec_for_tier(1);
                }
                log::warn("[Renderer] Tier-1 Hardware acceleration failed (backend={}, renderer={}, allocator={}). Triggering clean execv to Tier-2...",
                          static_cast<void*>(m_wlr_backend),
                          static_cast<void*>(m_wlr_renderer),
                          static_cast<void*>(m_wlr_allocator));
                return reexec_for_tier(2);
            }
        } else if (active_tier == 2) {
            // Tier 2: Native Hardware GLES2 Safe Mode (fresh process + WLR_DRM_NO_ATOMIC=1)
            log::warn("[Renderer] Tier-2: Native Hardware GLES2 Safe Mode (WLR_DRM_NO_ATOMIC=1, WLR_NO_HARDWARE_CURSORS=1)...");
            ::unsetenv("WLR_RENDERER");
            ::unsetenv("MESA_LOADER_DRIVER_OVERRIDE");
            ::unsetenv("VK_DRIVER_FILES");
            ::unsetenv("VK_ICD_FILENAMES");
            ::unsetenv("LIBGL_ALWAYS_SOFTWARE");
            ::setenv("WLR_DRM_NO_ATOMIC", "1", 1);
            ::setenv("WLR_NO_HARDWARE_CURSORS", "1", 1);

            m_wlr_backend = autocreate_backend_with_retry();
            if (m_wlr_backend) {
                m_wlr_renderer = try_create_hw_renderer(m_wlr_backend);
                if (m_wlr_renderer) {
                    (void)is_software_gles2_renderer(m_wlr_renderer);
                    m_wlr_allocator = wlr_allocator_autocreate(m_wlr_backend, m_wlr_renderer);
                }
            }

            if (m_wlr_backend && (!m_wlr_renderer || !m_wlr_allocator)) {
                log::warn("[Renderer] Tier-2 Hardware Safe Mode failed (backend={}, renderer={}, allocator={}). Triggering clean execv to Tier-3 (Vulkan Zink)...",
                          static_cast<void*>(m_wlr_backend),
                          static_cast<void*>(m_wlr_renderer),
                          static_cast<void*>(m_wlr_allocator));
                return reexec_for_tier(3);
            }
        } else if (active_tier == 3) {
            // Tier 3: Universal Hardware Vulkan-to-GLES2 (Zink, excluding CPU Lavapipe)
            log::warn("[Renderer] Tier-3: Hardware Vulkan-to-GLES2 via Zink (excluding Lavapipe)...");
            const std::string hw_icds = collect_hw_vulkan_icd_files();
            if (hw_icds.empty()) {
                log::warn("[Renderer] No hardware Vulkan ICD manifests found. Triggering clean execv to Tier-4 (Pixman)...");
                return reexec_for_tier(4);
            }
            ::unsetenv("WLR_RENDERER");
            ::unsetenv("LIBGL_ALWAYS_SOFTWARE");
            ::setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 1);
            ::setenv("VK_DRIVER_FILES", hw_icds.c_str(), 1);
            ::setenv("VK_ICD_FILENAMES", hw_icds.c_str(), 1);
            ::setenv("WLR_DRM_NO_ATOMIC", "1", 1);
            ::setenv("WLR_NO_HARDWARE_CURSORS", "1", 1);

            m_wlr_backend = autocreate_backend_with_retry();
            if (m_wlr_backend) {
                m_wlr_renderer = try_create_hw_renderer(m_wlr_backend);
                if (m_wlr_renderer && is_software_gles2_renderer(m_wlr_renderer)) {
                    log::warn("[Renderer] Tier-3 Zink resolved to a CPU software rasterizer; rejecting hardware claim.");
                    wlr_renderer_destroy(m_wlr_renderer);
                    m_wlr_renderer = nullptr;
                }
                if (m_wlr_renderer) {
                    m_wlr_allocator = wlr_allocator_autocreate(m_wlr_backend, m_wlr_renderer);
                }
            }

            if (m_wlr_backend && (!m_wlr_renderer || !m_wlr_allocator)) {
                log::warn("[Renderer] Tier-3 Zink Vulkan acceleration failed (backend={}, renderer={}, allocator={}). Triggering clean execv to Tier-4 (Pixman)...",
                          static_cast<void*>(m_wlr_backend),
                          static_cast<void*>(m_wlr_renderer),
                          static_cast<void*>(m_wlr_allocator));
                return reexec_for_tier(4);
            }
        } else {
            // Tier 4: Guaranteed Software Fallback (fresh process + Pixman + WLR_DRM_NO_ATOMIC=1)
            log::warn("[Renderer] Tier-4: Guaranteed Software Mode (Pixman + WLR_DRM_NO_ATOMIC=1)...");
            narrow_drm_devices_to_primary("Tier-4 Pixman");
            ::unsetenv("MESA_LOADER_DRIVER_OVERRIDE");
            ::unsetenv("VK_DRIVER_FILES");
            ::unsetenv("VK_ICD_FILENAMES");
            ::setenv("WLR_RENDERER", "pixman", 1);
            ::setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
            ::setenv("WLR_DRM_NO_ATOMIC", "1", 1);
            ::setenv("WLR_NO_HARDWARE_CURSORS", "1", 1);

            m_wlr_backend = autocreate_backend_with_retry();
            if (m_wlr_backend) {
                m_wlr_renderer = wlr_pixman_renderer_create();
                if (!m_wlr_renderer) {
                    m_wlr_renderer = wlr_renderer_autocreate(m_wlr_backend);
                }
                if (m_wlr_renderer) {
                    m_wlr_allocator = wlr_allocator_autocreate(m_wlr_backend, m_wlr_renderer);
                }
            }
        }

        if (had_egl_log) {
            ::setenv("EGL_LOG_LEVEL", prev_egl_log_val.c_str(), 1);
        } else {
            ::unsetenv("EGL_LOG_LEVEL");
        }
        g_wlr_init_verbose = false;

        // Clear fallback_tier once initialization finishes so future restarts probe Tier-1 cleanly
        clear_fallback_tier();

        if (!m_wlr_backend) {
            log::error("[Backend] CRITICAL: Failed to autocreate wlroots backend across all 4 tiers.");
            return false;
        }

        if (!m_wlr_renderer) {
            log::error("[Renderer] CRITICAL: All 4 render tiers failed to initialize.");
            return false;
        }

        if (!m_wlr_allocator) {
            log::error("[Backend] CRITICAL: Failed to autocreate wlroots allocator across all 4 tiers.");
            return false;
        }

        std::string active_renderer_str = "pixman";
        if (wlr_renderer_is_pixman(m_wlr_renderer)) {
            active_renderer_str = "pixman";
            log::warn("[Renderer] wlroots active renderer: Pixman (Software Rasterizer) — Hardware acceleration not available or failed");
        } else if (wlr_renderer_is_gles2(m_wlr_renderer)) {
            active_renderer_str = "gles2";
            log::info("[Renderer] wlroots active renderer: OpenGL ES 2 (Hardware Accelerated)");
        } else {
            active_renderer_str = "gles2";
            log::info("[Renderer] wlroots active renderer: Hardware Autocreated (GLES2/Vulkan)");
        }

        // Publish live active renderer state to runtime dir so UI profilers
        // (About Tinexus, Settings, Monitor) can authoritatively read live compositor state
        try {
            tinexus::common::RuntimePaths::ensure_runtime_dir();
            clear_user_runtime_env_keys({"DISPLAY", "WAYLAND_DISPLAY"});
            std::string run_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/renderer";
            std::ofstream rf(run_path);
            if (rf.is_open()) {
                rf << active_renderer_str << "\n";
            }
            const std::string gpu_label = (active_renderer_str == "pixman")
                ? "Pixman Software Rasterizer"
                : detected_gpu_name;
            if (!gpu_label.empty()) {
                std::ofstream gf(tinexus::common::RuntimePaths::get_runtime_dir() + "/gpu");
                if (gf.is_open()) gf << gpu_label << "\n";
            }
            const std::string safe_mode_path =
                tinexus::common::RuntimePaths::get_runtime_dir() + "/safe_graphics_mode";
            if (active_renderer_str == "pixman") {
                std::ofstream sf(safe_mode_path);
                if (sf.is_open()) {
                    sf << "1\n";
                }
            } else {
                std::error_code ec;
                std::filesystem::remove(safe_mode_path, ec);
            }
        } catch (const std::exception& e) {
            log::warn("[Renderer] Failed to write runtime renderer state: {}", e.what());
        } catch (...) {
            log::warn("[Renderer] Failed to write runtime renderer state: unknown exception");
        }

        // 4. Create compositor
        m_wlr_compositor = wlr_compositor_create(m_display, 6, m_wlr_renderer);
        if (!m_wlr_compositor) {
            log::error("[Backend] Failed to create wlroots compositor.");
            return false;
        }

        if (!wlr_subcompositor_create(m_display)) {
            log::error("[Backend] Failed to create wlroots subcompositor.");
            return false;
        }

        // 5. Create the single wl_shm global (v2) from renderer formats.
        // Do NOT also call wlr_renderer_init_wl_display(), which would register
        // duplicate wl_shm and zwp_linux_dmabuf_v1 globals alongside ours below.
        m_wlr_shm = wlr_shm_create_with_renderer(m_display, 2, m_wlr_renderer);
        if (!m_wlr_shm) {
            log::error("[Backend] Failed to create wlr_shm with renderer.");
            return false;
        }

        log::info("[Backend] Backend initialized successfully.");

        m_output_layout = wlr_output_layout_create(m_display);
        if (!m_output_layout) {
            log::error("[Backend] Failed to create wlroots output layout.");
            return false;
        }
        wlr_xdg_output_manager_v1_create(m_display, m_output_layout);
        m_output_mgr = wlr_output_manager_v1_create(m_display);
        if (m_output_mgr) {
            m_output_mgr_apply_listener.notify = handle_output_mgr_apply;
            wl_signal_add(&m_output_mgr->events.apply, &m_output_mgr_apply_listener);
            m_output_mgr_test_listener.notify = handle_output_mgr_test;
            wl_signal_add(&m_output_mgr->events.test, &m_output_mgr_test_listener);
            log::info("[Backend] zwlr_output_manager_v1 protocol initialized.");
        }
        m_display_store.load();
        m_legacy_display_settings = DisplayConfigStore::load_legacy_settings(
            DisplayConfigStore::default_legacy_settings_path());
        m_foreign_toplevel_mgr = wlr_foreign_toplevel_manager_v1_create(m_display);
        m_ext_foreign_toplevel_list = wlr_ext_foreign_toplevel_list_v1_create(m_display, 1);
        m_foreign_registry = wlr_xdg_foreign_registry_create(m_display);
        if (m_foreign_registry) {
            m_foreign_v2 = wlr_xdg_foreign_v2_create(m_display, m_foreign_registry);
            if (m_foreign_v2) {
                log::info("[Backend] zxdg_exporter_v2 / zxdg_importer_v2 protocol initialized.");
            }
        }
        m_xdg_wm_dialog = wlr_xdg_wm_dialog_v1_create(m_display, 1);
        if (m_xdg_wm_dialog) {
            m_xdg_new_dialog.notify = handle_xdg_new_dialog;
            wl_signal_add(&m_xdg_wm_dialog->events.new_dialog, &m_xdg_new_dialog);
            log::info("[Backend] xdg_wm_dialog_v1 protocol initialized.");
        }
        m_fractional_scale_mgr = wlr_fractional_scale_manager_v1_create(m_display, 1);
        m_presentation = wlr_presentation_create(m_display, m_wlr_backend, 2);
        if (wlr_viewporter_create(m_display)) {
            log::info("[Backend] wp_viewporter protocol initialized.");
        }

        // Create wlr_scene (base world) and m_overlay_scene (composited glass overlays)
        // and link both to output layout for multi-monitor synchronization.
        m_scene = wlr_scene_create();
        if (!m_scene) {
            log::error("[Backend] Failed to create primary wlr_scene.");
            return false;
        }
        m_scene_output_layout = wlr_scene_attach_output_layout(m_scene, m_output_layout);

        m_overlay_scene = wlr_scene_create();
        if (!m_overlay_scene) {
            log::error("[Backend] Failed to create overlay wlr_scene.");
            return false;
        }
        m_overlay_scene_layout = wlr_scene_attach_output_layout(m_overlay_scene, m_output_layout);

        m_scene_tree_background = wlr_scene_tree_create(&m_scene->tree);
        m_scene_tree_bottom     = wlr_scene_tree_create(&m_scene->tree);
        m_scene_tree_normal     = wlr_scene_tree_create(&m_scene->tree);
        m_scene_tree_top        = wlr_scene_tree_create(&m_overlay_scene->tree);
        m_scene_tree_popup      = wlr_scene_tree_create(&m_scene->tree);
        m_scene_tree_fullscreen = wlr_scene_tree_create(&m_scene->tree);
        m_scene_tree_overlay    = wlr_scene_tree_create(&m_overlay_scene->tree);
        m_drag_icons_tree       = wlr_scene_tree_create(&m_overlay_scene->tree);
        if (!m_scene_tree_background || !m_scene_tree_bottom || !m_scene_tree_normal ||
            !m_scene_tree_top || !m_scene_tree_popup || !m_scene_tree_fullscreen ||
            !m_scene_tree_overlay || !m_drag_icons_tree) {
            log::error("[Backend] Failed to create one or more primary scene layer trees.");
            return false;
        }

        const char* greeter_env = std::getenv("TINEXUS_GREETER_MODE");
        const char* session_class = std::getenv("XDG_SESSION_CLASS");
        const char* greetd_sock = std::getenv("GREETD_SOCK");
        m_greeter_mode =
            (greeter_env && std::strcmp(greeter_env, "1") == 0) ||
            (session_class && std::strcmp(session_class, "greeter") == 0) ||
            (greetd_sock && *greetd_sock != '\0');
        log::info("[Backend] Session mode: {}", m_greeter_mode ? "GREETER" : "USER_SESSION");
        resolve_lock_binary_path();
        if (!m_greeter_mode) {
            setup_lock_ctl_socket();
        }

        // Initialize per-workspace scene trees under m_scene_tree_normal
        auto& ws_mgr = WorkspaceManager::instance();
        const auto& workspaces = ws_mgr.get_all_workspaces();

        for (const auto& ws : workspaces) {
            struct wlr_scene_tree* ws_tree = wlr_scene_tree_create(m_scene_tree_normal);
            if (!ws_tree) {
                log::error("[Backend] Failed to create workspace scene tree for workspace {}.", ws.id);
                return false;
            }
            ws_mgr.set_workspace_scene_tree(ws.id, ws_tree);

            // Off-screen workspaces are initially disabled to eliminate redundant damage & cursor checks
            if (!ws.is_active) {
                wlr_scene_node_set_enabled(&ws_tree->node, false);
            }
        }

        // If an output is already available at startup, configure the viewport width;
        // otherwise viewport width initialization is cleanly deferred until the first output arrives.
        if (!m_outputs.empty() && m_outputs[0] && m_outputs[0]->get_wlr_output() && m_outputs[0]->get_wlr_output()->width > 0) {
            ws_mgr.set_viewport_width(static_cast<uint32_t>(m_outputs[0]->get_wlr_output()->width));
        }

        // Connect WorkspaceManager frame scheduler and dynamic scene tree cleanup
        ws_mgr.set_frame_scheduler([this]() {
            for (auto& out : m_outputs) {
                if (out && out->get_wlr_output()) {
                    wlr_output_schedule_frame(out->get_wlr_output());
                }
            }
        });
        ws_mgr.set_scene_tree_destroy_callback([this](struct wlr_scene_tree* tree) {
            if (!m_shutting_down && tree) {
                if (m_scene_tree_normal && m_scene_tree_normal != tree) {
                    struct wlr_scene_node* child = nullptr;
                    struct wlr_scene_node* tmp = nullptr;
                    wl_list_for_each_safe(child, tmp, &tree->children, link) {
                        log::warn("[Spaces] Rescuing lingering scene node {} from destroyed Space tree {} into normal layer",
                                  static_cast<void*>(child), static_cast<void*>(tree));
                        wlr_scene_node_reparent(child, m_scene_tree_normal);
                    }
                }
                wlr_scene_node_destroy(&tree->node);
            }
        });

        // Bind FocusManager — scene + seat must both exist before this call.
        // (seat is created just below; bind_focus() call placed after seat init)
        // Actual bind happens after m_seat is assigned (see below).

        m_seat = wlr_seat_create(m_display, "seat0");
        if (!m_seat) {
            log::error("[Backend] Failed to create wlroots seat 'seat0'.");
            return false;
        }
        SeatManager::instance().bind_seat(m_seat, "seat0");

        // Advertise seat capabilities early so clients know keyboard and pointer exist
        wlr_seat_set_capabilities(m_seat, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);

        // Attach a baseline virtual keyboard to the seat so Wayland clients receive keyboard focus
        // even before physical input devices are plugged in or when running in headless test harnesses.
        static const struct wlr_keyboard_impl baseline_kb_impl = {};
        m_baseline_keyboard = static_cast<struct wlr_keyboard*>(calloc(1, sizeof(struct wlr_keyboard)));
        if (m_baseline_keyboard) {
            wlr_keyboard_init(m_baseline_keyboard, &baseline_kb_impl, "seat0-baseline-keyboard");
            struct xkb_context* xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            if (xkb_ctx) {
                struct xkb_keymap* km = xkb_keymap_new_from_names(xkb_ctx, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
                if (km) {
                    wlr_keyboard_set_keymap(m_baseline_keyboard, km);
                    xkb_keymap_unref(km);
                }
                xkb_context_unref(xkb_ctx);
            }
            wlr_seat_set_keyboard(m_seat, m_baseline_keyboard);
        }

        m_cursor = wlr_cursor_create();
        if (!m_cursor) {
            log::error("[Backend] Failed to create wlroots cursor.");
            return false;
        }
        wlr_cursor_attach_output_layout(m_cursor, m_output_layout);
        m_cursor_scale = 1.0f;
        const char* xcursor_env = std::getenv("XCURSOR_THEME");
        const char* theme_name = (xcursor_env && *xcursor_env) ? xcursor_env : "Adwaita";
        for (size_t i = 0; i < kCursorSizeSteps.size(); ++i) {
            m_cursor_size_mgrs[i] = wlr_xcursor_manager_create(theme_name, kCursorSizeSteps[i]);
            if (!m_cursor_size_mgrs[i] ||
                !wlr_xcursor_manager_load(m_cursor_size_mgrs[i], m_cursor_scale)) {
                if (m_cursor_size_mgrs[i]) {
                    wlr_xcursor_manager_destroy(m_cursor_size_mgrs[i]);
                }
                m_cursor_size_mgrs[i] = wlr_xcursor_manager_create(nullptr, kCursorSizeSteps[i]);
                if (m_cursor_size_mgrs[i]) {
                    wlr_xcursor_manager_load(m_cursor_size_mgrs[i], m_cursor_scale);
                }
            }
        }
        m_cursor_mgr = m_cursor_size_mgrs[0];
        m_cursor_size_idx = 0;
        m_current_cursor_name = "default";
        if (m_cursor_mgr) {
            wlr_cursor_set_xcursor(m_cursor, m_cursor_mgr, "default");
        }

        m_request_cursor_listener.notify = handle_seat_request_cursor;
        wl_signal_add(&m_seat->events.request_set_cursor, &m_request_cursor_listener);

        // Bind FocusManager — m_seat, m_scene, and m_overlay_scene are now ready.
        FocusManager::instance().bind(m_seat, m_scene, m_overlay_scene);
        FocusManager::instance().set_drag_icons_tree(m_drag_icons_tree);
        FocusManager::instance().set_pointer_client_changed_callback(
            [this](struct wlr_surface* new_surface) {
                invalidate_client_cursor();
                if (!new_surface || is_surface_layer_shell(new_surface)) {
                    m_current_cursor_name = "default";
                    apply_active_cursor_visual();
                }
            });

        m_layer_shell = wlr_layer_shell_v1_create(m_display, 4);
        if (!m_layer_shell) {
            log::error("[Backend] Failed to create wlr_layer_shell_v1.");
            return false;
        }

        m_new_layer_surface_listener.notify = handle_new_layer_surface;
        wl_signal_add(&m_layer_shell->events.new_surface, &m_new_layer_surface_listener);

        m_session_lock_mgr = wlr_session_lock_manager_v1_create(m_display);
        if (!m_session_lock_mgr) {
            log::error("[Backend] Failed to create wlr_session_lock_manager_v1.");
            return false;
        }
        m_new_session_lock_listener.notify = handle_new_session_lock;
        wl_signal_add(&m_session_lock_mgr->events.new_lock, &m_new_session_lock_listener);

        m_xdg_shell = wlr_xdg_shell_create(m_display, 5);
        if (!m_xdg_shell) {
            log::error("[Backend] Failed to create wlr_xdg_shell.");
            return false;
        }
        m_new_xdg_surface_listener.notify = handle_new_xdg_toplevel;
        wl_signal_add(&m_xdg_shell->events.new_toplevel, &m_new_xdg_surface_listener);

        m_new_xdg_popup_listener.notify = handle_new_xdg_popup;
        wl_signal_add(&m_xdg_shell->events.new_popup, &m_new_xdg_popup_listener);

        // Initialize XWayland in lazy mode (starts Xwayland on-demand when client connects)
        m_xwayland = wlr_xwayland_create(m_display, m_wlr_compositor, true);
        if (m_xwayland) {
            m_xwayland_ready.notify = handle_xwayland_ready;
            wl_signal_add(&m_xwayland->events.ready, &m_xwayland_ready);

            m_xwayland_new_surface.notify = handle_xwayland_new_surface;
            wl_signal_add(&m_xwayland->events.new_surface, &m_xwayland_new_surface);

            m_xwayland_destroy.notify = handle_xwayland_destroy_event;
            wl_signal_add(&m_xwayland->events.destroy, &m_xwayland_destroy);

            if (m_xwayland->server) {
                m_xwayland_server_start.notify = handle_xwayland_server_start;
                wl_signal_add(&m_xwayland->server->events.start, &m_xwayland_server_start);

                m_xwayland_server_destroy.notify = handle_xwayland_server_destroy;
                wl_signal_add(&m_xwayland->server->events.destroy, &m_xwayland_server_destroy);
            }

            if (m_xwayland->display_name) {
                propagate_display_env(m_xwayland->display_name);
                log::info("[Backend] XWayland initialized in lazy mode on DISPLAY={}", m_xwayland->display_name);
            }
        } else {
            log::warn("[Backend] Failed to initialize XWayland (wlr_xwayland_create returned null).");
        }

        m_new_output_listener.notify = handle_new_output;
        wl_signal_add(&m_wlr_backend->events.new_output, &m_new_output_listener);

        // Initialize Tinexus Server-Side Decoration Manager (zxdg_decoration_manager_v1)
        TinexusDecorationManager::instance().init(m_display, this, m_scene_tree_normal);

        // Initialize Wayland Blur Protocol Manager (org_kde_kwin_blur_manager) + GLES2 Dual-Kawase pipelines
        BlurManager::instance().initialize(m_display);
        const bool gles2_blur_ready = BlurManager::instance().init_gl(m_wlr_renderer);
        if (tinexus::common::RuntimePaths::ensure_runtime_dir()) {
            const std::string blur_state_path =
                tinexus::common::RuntimePaths::get_compositor_blur_state_path();
            const std::string tmp_path = blur_state_path + ".tmp";
            const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            if (fd >= 0) {
                const char* val = gles2_blur_ready ? "1\n" : "0\n";
                const ssize_t written = ::write(fd, val, 2);
                ::fsync(fd);
                ::close(fd);
                if (written == 2) {
                    std::error_code ec;
                    std::filesystem::rename(tmp_path, blur_state_path, ec);
                } else {
                    std::error_code ec;
                    std::filesystem::remove(tmp_path, ec);
                }
            }
        }

        m_new_input_listener.notify = handle_new_input;
        wl_signal_add(&m_wlr_backend->events.new_input, &m_new_input_listener);

        m_cursor_motion_listener.notify = handle_cursor_motion;
        wl_signal_add(&m_cursor->events.motion, &m_cursor_motion_listener);

        m_cursor_motion_absolute_listener.notify = handle_cursor_motion_absolute;
        wl_signal_add(&m_cursor->events.motion_absolute, &m_cursor_motion_absolute_listener);

        m_cursor_button_listener.notify = handle_cursor_button;
        wl_signal_add(&m_cursor->events.button, &m_cursor_button_listener);

        m_cursor_axis_listener.notify = handle_cursor_axis;
        wl_signal_add(&m_cursor->events.axis, &m_cursor_axis_listener);

        m_cursor_frame_listener.notify = handle_cursor_frame;
        wl_signal_add(&m_cursor->events.frame, &m_cursor_frame_listener);

        // Trackpad multi-finger gesture listeners (3-finger / 4-finger Workspace navigation)
        m_cursor_swipe_begin_listener.notify = handle_cursor_swipe_begin;
        wl_signal_add(&m_cursor->events.swipe_begin, &m_cursor_swipe_begin_listener);

        m_cursor_swipe_update_listener.notify = handle_cursor_swipe_update;
        wl_signal_add(&m_cursor->events.swipe_update, &m_cursor_swipe_update_listener);

        m_cursor_swipe_end_listener.notify = handle_cursor_swipe_end;
        wl_signal_add(&m_cursor->events.swipe_end, &m_cursor_swipe_end_listener);

        m_pointer_gestures = wlr_pointer_gestures_v1_create(m_display);
        if (m_pointer_gestures) {
            log::info("[Backend] wlr_pointer_gestures_v1 protocol initialized.");
        }

        clock_gettime(CLOCK_MONOTONIC, &m_last_input_time);
        reload_runtime_settings();
        if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
            m_idle_timer = wl_event_loop_add_timer(loop, handle_idle_timer, this);
            if (m_thumb_timer) {
                wl_event_source_remove(m_thumb_timer);
                m_thumb_timer = nullptr;
            }
            if (m_pending_close_timer) {
                wl_event_source_remove(m_pending_close_timer);
                m_pending_close_timer = nullptr;
            }
            if (m_ws_windows_sync_timer) {
                wl_event_source_remove(m_ws_windows_sync_timer);
                m_ws_windows_sync_timer = nullptr;
            }
            m_ws_windows_sync_pending = false;
            m_pending_close_window_id = 0;
            if (m_thumb_scratch_buf) {
                wlr_buffer_drop(m_thumb_scratch_buf);
                m_thumb_scratch_buf = nullptr;
            }
            m_thumb_slots.clear();
            m_thumb_shm.close();
            if (m_idle_timer) {
                wl_event_source_timer_update(m_idle_timer, 1000);
            }
            m_cursor_shake_timer = wl_event_loop_add_timer(loop, handle_cursor_shake_timer, this);
            m_launch_cursor_timer = wl_event_loop_add_timer(loop, handle_launch_cursor_timer, this);
            m_paste_timer = wl_event_loop_add_timer(loop, handle_paste_timer, this);
            m_thumb_timer = wl_event_loop_add_timer(loop, handle_thumb_timer, this);
            m_pending_close_timer = wl_event_loop_add_timer(loop, handle_pending_close_timer, this);
            m_ws_windows_sync_timer = wl_event_loop_add_timer(loop, handle_ws_windows_sync_timer, this);
        }
        m_thumb_shm.init(tinexus::common::shm::make_window_thumb_shm_name(::getpid()));

        // Create wl_data_device_manager so Wayland clients (foot, etc.) can bind
        // clipboard / drag-and-drop protocol. Without this, clients report
        // "no clipboard available" even though the global appears in registry.
        m_data_device_manager = wlr_data_device_manager_create(m_display);
        if (!m_data_device_manager) {
            log::warn("[Backend] wlr_data_device_manager_create failed — clipboard unavailable.");
        } else {
            log::info("[Backend] wl_data_device_manager created (clipboard enabled).");
        }

        m_data_control_manager = wlr_data_control_manager_v1_create(m_display);
        if (m_data_control_manager) {
            log::info("[Backend] wlr_data_control_manager_v1 created.");
        }

        m_primary_selection_manager = wlr_primary_selection_v1_device_manager_create(m_display);
        if (m_primary_selection_manager) {
            log::info("[Backend] wlr_primary_selection_v1_device_manager created.");
        }

        m_screencopy_manager = wlr_screencopy_manager_v1_create(m_display);
        if (m_screencopy_manager) {
            log::info("[Backend] wlr_screencopy_manager_v1 created.");
        } else {
            log::warn("[Backend] Failed to create wlr_screencopy_manager_v1.");
        }

        m_ext_image_copy_capture_mgr = wlr_ext_image_copy_capture_manager_v1_create(m_display, 1);
        m_ext_output_capture_src_mgr = wlr_ext_output_image_capture_source_manager_v1_create(m_display, 1);
        if (m_ext_image_copy_capture_mgr && m_ext_output_capture_src_mgr) {
            log::info("[Backend] ext_image_copy_capture_v1 + ext_output_image_capture_source_v1 created.");
        } else {
            log::warn("[Backend] Failed to create ext_image_copy_capture_v1 protocols.");
        }

        // Create the single zwp_linux_dmabuf_v1 global (v4) and attach it directly
        // to both scenes so dmabuf feedback and GPU client buffers use the same instance.
        if (wlr_renderer_get_texture_formats(m_wlr_renderer, WLR_BUFFER_CAP_DMABUF) &&
            wlr_renderer_get_drm_fd(m_wlr_renderer) >= 0) {
            m_linux_dmabuf = wlr_linux_dmabuf_v1_create_with_renderer(m_display, 4, m_wlr_renderer);
            if (m_linux_dmabuf) {
                if (m_scene) {
                    wlr_scene_set_linux_dmabuf_v1(m_scene, m_linux_dmabuf);
                }
                if (m_overlay_scene) {
                    wlr_scene_set_linux_dmabuf_v1(m_overlay_scene, m_linux_dmabuf);
                }
                log::info("[Backend] wlr_linux_dmabuf_v1 created.");
            } else {
                log::warn("[Backend] Failed to create wlr_linux_dmabuf_v1.");
            }
        } else {
            log::info("[Backend] Renderer does not expose DMA-BUF fd/formats; skipping zwp_linux_dmabuf_v1.");
        }

        m_request_set_selection_listener.notify = handle_request_set_selection;
        wl_signal_add(&m_seat->events.request_set_selection, &m_request_set_selection_listener);

        m_request_set_primary_selection_listener.notify = handle_request_set_primary_selection;
        wl_signal_add(&m_seat->events.request_set_primary_selection, &m_request_set_primary_selection_listener);

        m_request_start_drag_listener.notify = handle_request_start_drag;
        wl_signal_add(&m_seat->events.request_start_drag, &m_request_start_drag_listener);

        m_start_drag_listener.notify = handle_start_drag;
        wl_signal_add(&m_seat->events.start_drag, &m_start_drag_listener);

        if (m_wlr_session) {
            m_session_active_listener.notify = handle_session_active;
            wl_signal_add(&m_wlr_session->events.active, &m_session_active_listener);
            log::info("[Session] Listening to wlr_session->events.active for suspend/VT resume recovery.");
        }

        // Subscribe directly to systemd-logind PrepareForSleep(bool) on system D-Bus
        // so S3/s2idle sleep and wake reset DPMS and restore outputs reliably under seatd.
        if (sd_bus_open_system(&m_sys_bus) >= 0 && m_sys_bus) {
            int mr = sd_bus_match_signal(
                m_sys_bus,
                &m_prepare_sleep_slot,
                "org.freedesktop.login1",
                "/org/freedesktop/login1",
                "org.freedesktop.login1.Manager",
                "PrepareForSleep",
                handle_prepare_for_sleep,
                this);
            if (mr >= 0) {
                sd_bus_process(m_sys_bus, nullptr);
                if (struct wl_event_loop* loop = wl_display_get_event_loop(m_display)) {
                    int sfd = sd_bus_get_fd(m_sys_bus);
                    if (sfd >= 0) {
                        m_sys_bus_src = wl_event_loop_add_fd(loop, sfd, WL_EVENT_READABLE, handle_sys_bus_fd, this);
                    }
                }
                log::info("[Power] Subscribed to logind PrepareForSleep signal on system D-Bus.");
            } else {
                log::warn("[Power] Failed to add logind PrepareForSleep D-Bus match: {}", std::strerror(-mr));
            }
        }

        return true;
    }

bool WlrootsBackend::start() {
        log::info("[Backend] Starting wlroots backend...");
        AnimationManager::instance().set_frame_scheduler([this]() {
            for (auto& out : m_outputs) {
                if (out && out->get_wlr_output()) {
                    wlr_output_schedule_frame(out->get_wlr_output());
                }
            }
        });
        if (!wlr_backend_start(m_wlr_backend)) {
            log::error("[Backend] Failed to start wlroots backend.");
            return false;
        }
        if (m_wlr_session && !m_wlr_session->active) {
            m_pending_wake_restore = true;
            ensure_own_logind_session_active();
        }
        log::info("[Backend] wlroots backend started successfully.");
        return true;
    }

void WlrootsBackend::stop() {
        log::info("[Backend] Stopping wlroots backend...");
    }

void WlrootsBackend::blank_outputs_for_shutdown() noexcept {
        for (auto& out : m_outputs) {
            if (out) {
                out->disable();
            }
        }
    }

void WlrootsBackend::shutdown() {
        if (m_shutting_down) return;
        m_shutting_down = true;
        if (m_alive_token) {
            *m_alive_token = false;
            m_alive_token.reset();
        }
        WorkspaceManager::instance().set_frame_scheduler({});
        WorkspaceManager::instance().set_scene_tree_destroy_callback({});
        FocusManager::instance().set_pointer_client_changed_callback({});
        AnimationManager::instance().set_frame_scheduler({});
        cancel_all_diffusion_animations();
        m_diffusion_gl_warp.shutdown();
        cleanup_lock_control();
        if (m_idle_timer) {
            wl_event_source_remove(m_idle_timer);
            m_idle_timer = nullptr;
        }
        if (m_sys_bus_src) {
            wl_event_source_remove(m_sys_bus_src);
            m_sys_bus_src = nullptr;
        }
        if (m_prepare_sleep_slot) {
            sd_bus_slot_unref(m_prepare_sleep_slot);
            m_prepare_sleep_slot = nullptr;
        }
        if (m_sys_bus) {
            sd_bus_unref(m_sys_bus);
            m_sys_bus = nullptr;
        }
        if (m_wlr_backend) {
            if (m_session_active_listener.link.next) { wl_list_remove(&m_session_active_listener.link); m_session_active_listener.link.next = nullptr; }
            if (m_new_output_listener.link.next) { wl_list_remove(&m_new_output_listener.link); m_new_output_listener.link.next = nullptr; }
            if (m_new_input_listener.link.next) { wl_list_remove(&m_new_input_listener.link); m_new_input_listener.link.next = nullptr; }
            if (m_cursor_motion_listener.link.next) { wl_list_remove(&m_cursor_motion_listener.link); m_cursor_motion_listener.link.next = nullptr; }
            if (m_cursor_motion_absolute_listener.link.next) { wl_list_remove(&m_cursor_motion_absolute_listener.link); m_cursor_motion_absolute_listener.link.next = nullptr; }
            if (m_cursor_button_listener.link.next) { wl_list_remove(&m_cursor_button_listener.link); m_cursor_button_listener.link.next = nullptr; }
            if (m_cursor_axis_listener.link.next) { wl_list_remove(&m_cursor_axis_listener.link); m_cursor_axis_listener.link.next = nullptr; }
            if (m_cursor_frame_listener.link.next) { wl_list_remove(&m_cursor_frame_listener.link); m_cursor_frame_listener.link.next = nullptr; }
            if (m_cursor_swipe_begin_listener.link.next) { wl_list_remove(&m_cursor_swipe_begin_listener.link); m_cursor_swipe_begin_listener.link.next = nullptr; }
            if (m_cursor_swipe_update_listener.link.next) { wl_list_remove(&m_cursor_swipe_update_listener.link); m_cursor_swipe_update_listener.link.next = nullptr; }
            if (m_cursor_swipe_end_listener.link.next) { wl_list_remove(&m_cursor_swipe_end_listener.link); m_cursor_swipe_end_listener.link.next = nullptr; }
            if (m_new_layer_surface_listener.link.next) { wl_list_remove(&m_new_layer_surface_listener.link); m_new_layer_surface_listener.link.next = nullptr; }
            if (m_new_session_lock_listener.link.next) { wl_list_remove(&m_new_session_lock_listener.link); m_new_session_lock_listener.link.next = nullptr; }
            if (m_output_mgr_apply_listener.link.next) { wl_list_remove(&m_output_mgr_apply_listener.link); m_output_mgr_apply_listener.link.next = nullptr; }
            if (m_output_mgr_test_listener.link.next) { wl_list_remove(&m_output_mgr_test_listener.link); m_output_mgr_test_listener.link.next = nullptr; }
            if (m_display_revert_timer) { wl_event_source_remove(m_display_revert_timer); m_display_revert_timer = nullptr; }
            if (m_display_identify_timer) { wl_event_source_remove(m_display_identify_timer); m_display_identify_timer = nullptr; }
            if (m_session_lock_new_surface_listener.link.next) { wl_list_remove(&m_session_lock_new_surface_listener.link); m_session_lock_new_surface_listener.link.next = nullptr; }
            if (m_session_lock_unlock_listener.link.next) { wl_list_remove(&m_session_lock_unlock_listener.link); m_session_lock_unlock_listener.link.next = nullptr; }
            if (m_session_lock_destroy_listener.link.next) { wl_list_remove(&m_session_lock_destroy_listener.link); m_session_lock_destroy_listener.link.next = nullptr; }
            set_lock_surface(nullptr);
            for (auto& ls : m_lock_surfaces) {
                if (!ls) continue;
                if (ls->destroy.link.next) {
                    wl_list_remove(&ls->destroy.link);
                    ls->destroy.link.next = nullptr;
                }
                if (ls->commit.link.next) {
                    wl_list_remove(&ls->commit.link);
                    ls->commit.link.next = nullptr;
                }
                safe_remove_listener(ls->scene_tree_destroy);
                ls->scene_tree = nullptr;
            }
            m_lock_surfaces.clear();
            m_current_lock = nullptr;
            if (m_new_xdg_surface_listener.link.next) { wl_list_remove(&m_new_xdg_surface_listener.link); m_new_xdg_surface_listener.link.next = nullptr; }
            if (m_new_xdg_popup_listener.link.next) { wl_list_remove(&m_new_xdg_popup_listener.link); m_new_xdg_popup_listener.link.next = nullptr; }
            if (m_request_set_selection_listener.link.next) { wl_list_remove(&m_request_set_selection_listener.link); m_request_set_selection_listener.link.next = nullptr; }
            if (m_request_set_primary_selection_listener.link.next) { wl_list_remove(&m_request_set_primary_selection_listener.link); m_request_set_primary_selection_listener.link.next = nullptr; }
            if (m_request_start_drag_listener.link.next) { wl_list_remove(&m_request_start_drag_listener.link); m_request_start_drag_listener.link.next = nullptr; }
            if (m_start_drag_listener.link.next) { wl_list_remove(&m_start_drag_listener.link); m_start_drag_listener.link.next = nullptr; }
            if (m_drag_destroy_listener.link.next) { wl_list_remove(&m_drag_destroy_listener.link); m_drag_destroy_listener.link.next = nullptr; }
            if (m_baseline_keyboard) {
                wlr_keyboard_finish(m_baseline_keyboard);
                free(m_baseline_keyboard);
                m_baseline_keyboard = nullptr;
            }

            // Bug 1: explicit cleanup of layer surface wrappers before backend
            // teardown so cleanup is deterministic and does not depend on wlroots
            // firing destroy signals during wlr_backend_destroy.
            for (auto* w : m_layer_surfaces) {
                if (w->surface_id != 0) {
                    SurfaceManager::instance().remove_surface(w->surface_id);
                    w->surface_id = 0;
                }
                if (w->commit.link.next)  { wl_list_remove(&w->commit.link);  w->commit.link.next  = nullptr; }
                if (w->destroy.link.next) { wl_list_remove(&w->destroy.link); w->destroy.link.next = nullptr; }
                if (w->map.link.next)     { wl_list_remove(&w->map.link);     w->map.link.next     = nullptr; }
                if (w->unmap.link.next)   { wl_list_remove(&w->unmap.link);   w->unmap.link.next   = nullptr; }
                if (w->output_destroy.link.next) { wl_list_remove(&w->output_destroy.link); w->output_destroy.link.next = nullptr; }
                w->tracked_output = nullptr;
                delete w;
            }
            m_layer_surfaces.clear();

            for (auto* p : m_popups) {
                if (p->commit.link.next) { wl_list_remove(&p->commit.link); p->commit.link.next = nullptr; }
                if (p->reposition.link.next) { wl_list_remove(&p->reposition.link); p->reposition.link.next = nullptr; }
                if (p->destroy.link.next) { wl_list_remove(&p->destroy.link); p->destroy.link.next = nullptr; }
                delete p;
            }
            m_popups.clear();

            for (auto& t : m_toplevels) {
                if (!t) continue;
                if (t->surface_id != 0) {
                    SurfaceManager::instance().remove_surface(t->surface_id);
                    t->surface_id = 0;
                }
                AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(t.get()));
                if (t->frame && t->toplevel) {
                    detach_ssd_frame(t.get());
                }
                cleanup_foreign_toplevel_native(t.get());
                if (t->fade_timer != nullptr) {
                    wl_event_source_remove(t->fade_timer);
                    t->fade_timer = nullptr;
                }
                if (t->map.link.next) { wl_list_remove(&t->map.link); t->map.link.next = nullptr; }
                if (t->unmap.link.next) { wl_list_remove(&t->unmap.link); t->unmap.link.next = nullptr; }
                if (t->commit.link.next) { wl_list_remove(&t->commit.link); t->commit.link.next = nullptr; }
                if (t->set_app_id.link.next) { wl_list_remove(&t->set_app_id.link); t->set_app_id.link.next = nullptr; }
                if (t->set_title.link.next) { wl_list_remove(&t->set_title.link); t->set_title.link.next = nullptr; }
                if (t->set_parent.link.next) { wl_list_remove(&t->set_parent.link); t->set_parent.link.next = nullptr; }
                detach_xdg_dialog(t.get());
                if (t->destroy.link.next) { wl_list_remove(&t->destroy.link); t->destroy.link.next = nullptr; }
                if (t->request_maximize.link.next) { wl_list_remove(&t->request_maximize.link); t->request_maximize.link.next = nullptr; }
                if (t->request_fullscreen.link.next) { wl_list_remove(&t->request_fullscreen.link); t->request_fullscreen.link.next = nullptr; }
                if (t->request_minimize.link.next) { wl_list_remove(&t->request_minimize.link); t->request_minimize.link.next = nullptr; }
                if (t->request_move.link.next) { wl_list_remove(&t->request_move.link); t->request_move.link.next = nullptr; }
                if (t->request_resize.link.next) { wl_list_remove(&t->request_resize.link); t->request_resize.link.next = nullptr; }
                if (t->assigned_output_destroy.link.next) { wl_list_remove(&t->assigned_output_destroy.link); t->assigned_output_destroy.link.next = nullptr; }
                t->tracked_assigned_output = nullptr;
            }
            m_toplevels.clear();
            m_active_toplevel = nullptr;
            m_grabbed_toplevel = nullptr;
            m_focus_mru.clear();
            m_alttab_snapshot.clear();

            if (m_xwayland) {
                if (m_xwayland_ready.link.next) { wl_list_remove(&m_xwayland_ready.link); m_xwayland_ready.link.next = nullptr; }
                if (m_xwayland_new_surface.link.next) { wl_list_remove(&m_xwayland_new_surface.link); m_xwayland_new_surface.link.next = nullptr; }
                if (m_xwayland_destroy.link.next) { wl_list_remove(&m_xwayland_destroy.link); m_xwayland_destroy.link.next = nullptr; }
                if (m_xwayland_server_start.link.next) { wl_list_remove(&m_xwayland_server_start.link); m_xwayland_server_start.link.next = nullptr; }
                if (m_xwayland_server_destroy.link.next) { wl_list_remove(&m_xwayland_server_destroy.link); m_xwayland_server_destroy.link.next = nullptr; }
                for (auto& w : m_xwayland_surfaces) {
                    if (!w) continue;
                    if (w->surface_id != 0) {
                        SurfaceManager::instance().remove_surface(w->surface_id);
                        w->surface_id = 0;
                    }
                    if (w->frame && w->xsurface) {
                        detach_xwayland_ssd_frame(w.get());
                    }
                    safe_remove_listener(w->client_scene_tree_destroy);
                    cleanup_foreign_toplevel_xwayland(w.get());
                    if (w->associate.link.next) { wl_list_remove(&w->associate.link); w->associate.link.next = nullptr; }
                    if (w->dissociate.link.next) { wl_list_remove(&w->dissociate.link); w->dissociate.link.next = nullptr; }
                    if (w->map.link.next) { wl_list_remove(&w->map.link); w->map.link.next = nullptr; }
                    if (w->unmap.link.next) { wl_list_remove(&w->unmap.link); w->unmap.link.next = nullptr; }
                    if (w->destroy.link.next) { wl_list_remove(&w->destroy.link); w->destroy.link.next = nullptr; }
                    if (w->request_configure.link.next) { wl_list_remove(&w->request_configure.link); w->request_configure.link.next = nullptr; }
                    if (w->request_move.link.next) { wl_list_remove(&w->request_move.link); w->request_move.link.next = nullptr; }
                    if (w->request_resize.link.next) { wl_list_remove(&w->request_resize.link); w->request_resize.link.next = nullptr; }
                    if (w->request_maximize.link.next) { wl_list_remove(&w->request_maximize.link); w->request_maximize.link.next = nullptr; }
                    if (w->request_minimize.link.next) { wl_list_remove(&w->request_minimize.link); w->request_minimize.link.next = nullptr; }
                    if (w->request_fullscreen.link.next) { wl_list_remove(&w->request_fullscreen.link); w->request_fullscreen.link.next = nullptr; }
                    if (w->request_activate.link.next) { wl_list_remove(&w->request_activate.link); w->request_activate.link.next = nullptr; }
                    if (w->set_title.link.next) { wl_list_remove(&w->set_title.link); w->set_title.link.next = nullptr; }
                    if (w->set_class.link.next) { wl_list_remove(&w->set_class.link); w->set_class.link.next = nullptr; }
                    if (w->assigned_output_destroy.link.next) { wl_list_remove(&w->assigned_output_destroy.link); w->assigned_output_destroy.link.next = nullptr; }
                    w->tracked_assigned_output = nullptr;
                }
                m_xwayland_surfaces.clear();
                for (auto& u : m_xwayland_unmanaged) {
                    safe_remove_listener(u->scene_tree_destroy);
                    if (u->xsurface && u->xsurface->data == u->scene_tree) {
                        u->xsurface->data = nullptr;
                    }
                    if (u->associate.link.next) { wl_list_remove(&u->associate.link); u->associate.link.next = nullptr; }
                    if (u->dissociate.link.next) { wl_list_remove(&u->dissociate.link); u->dissociate.link.next = nullptr; }
                    if (u->map.link.next) { wl_list_remove(&u->map.link); u->map.link.next = nullptr; }
                    if (u->unmap.link.next) { wl_list_remove(&u->unmap.link); u->unmap.link.next = nullptr; }
                    if (u->destroy.link.next) { wl_list_remove(&u->destroy.link); u->destroy.link.next = nullptr; }
                    if (u->request_configure.link.next) { wl_list_remove(&u->request_configure.link); u->request_configure.link.next = nullptr; }
                    if (u->set_geometry.link.next) { wl_list_remove(&u->set_geometry.link); u->set_geometry.link.next = nullptr; }
                }
                m_xwayland_unmanaged.clear();
                wlr_xwayland_destroy(m_xwayland);
                m_xwayland = nullptr;
                m_xwayland_is_ready = false;
                m_last_xwayland_workareas.clear();
            }

            TinexusDecorationManager::instance().shutdown();

            if (m_thumb_timer) {
                wl_event_source_remove(m_thumb_timer);
                m_thumb_timer = nullptr;
            }
            if (m_pending_close_timer) {
                wl_event_source_remove(m_pending_close_timer);
                m_pending_close_timer = nullptr;
            }
            if (m_ws_windows_sync_timer) {
                wl_event_source_remove(m_ws_windows_sync_timer);
                m_ws_windows_sync_timer = nullptr;
            }
            m_ws_windows_sync_pending = false;
            m_pending_close_window_id = 0;
            if (m_thumb_scratch_buf) {
                wlr_buffer_drop(m_thumb_scratch_buf);
                m_thumb_scratch_buf = nullptr;
            }
            m_thumb_slots.clear();
            m_thumb_shm.close();
            if (m_idle_timer) {
                wl_event_source_remove(m_idle_timer);
                m_idle_timer = nullptr;
            }
            for (auto& sw : m_switches) {
                if (sw->toggle.link.next) { wl_list_remove(&sw->toggle.link); sw->toggle.link.next = nullptr; }
                if (sw->destroy.link.next) { wl_list_remove(&sw->destroy.link); sw->destroy.link.next = nullptr; }
            }
            m_switches.clear();

            destroy_splash_curtains();

            if (m_scene) {
                wlr_scene_node_destroy(&m_scene->tree.node);
                m_scene = nullptr;
                m_scene_output_layout = nullptr;
                m_scene_tree_background = nullptr;
                m_scene_tree_bottom = nullptr;
                m_scene_tree_normal = nullptr;
                m_scene_tree_popup = nullptr;
                m_scene_tree_fullscreen = nullptr;
                m_bg_rect = nullptr;
            }

            if (m_overlay_scene) {
                wlr_scene_node_destroy(&m_overlay_scene->tree.node);
                m_overlay_scene = nullptr;
                m_overlay_scene_layout = nullptr;
                m_scene_tree_top = nullptr;
                m_scene_tree_overlay = nullptr;
                m_drag_icons_tree = nullptr;
                m_lock_cover_rect = nullptr;
            }
            BlurManager::instance().shutdown();
            {
                std::error_code ec;
                std::filesystem::remove(
                    tinexus::common::RuntimePaths::get_compositor_blur_state_path(), ec);
            }

            if (m_cursor_shake_timer) {
                wl_event_source_remove(m_cursor_shake_timer);
                m_cursor_shake_timer = nullptr;
            }
            if (m_launch_cursor_timer) {
                wl_event_source_remove(m_launch_cursor_timer);
                m_launch_cursor_timer = nullptr;
            }
            if (m_paste_timer) {
                wl_event_source_remove(m_paste_timer);
                m_paste_timer = nullptr;
            }
            m_paste_pending = false;
            m_pending_launches.clear();
            if (m_request_cursor_listener.link.next) {
                wl_list_remove(&m_request_cursor_listener.link);
                m_request_cursor_listener.link.next = nullptr;
            }
            if (m_client_cursor_destroy_listener.link.next) {
                wl_list_remove(&m_client_cursor_destroy_listener.link);
                m_client_cursor_destroy_listener.link.next = nullptr;
            }
            m_client_cursor_surface = nullptr;

            for (auto*& mgr : m_cursor_size_mgrs) {
                if (mgr) {
                    wlr_xcursor_manager_destroy(mgr);
                    mgr = nullptr;
                }
            }
            for (auto& pw : m_pointers) {
                if (!pw) continue;
                if (pw->destroy.link.next) {
                    wl_list_remove(&pw->destroy.link);
                    pw->destroy.link.next = nullptr;
                }
                if (m_cursor && pw->device) {
                    wlr_cursor_detach_input_device(m_cursor, pw->device);
                }
            }
            m_pointers.clear();
            for (auto& kw : m_keyboards) {
                if (!kw) continue;
                if (kw->modifiers.link.next) { wl_list_remove(&kw->modifiers.link); kw->modifiers.link.next = nullptr; }
                if (kw->key.link.next) { wl_list_remove(&kw->key.link); kw->key.link.next = nullptr; }
                if (kw->destroy.link.next) { wl_list_remove(&kw->destroy.link); kw->destroy.link.next = nullptr; }
            }
            m_keyboards.clear();
            m_cursor_mgr = nullptr;
            set_snap_preview_output(nullptr);
            for (auto& out : m_outputs) {
                if (out) {
                    out->set_destroy_callback({});
                }
            }
            m_outputs.clear();

            if (m_cursor) {
                wlr_cursor_destroy(m_cursor);
                m_cursor = nullptr;
            }
            if (m_output_layout) {
                wlr_output_layout_destroy(m_output_layout);
                m_output_layout = nullptr;
            }
            if (m_wlr_allocator) {
                wlr_allocator_destroy(m_wlr_allocator);
                m_wlr_allocator = nullptr;
            }
            if (m_wlr_renderer) {
                wlr_renderer_destroy(m_wlr_renderer);
                m_wlr_renderer = nullptr;
            }
            wlr_backend_destroy(m_wlr_backend);
            m_wlr_backend = nullptr;
            m_wlr_session = nullptr;
            m_wlr_compositor = nullptr;
            m_wlr_shm = nullptr;
            m_data_device_manager = nullptr;
            m_data_control_manager = nullptr;
            m_primary_selection_manager = nullptr;
            m_screencopy_manager = nullptr;
            m_ext_image_copy_capture_mgr = nullptr;
            m_ext_output_capture_src_mgr = nullptr;
            m_ext_foreign_toplevel_list = nullptr;
            m_linux_dmabuf = nullptr;
            m_seat = nullptr;
            m_applied_client_cursor = nullptr;
            m_layer_shell = nullptr;
            m_xdg_shell = nullptr;
            if (m_xdg_new_dialog.link.next) {
                wl_list_remove(&m_xdg_new_dialog.link);
                m_xdg_new_dialog.link.next = nullptr;
            }
            m_xdg_wm_dialog = nullptr;
            m_foreign_v2 = nullptr;
            m_foreign_registry = nullptr;
            m_session_lock_mgr = nullptr;
            m_fractional_scale_mgr = nullptr;
            m_presentation = nullptr;
            m_foreign_toplevel_mgr = nullptr;
            m_pointer_gestures = nullptr;
            m_active_xwayland = nullptr;
            m_grab_xwayland = nullptr;
        }
        if (m_seatd_pid > 0) {
            ::kill(m_seatd_pid, SIGTERM);
            ::waitpid(m_seatd_pid, nullptr, WNOHANG);
            m_seatd_pid = -1;
        }
        log::info("[Backend] Shutting down wlroots backend...");
    }

struct wl_display* WlrootsBackend::display() {
        return m_display;
    }

BackendType WlrootsBackend::type() const noexcept { return BackendType::Wlroots; }

bool WlrootsBackend::is_xdg_surface_initialized(struct wlr_xdg_surface* base) noexcept {
        return base && base->initialized;
    }

uint32_t WlrootsBackend::xdg_shell_version(struct wlr_xdg_toplevel* toplevel) noexcept {
        return (toplevel && toplevel->base && toplevel->base->client && toplevel->base->client->shell)
            ? toplevel->base->client->shell->version : 0;
    }

void WlrootsBackend::set_layer_surface_output(LayerSurfaceWrapper* w, struct wlr_output* out) noexcept {
        if (!w) return;
        if (w->tracked_output == out && (!w->layer_surface || w->layer_surface->output == out)) {
            return;
        }
        if (w->output_destroy.link.next) {
            wl_list_remove(&w->output_destroy.link);
            w->output_destroy.link.next = nullptr;
        }
        w->tracked_output = out;
        if (w->layer_surface) {
            w->layer_surface->output = out;
        }
        if (out) {
            w->output_destroy.notify = [](struct wl_listener* l, void*) {
                LayerSurfaceWrapper* lw = wl_container_of(l, lw, output_destroy);
                if (lw->output_destroy.link.next) {
                    wl_list_remove(&lw->output_destroy.link);
                    lw->output_destroy.link.next = nullptr;
                }
                lw->tracked_output = nullptr;
                if (lw->layer_surface) {
                    lw->layer_surface->output = nullptr;
                }
            };
            wl_signal_add(&out->events.destroy, &w->output_destroy);
        }
    }

struct wlr_scene_tree* WlrootsBackend::scene_tree_for_layer(enum zwlr_layer_shell_v1_layer layer) const noexcept {
        struct wlr_scene_tree* parent = m_scene_tree_top;
        switch (layer) {
            case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
                parent = m_scene_tree_background;
                break;
            case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
                parent = m_scene_tree_bottom;
                break;
            case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
                parent = m_scene_tree_top;
                break;
            case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
                parent = m_scene_tree_overlay;
                break;
        }
        if (!parent) {
            parent = m_scene_tree_top ? m_scene_tree_top : &m_scene->tree;
        }
        return parent;
    }

void WlrootsBackend::safe_remove_listener(struct wl_listener& l) noexcept {
        if (l.link.next && l.link.prev && l.link.next != &l.link) {
            wl_list_remove(&l.link);
        }
        wl_list_init(&l.link);
    }

struct wlr_output* WlrootsBackend::resolve_output_for_layer_surface(struct wlr_layer_surface_v1* layer_surface) const {
        if (layer_surface && layer_surface->output) {
            return layer_surface->output;
        }
        struct wlr_output* out = nullptr;
        if (m_cursor) {
            out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
        }
        if (!out && m_active_toplevel) {
            out = get_output_for_toplevel(m_active_toplevel);
        }
        if (!out) {
            out = wlr_output_layout_output_at(m_output_layout, 0, 0);
        }
        if (!out) {
            for (const auto& o : m_outputs) {
                if (o && o->get_wlr_output()) {
                    struct wlr_box box{};
                    wlr_output_layout_get_box(m_output_layout, o->get_wlr_output(), &box);
                    if (box.width > 0 && box.height > 0) {
                        out = o->get_wlr_output();
                        break;
                    }
                }
            }
        }
        if (!out && !m_outputs.empty() && m_outputs.front()) {
            out = m_outputs.front()->get_wlr_output();
        }
        return out;
    }

void WlrootsBackend::handle_new_layer_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_layer_surface_listener);
        auto* layer_surface = static_cast<struct wlr_layer_surface_v1*>(data);
        if (!self || !layer_surface || !layer_surface->surface) {
            log::warn("[LayerShell] Ignoring null layer surface");
            return;
        }

        log::info("[LayerShell] New layer surface created: namespace='{}', layer={}",
            layer_surface->wl_namespace ? layer_surface->wl_namespace : "none",
            static_cast<int>(layer_surface->pending.layer));

        if (!layer_surface->output) {
            layer_surface->output = self->resolve_output_for_layer_surface();
        }

        struct wlr_scene_tree* parent = self->scene_tree_for_layer(layer_surface->pending.layer);

        struct wlr_scene_layer_surface_v1* scene_layer =
            wlr_scene_layer_surface_v1_create(parent, layer_surface);
        if (!scene_layer) {
            log::error("[LayerShell] Failed to create scene layer surface for namespace='{}'",
                       layer_surface->wl_namespace ? layer_surface->wl_namespace : "none");
            return;
        }
        layer_surface->data = scene_layer->tree;

        auto* wrapper = new LayerSurfaceWrapper();
        wrapper->layer_surface = layer_surface;
        wrapper->scene_layer = scene_layer;
        wrapper->backend = self;
        wrapper->last_layer = layer_surface->pending.layer;
        set_layer_surface_output(wrapper, layer_surface->output);

        // Register layer surface with SurfaceManager to track lifecycle
        pid_t client_pid = -1;
        if (layer_surface->resource) {
            struct wl_client* client = wl_resource_get_client(layer_surface->resource);
            if (client) {
                wl_client_get_credentials(client, &client_pid, nullptr, nullptr);
            }
        }
        wrapper->surface_id = SurfaceManager::instance().create_surface(
            client_pid,
            layer_surface->wl_namespace ? layer_surface->wl_namespace : ""
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::LayerSurface);

        self->m_layer_surfaces.push_back(wrapper);

        const std::string ns = layer_surface->wl_namespace ? layer_surface->wl_namespace : "";
        if (BlurManager::instance().is_namespace_blurred(ns) || BlurManager::instance().is_surface_blurred(layer_surface->surface)) {
            log::info("[LayerShell] Enabling Dual-Kawase background blur for surface in namespace '{}'", ns);
            BlurManager::instance().register_surface_blur(layer_surface->surface, nullptr);
        }

        wrapper->destroy.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, destroy);
            WlrootsBackend* b = w->backend;
            struct wlr_output* out = (w->layer_surface) ? w->layer_surface->output : nullptr;
            const char* destroyed_ns = (w->layer_surface && w->layer_surface->wl_namespace)
                ? w->layer_surface->wl_namespace : "";
            const bool is_lock_ns = (std::strcmp(destroyed_ns, "tinexus-lock") == 0 ||
                                     std::strcmp(destroyed_ns, "lock") == 0 ||
                                     std::strcmp(destroyed_ns, "lockscreen") == 0);
            const bool is_dock_ns = (std::strcmp(destroyed_ns, "dock") == 0 ||
                                     std::strcmp(destroyed_ns, "tinexus-dock") == 0);
            const bool matches_active_lock_surface =
                (b && w->layer_surface && w->layer_surface->surface && w->layer_surface->surface == b->m_lock_surface);
            const bool was_lock_layer = b && b->m_is_locked && b->m_current_lock == nullptr && (
                matches_active_lock_surface ||
                (b->m_lock_surface == nullptr && is_lock_ns)
            );

            // Defend against memory reuse bug: clear focus if this was the focused surface
            bool had_kb_focus = false;
            if (w->layer_surface && w->layer_surface->surface) {
                BlurManager::instance().unregister_surface_blur(w->layer_surface->surface);
                if (FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                    had_kb_focus = true;
                }
            }

            // CRITICAL: Unregister w from tracking FIRST before enabling surfaces or deleting w
            if (b) {
                auto it = std::find(b->m_layer_surfaces.begin(), b->m_layer_surfaces.end(), w);
                if (it != b->m_layer_surfaces.end()) {
                    b->m_layer_surfaces.erase(it);
                }
            }

            // Remove surface record from SurfaceManager to prevent record accumulation
            if (w->surface_id != 0) {
                SurfaceManager::instance().remove_surface(w->surface_id);
                w->surface_id = 0;
            }

            // Bug 6: guard all three link removals to match the popup destroy
            // handler pattern and prevent double-remove under reentrancy.
            if (w->destroy.link.next) { wl_list_remove(&w->destroy.link); w->destroy.link.next = nullptr; }
            if (w->commit.link.next)  { wl_list_remove(&w->commit.link);  w->commit.link.next  = nullptr; }
            if (w->map.link.next)     { wl_list_remove(&w->map.link);     w->map.link.next     = nullptr; }
            if (w->unmap.link.next)   { wl_list_remove(&w->unmap.link);   w->unmap.link.next   = nullptr; }
            if (w->output_destroy.link.next) { wl_list_remove(&w->output_destroy.link); w->output_destroy.link.next = nullptr; }
            w->tracked_output = nullptr;
            delete w;

            if (is_dock_ns && b) {
                b->m_dock_blur_visible = false;
                b->m_has_dock_blur_rect = false;
            }

            if (was_lock_layer && b && b->m_is_locked) {
                if (b->m_greeter_mode) {
                    log::info("[LayerShell] Greeter lock layer destroyed — marking greeter UNLOCKED");
                    b->m_greeter_locked = false;
                    b->sync_locked_flag();
                    b->set_lock_surface(nullptr);
                    b->set_layer_surfaces_enabled(true);
                } else {
                    log::warn("[LayerShell] Lock screen layer destroyed while locked — keeping session LOCKED");
                    b->set_lock_surface(nullptr);
                    b->m_lock_sm.surface_destroyed();
                    b->sync_locked_flag();
                    b->update_lock_cover_geometry();
                }
            } else if (matches_active_lock_surface && b) {
                b->set_lock_surface(nullptr);
                b->m_lock_sm.surface_destroyed();
                b->update_lock_cover_geometry();
            }

            if (b && (was_lock_layer || had_kb_focus) && !b->m_is_locked) {
                b->restore_top_window_focus();
            }

            if (b && out) {
                b->rearrange_layers(out);
            }
            if (b) {
                b->mark_output_overlay_dirty(out, true);
            }
        };
        wl_signal_add(&layer_surface->events.destroy, &wrapper->destroy);

        wrapper->map.notify = [](struct wl_listener* l, void* /*d*/) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, map);
            if (!w || !w->backend || !w->layer_surface) return;
            const char* ns = w->layer_surface->wl_namespace;
            const bool is_lock_ns = (ns && (std::strcmp(ns, "tinexus-lock") == 0 ||
                                            std::strcmp(ns, "lock") == 0 ||
                                            std::strcmp(ns, "lockscreen") == 0));
            bool allow_enable = !w->backend->m_is_locked;
            if (is_lock_ns && w->layer_surface->surface) {
                if (w->backend->m_greeter_mode) {
                    if (w->backend->m_lock_surface == nullptr ||
                        w->backend->m_lock_surface == w->layer_surface->surface ||
                        wl_resource_get_client(w->backend->m_lock_surface->resource) ==
                            wl_resource_get_client(w->layer_surface->surface->resource)) {
                        allow_enable = true;
                    }
                } else {
                    pid_t client_pid = -1;
                    if (w->layer_surface->surface->resource) {
                        if (struct wl_client* cl = wl_resource_get_client(w->layer_surface->surface->resource)) {
                            wl_client_get_credentials(cl, &client_pid, nullptr, nullptr);
                        }
                    }
                    const pid_t expected_pid = w->backend->m_lock_sm.tracked_pid();
                    allow_enable = w->backend->m_lock_sm.is_locked() && expected_pid > 0 && client_pid == expected_pid;
                }
            }
            if (w->scene_layer && w->scene_layer->tree) {
                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, allow_enable);
            }
            if (w->layer_surface->output) {
                w->backend->rearrange_layers(w->layer_surface->output);
            }
            w->backend->mark_output_overlay_dirty(w->layer_surface->output, true);
        };
        wl_signal_add(&layer_surface->surface->events.map, &wrapper->map);

        wrapper->unmap.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, unmap);
            if (w && w->layer_surface && w->layer_surface->surface) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
                const char* ns = w->layer_surface->wl_namespace;
                if (w->backend && ns && (std::strcmp(ns, "dock") == 0 || std::strcmp(ns, "tinexus-dock") == 0)) {
                    w->backend->m_dock_blur_visible = false;
                    w->backend->m_has_dock_blur_rect = false;
                }
                if (w->backend && FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    if (w->backend->m_lock_surface) {
                        FocusManager::instance().set_keyboard_focus(w->backend->m_lock_surface);
                    } else {
                        w->backend->restore_top_window_focus();
                    }
                }
                if (w->backend && w->layer_surface->output) {
                    w->backend->rearrange_layers(w->layer_surface->output);
                }
                if (w->backend) {
                    w->backend->mark_output_overlay_dirty(w->layer_surface->output, true);
                }
            }
        };
        wl_signal_add(&layer_surface->surface->events.unmap, &wrapper->unmap);

        wrapper->commit.notify = [](struct wl_listener* l, void* d) {
            LayerSurfaceWrapper* w = wl_container_of(l, w, commit);
            if (!w || !w->layer_surface || !w->scene_layer || !w->backend) return;
            if (w->layer_surface->current.layer != w->last_layer) {
                w->last_layer = w->layer_surface->current.layer;
                struct wlr_scene_tree* target_tree = w->backend->scene_tree_for_layer(w->last_layer);
                if (target_tree && w->scene_layer->tree) {
                    wlr_scene_node_reparent(&w->scene_layer->tree->node, target_tree);
                    log::info("[LayerShell] Reparented namespace='{}' to layer={}",
                              w->layer_surface->wl_namespace ? w->layer_surface->wl_namespace : "none",
                              static_cast<int>(w->last_layer));
                }
            }
            if (w->layer_surface->initial_commit || w->layer_surface->current.committed != 0) {
                if (!w->layer_surface->output) {
                    set_layer_surface_output(w, w->backend->resolve_output_for_layer_surface());
                }
                if (w->layer_surface->output) {
                    w->backend->rearrange_layers(w->layer_surface->output);
                }
            }

            if (w->layer_surface->current.exclusive_zone != w->last_exclusive_zone) {
                w->last_exclusive_zone = w->layer_surface->current.exclusive_zone;
                if (w->layer_surface->output) {
                    w->backend->recalculate_output_work_area(w->layer_surface->output);
                }
            }

            log::debug("[LayerShell] commit.notify! namespace={}, actual_height={}",
                w->layer_surface->wl_namespace ? w->layer_surface->wl_namespace : "null",
                w->layer_surface->surface->current.height);

            // Bug 4: replaced std::string(ns) == "literal" with strcmp to
            // eliminate heap allocations on every commit (~180/sec under normal
            // shell+dock+wallpaper usage). "tinexus-launcher" exceeds SSO.
            const char* ns = w->layer_surface->wl_namespace;
            bool is_launcher = (ns && (strcmp(ns, "launcher") == 0 || strcmp(ns, "tinexus-launcher") == 0));
            bool is_lock_ns = (ns && (strcmp(ns, "tinexus-lock") == 0 ||
                                      strcmp(ns, "lock") == 0 ||
                                      strcmp(ns, "lockscreen") == 0));

            if (is_lock_ns && w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (!w->backend->m_greeter_mode) {
                    pid_t client_pid = -1;
                    if (w->layer_surface->surface->resource) {
                        if (struct wl_client* cl = wl_resource_get_client(w->layer_surface->surface->resource)) {
                            wl_client_get_credentials(cl, &client_pid, nullptr, nullptr);
                        }
                    }
                    const pid_t expected_pid = w->backend->m_lock_sm.tracked_pid();
                    if (!w->backend->m_lock_sm.is_locked() || expected_pid <= 0 || client_pid != expected_pid) {
                        log::warn("[LayerShell] Rejecting unauthorized lock-namespace surface '{}' from pid={} (tracked_pid={})",
                                  ns ? ns : "", client_pid, expected_pid);
                        if (w->scene_layer && w->scene_layer->tree) {
                            wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                        }
                        return;
                    }
                    const bool need_hide_layers = (w->backend->m_lock_surface != w->layer_surface->surface);
                    w->backend->m_lock_sm.lock_surface_mapped();
                    w->backend->sync_locked_flag();
                    w->backend->set_lock_surface(w->layer_surface->surface);
                    if (need_hide_layers) {
                        w->backend->set_layer_surfaces_enabled(false);
                    }
                    w->backend->update_lock_cover_geometry();
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_set_enabled(&w->scene_layer->tree->node, true);
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    w->backend->dismiss_splash_curtain("layer-lock");
                } else {
                    if (w->backend->m_is_locked && w->backend->m_lock_surface != nullptr &&
                        w->backend->m_lock_surface != w->layer_surface->surface) {
                        struct wl_client* existing_client = wl_resource_get_client(w->backend->m_lock_surface->resource);
                        struct wl_client* incoming_client = wl_resource_get_client(w->layer_surface->surface->resource);
                        if (existing_client != incoming_client) {
                            log::warn("[LayerShell] Rejecting unauthorized lock-namespace surface while session already locked");
                            if (w->scene_layer && w->scene_layer->tree) {
                                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                            }
                            return;
                        }
                    }
                    const bool need_hide_layers = (w->backend->m_lock_surface != w->layer_surface->surface);
                    w->backend->m_greeter_locked = true;
                    w->backend->sync_locked_flag();
                    w->backend->set_lock_surface(w->layer_surface->surface);
                    if (need_hide_layers) {
                        w->backend->set_layer_surfaces_enabled(false);
                    }
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_set_enabled(&w->scene_layer->tree->node, true);
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                    w->backend->dismiss_splash_curtain("layer-lock");
                }
            } else if (!w->backend->m_is_locked && ns && w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (strcmp(ns, "tinexus-shell") == 0 || strcmp(ns, "shell") == 0 ||
                    strcmp(ns, "tinexus-dock") == 0 || strcmp(ns, "dock") == 0) {
                    w->backend->dismiss_splash_curtain(ns);
                }
                if (is_dock_layer_namespace(ns) && w->backend->m_shell_appgrid_blur_active &&
                    w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
                }
            }

            if (is_launcher) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                }
                if (w->layer_surface->surface && w->layer_surface->surface->mapped) {
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Granting keyboard focus to Launcher");
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                }
            } else if (!w->backend->m_is_locked && ns && strcmp(ns, "tinexus-desktop-menu") == 0 &&
                       w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY &&
                       w->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE &&
                       w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (w->scene_layer && w->scene_layer->tree) {
                    wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                }
                if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                    log::info("[LayerShell] Granting keyboard focus to desktop context menu");
                    FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                }
            }

            // Generic ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE support for
            // overlay/top modal layer surfaces (e.g. tinexus-polkit-agent auth dialogs).
            const bool is_shell_ns = (ns && strcmp(ns, "tinexus-shell") == 0);
            if (!is_lock_ns && !is_launcher && !is_shell_ns &&
                !w->backend->m_is_locked &&
                w->layer_surface->surface && w->layer_surface->surface->mapped) {
                const bool is_top_or_overlay =
                    (w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY ||
                     w->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP);
                if (is_top_or_overlay &&
                    w->layer_surface->current.keyboard_interactive ==
                        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
                    if (w->scene_layer && w->scene_layer->tree) {
                        wlr_scene_node_raise_to_top(&w->scene_layer->tree->node);
                    }
                    if (FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Granting EXCLUSIVE keyboard focus to '{}'",
                                  ns ? ns : "unnamed");
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                } else if (w->layer_surface->current.keyboard_interactive ==
                               ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE &&
                           FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                    w->backend->restore_top_window_focus();
                }
            }

            // Auto-focus heuristic for the unified shell using active input region extents
            // and layer-shell keyboard_interactive policy (so non-interactive toasts never steal focus).
            if (w->layer_surface->wl_namespace && strcmp(w->layer_surface->wl_namespace, "tinexus-shell") == 0) {
                const pixman_box32_t* ext = pixman_region32_extents(&w->layer_surface->surface->input_region);
                const bool kb_allowed =
                    (w->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
                const bool has_interactive_flyout = kb_allowed && ext && (ext->y2 > 100);
                const bool overlay_modal_active = w->backend->has_exclusive_overlay_surface(w->layer_surface->surface);
                if (has_interactive_flyout && !overlay_modal_active) {
                    if (w->backend->m_lock_surface == nullptr && FocusManager::instance().keyboard_focus() != w->layer_surface->surface) {
                        log::info("[LayerShell] Active flyout input_region y2={} > 100. Granting keyboard focus to Shell.", ext->y2);
                        FocusManager::instance().set_keyboard_focus(w->layer_surface->surface);
                    }
                } else if (!overlay_modal_active) {
                    if (FocusManager::instance().keyboard_focus() == w->layer_surface->surface) {
                        FocusManager::instance().set_keyboard_focus(nullptr);
                        
                        // Restore focus to top MRU window on the active workspace
                        if (w->backend->m_lock_surface == nullptr) {
                            w->backend->restore_top_window_focus();
                        } else {
                            FocusManager::instance().set_keyboard_focus(w->backend->m_lock_surface);
                        }
                    }
                }
            }

            const bool has_buf_commit =
                (w->layer_surface->surface->current.committed & WLR_SURFACE_STATE_BUFFER) != 0;
            if (has_buf_commit && w->layer_surface->wl_namespace) {
                auto bit = w->backend->m_surface_blur_regions.find(w->layer_surface->wl_namespace);
                if (bit != w->backend->m_surface_blur_regions.end() && bit->second.has_pending) {
                    bit->second.active = std::move(bit->second.pending);
                    bit->second.has_active = true;
                    bit->second.has_pending = false;
                }
            }

            // Wake composited overlay repaint immediately on ANY layer-surface state/buffer commit
            // so m_overlay_scene clients (dock, shell, launcher) never starve waiting on frame_done.
            // Scope dirtying to the layer surface's own output so activity on one monitor does not
            // force a full repaint/cross-GPU copy on idle monitors.
            const bool overlay_commit =
                (w->layer_surface->surface->current.committed != 0);
            w->backend->mark_output_overlay_dirty(w->layer_surface->output, overlay_commit);
        };
        wl_signal_add(&layer_surface->surface->events.commit, &wrapper->commit);
    }

WlrootsBackend::ToplevelWrapper* WlrootsBackend::find_toplevel_from_node(struct wlr_scene_node* node) {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr; cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& w : m_toplevels) {
                if (w->scene_tree && &w->scene_tree->node == cur) {
                    return w.get();
                }
            }
        }
        return nullptr;
    }

WlrootsBackend::XwaylandWrapper* WlrootsBackend::find_xwayland_from_node(struct wlr_scene_node* node) {
        if (!node) return nullptr;
        for (struct wlr_scene_node* cur = node; cur != nullptr; cur = (cur->parent ? &cur->parent->node : nullptr)) {
            for (const auto& w : m_xwayland_surfaces) {
                if (w->scene_tree && &w->scene_tree->node == cur) {
                    return w.get();
                }
            }
        }
        return nullptr;
    }

struct wlr_output* WlrootsBackend::get_output_for_xwayland(XwaylandWrapper* wrapper) {
        if (!wrapper || !wrapper->xsurface) return nullptr;
        struct wlr_output* out = wlr_output_layout_output_at(
            m_output_layout, wrapper->xsurface->x, wrapper->xsurface->y);
        if (!out && !m_outputs.empty()) {
            out = m_outputs.front()->get_wlr_output();
        }
        return out;
    }

void WlrootsBackend::handle_toplevel_set_app_id(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_app_id);
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        log::info("[XDGShell] toplevel set_app_id: app_id='{}'", app_id);
        if (wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = wrapper->toplevel->title;
            ext_st.app_id = wrapper->toplevel->app_id;
            wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
        }
        wrapper->backend->ensure_decoration_mode(wrapper);

        bool is_launcher = (std::string(app_id) == "tinexus-launcher" ||
                            std::string(app_id) == "launcher" ||
                            std::string(app_id) == tinexus::common::dbus::service::Launcher);
        if (is_launcher && wrapper->scene_tree && wrapper->backend && wrapper->backend->m_scene_tree_top) {
            wlr_scene_node_reparent(&wrapper->scene_tree->node, wrapper->backend->m_scene_tree_top);
            WorkspaceManager::instance().remove_window_from_workspace(
                reinterpret_cast<uint64_t>(wrapper));
            wrapper->backend->position_launcher_toplevel(wrapper, 640);
        } else if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_windows_state();
        }
    }

void WlrootsBackend::handle_toplevel_set_title(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_title);
        if (!wrapper || !wrapper->toplevel) return;
        const char* title = wrapper->toplevel->title ? wrapper->toplevel->title : "";
        if (wrapper->foreign_handle) {
            wlr_foreign_toplevel_handle_v1_set_title(wrapper->foreign_handle, title);
        }
        if (wrapper->ext_foreign_handle) {
            struct wlr_ext_foreign_toplevel_handle_v1_state ext_st{};
            ext_st.title = title;
            ext_st.app_id = wrapper->toplevel->app_id;
            wlr_ext_foreign_toplevel_handle_v1_update_state(wrapper->ext_foreign_handle, &ext_st);
        }
        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        std::string title_str = *title ? std::string(title) : app_id_str;
        WorkspaceManager::instance().update_fullscreen_space_label(
            reinterpret_cast<uint64_t>(wrapper), title_str);
        if (TinexusServer::instance()) {
            if (wrapper->backend && wrapper->backend->m_active_toplevel == wrapper) {
                TinexusServer::instance()->notify_focused_window(app_id_str, title_str, true, wrapper->is_fullscreen);
            } else {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_new_xdg_toplevel(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_xdg_surface_listener);
        auto* xdg_toplevel = static_cast<struct wlr_xdg_toplevel*>(data);
        if (!self || !xdg_toplevel || !xdg_toplevel->base || !xdg_toplevel->base->surface) {
            log::warn("[XDGShell] Ignoring null xdg_toplevel or uninitialized base surface");
            return;
        }

        log::info("[XDGShell] New XDG toplevel surface created (app_id='{}')",
                  xdg_toplevel->app_id ? xdg_toplevel->app_id : "unknown");

        auto wrapper = std::make_unique<ToplevelWrapper>();
        wrapper->toplevel = xdg_toplevel;
        wrapper->backend  = self;

        // Bug 2: Register surface with SurfaceManager to track lifecycle
        pid_t client_pid = -1;
        if (xdg_toplevel->base && xdg_toplevel->base->resource) {
            struct wl_client* client = wl_resource_get_client(xdg_toplevel->base->resource);
            if (client) {
                wl_client_get_credentials(client, &client_pid, nullptr, nullptr);
            }
        }
        wrapper->surface_id = SurfaceManager::instance().create_surface(
            client_pid,
            xdg_toplevel->app_id ? xdg_toplevel->app_id : ""
        );
        SurfaceManager::instance().assign_role(wrapper->surface_id, SurfaceRole::XdgToplevel);

        bool is_launcher = (xdg_toplevel->app_id &&
            (std::string(xdg_toplevel->app_id) == "tinexus-launcher" ||
             std::string(xdg_toplevel->app_id) == "launcher" ||
             std::string(xdg_toplevel->app_id) == tinexus::common::dbus::service::Launcher));

        // Assign to currently active workspace
        auto& ws_mgr = WorkspaceManager::instance();
        wrapper->workspace_id = ws_mgr.active_workspace_id();
        struct wlr_scene_tree* parent_tree = is_launcher ? self->m_scene_tree_top : ws_mgr.get_workspace_scene_tree(wrapper->workspace_id);
        if (!parent_tree) {
            parent_tree = is_launcher ? self->m_scene_tree_top : self->m_scene_tree_normal;
        }
        if (!parent_tree) {
            parent_tree = &self->m_scene->tree;
        }

        wrapper->scene_tree = wlr_scene_xdg_surface_create(parent_tree, xdg_toplevel->base);
        if (!wrapper->scene_tree) {
            log::error("[XDGShell] Failed to create scene tree node for toplevel!");
            return;
        }
        xdg_toplevel->base->data = wrapper->scene_tree;
        wrapper->frame = nullptr;

        if (!is_launcher) {
            ws_mgr.add_window_to_workspace(wrapper->workspace_id, reinterpret_cast<uint64_t>(wrapper.get()));
        }

        // Position window cleanly inside preferred spawn output's work area
        if (is_launcher) {
            self->position_launcher_toplevel(wrapper.get(), 640);
        } else {
            struct wlr_output* spawn_out = self->get_preferred_spawn_output();
            if (spawn_out) {
                set_wrapper_assigned_output(wrapper.get(), spawn_out);
            }
        }

        // map fires when the surface first attaches a buffer (i.e. is ready to show)
        wrapper->map.notify = handle_toplevel_map;
        wl_signal_add(&xdg_toplevel->base->surface->events.map, &wrapper->map);

        // unmap fires if the client unmaps without destroying the toplevel
        wrapper->unmap.notify = handle_toplevel_unmap;
        wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &wrapper->unmap);

        // commit fires on client commits (needed to send configure on initial_commit)
        wrapper->commit.notify = handle_toplevel_commit;
        wl_signal_add(&xdg_toplevel->base->surface->events.commit, &wrapper->commit);

        // set_app_id fires when the client updates or initializes its app_id
        wrapper->set_app_id.notify = handle_toplevel_set_app_id;
        wl_signal_add(&xdg_toplevel->events.set_app_id, &wrapper->set_app_id);

        // set_title fires when the client updates its window title
        wrapper->set_title.notify = handle_toplevel_set_title;
        wl_signal_add(&xdg_toplevel->events.set_title, &wrapper->set_title);

        // set_parent fires when toplevel updates or links to parent window
        wrapper->set_parent.notify = handle_toplevel_set_parent;
        wl_signal_add(&xdg_toplevel->events.set_parent, &wrapper->set_parent);

        if (struct wlr_xdg_dialog_v1* existing_dlg = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(xdg_toplevel)) {
            self->attach_xdg_dialog(wrapper.get(), existing_dlg);
        }

        // destroy — clean up our wrapper
        wrapper->destroy.notify = handle_toplevel_destroy;
        wl_signal_add(&xdg_toplevel->events.destroy, &wrapper->destroy);

        // State request listeners
        wrapper->request_maximize.notify = handle_toplevel_request_maximize;
        wl_signal_add(&xdg_toplevel->events.request_maximize, &wrapper->request_maximize);

        wrapper->request_fullscreen.notify = handle_toplevel_request_fullscreen;
        wl_signal_add(&xdg_toplevel->events.request_fullscreen, &wrapper->request_fullscreen);

        wrapper->request_minimize.notify = handle_toplevel_request_minimize;
        wl_signal_add(&xdg_toplevel->events.request_minimize, &wrapper->request_minimize);

        wrapper->request_move.notify = handle_toplevel_request_move;
        wl_signal_add(&xdg_toplevel->events.request_move, &wrapper->request_move);

        wrapper->request_resize.notify = handle_toplevel_request_resize;
        wl_signal_add(&xdg_toplevel->events.request_resize, &wrapper->request_resize);

        self->m_toplevels.push_back(std::move(wrapper));
    }

void WlrootsBackend::handle_popup_commit(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, commit);
        if (wrapper->popup && wrapper->popup->base && wrapper->popup->base->initial_commit) {
            if (wrapper->backend) {
                wrapper->backend->unconstrain_popup(wrapper->popup);
            }
            log::info("[XDGShell] Initial commit for popup: popup={} base_surface={} — scheduling configure",
                      static_cast<void*>(wrapper->popup),
                      static_cast<void*>(wrapper->popup->base->surface));
            wlr_xdg_surface_schedule_configure(wrapper->popup->base);
        }
        if (wrapper->scene_tree && wrapper->backend && wrapper->backend->m_active_toplevel) {
            if (wrapper->backend->m_active_toplevel->opacity < 1.0) {
                double op = wrapper->backend->m_active_toplevel->opacity;
                wlr_scene_node_for_each_buffer(&wrapper->scene_tree->node, set_buffer_opacity, &op);
            }
        }
    }

void WlrootsBackend::handle_popup_reposition(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, reposition);
        if (wrapper->popup && is_xdg_surface_initialized(wrapper->popup->base)) {
            if (wrapper->backend) {
                wrapper->backend->unconstrain_popup(wrapper->popup);
            }
            log::debug("[XDGShell] Popup reposition requested: popup={} base_surface={} — scheduling configure",
                       static_cast<void*>(wrapper->popup),
                       static_cast<void*>(wrapper->popup->base->surface));
            wlr_xdg_surface_schedule_configure(wrapper->popup->base);
        }
    }

void WlrootsBackend::handle_popup_destroy(struct wl_listener* listener, void* /*data*/) {
        PopupWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        log::info("[XDGShell] Popup destroyed: wrapper={} popup={} base_surface={}",
                  static_cast<void*>(wrapper),
                  static_cast<void*>(wrapper->popup),
                  static_cast<void*>(wrapper->popup && wrapper->popup->base ? wrapper->popup->base->surface : nullptr));

        if (wrapper->commit.link.next) {
            wl_list_remove(&wrapper->commit.link);
            wrapper->commit.link.next = nullptr;
        }
        if (wrapper->reposition.link.next) {
            wl_list_remove(&wrapper->reposition.link);
            wrapper->reposition.link.next = nullptr;
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (wrapper->backend) {
            auto it = std::find(wrapper->backend->m_popups.begin(), wrapper->backend->m_popups.end(), wrapper);
            if (it != wrapper->backend->m_popups.end()) {
                wrapper->backend->m_popups.erase(it);
            }
        }

        delete wrapper;
    }

void WlrootsBackend::handle_new_xdg_popup(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_xdg_popup_listener);
        auto* xdg_popup = static_cast<struct wlr_xdg_popup*>(data);
        if (!xdg_popup || !xdg_popup->base || !xdg_popup->base->surface) {
            log::warn("[XDGShell] Received invalid or null xdg_popup; ignoring");
            return;
        }

        // Circular parentage / self-parenting guard
        if (xdg_popup->parent == xdg_popup->base->surface) {
            log::error("[XDGShell] Circular popup hierarchy detected: popup is its own parent!");
            return;
        }

        log::info("[XDGShell] New XDG popup created: popup={} parent_surface={} base_surface={}",
                  static_cast<void*>(xdg_popup),
                  static_cast<void*>(xdg_popup->parent),
                  static_cast<void*>(xdg_popup->base ? xdg_popup->base->surface : nullptr));

        struct wlr_xdg_surface* parent_xdg = wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
        struct wlr_scene_tree* parent_tree = nullptr;

        if (parent_xdg && parent_xdg->data) {
            parent_tree = static_cast<struct wlr_scene_tree*>(parent_xdg->data);
        } else {
            struct wlr_layer_surface_v1* parent_layer = wlr_layer_surface_v1_try_from_wlr_surface(xdg_popup->parent);
            if (parent_layer && parent_layer->data) {
                parent_tree = static_cast<struct wlr_scene_tree*>(parent_layer->data);
            }
        }

        if (!parent_tree) {
            log::warn("[XDGShell] Could not determine popup parent scene tree; attaching to dedicated popup layer");
            parent_tree = self->m_scene_tree_popup ? self->m_scene_tree_popup : (self->m_scene_tree_top ? self->m_scene_tree_top : self->m_scene_tree_normal);
        }

        struct wlr_scene_tree* scene_tree = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);
        if (!scene_tree) {
            log::error("[XDGShell] wlr_scene_xdg_surface_create failed for popup");
            return;
        }

        xdg_popup->base->data = scene_tree;

        auto* wrapper = new PopupWrapper();
        wrapper->popup = xdg_popup;
        wrapper->scene_tree = scene_tree;
        wrapper->backend = self;
        self->m_popups.push_back(wrapper);

        wrapper->commit.notify = handle_popup_commit;
        wl_signal_add(&xdg_popup->base->surface->events.commit, &wrapper->commit);

        wrapper->destroy.notify = handle_popup_destroy;
        wl_signal_add(&xdg_popup->events.destroy, &wrapper->destroy);

        wrapper->reposition.notify = handle_popup_reposition;
        wl_signal_add(&xdg_popup->events.reposition, &wrapper->reposition);
    }

void WlrootsBackend::handle_toplevel_map(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, map);
        if (!wrapper || !wrapper->toplevel || !wrapper->toplevel->base || !wrapper->toplevel->base->surface) {
            return;
        }
        struct wlr_surface* surface = wrapper->toplevel->base->surface;
        wrapper->close_diffusion_triggered = false;
        const char* app_id = wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "";
        log::info("[XDGShell] Toplevel mapped — app_id='{}' surface={}",
                  app_id, static_cast<void*>(surface));
        if (wrapper->backend) {
            wrapper->backend->dismiss_splash_curtain("xdg-toplevel");
        }

        // Initialize state machine with initial mapped position and geometry
        int32_t init_w = wrapper->toplevel->base->current.geometry.width;
        int32_t init_h = wrapper->toplevel->base->current.geometry.height;
        if (init_w <= 0) init_w = 800;
        if (init_h <= 0) init_h = 600;

        bool is_launcher = (std::string(app_id) == "tinexus-launcher" ||
                            std::string(app_id) == "launcher" ||
                            std::string(app_id) == tinexus::common::dbus::service::Launcher);
        if (is_launcher) {
            if (wrapper->scene_tree && wrapper->backend && wrapper->backend->m_scene_tree_top) {
                wlr_scene_node_reparent(&wrapper->scene_tree->node, wrapper->backend->m_scene_tree_top);
                WorkspaceManager::instance().remove_window_from_workspace(
                    reinterpret_cast<uint64_t>(wrapper));
            }
            if (wrapper->backend) {
                wrapper->backend->position_launcher_toplevel(wrapper, init_w);
            }
            int cx = wrapper->scene_tree ? wrapper->scene_tree->node.x : 0;
            int cy = wrapper->scene_tree ? wrapper->scene_tree->node.y : 32;
            wrapper->state_machine.update_floating_geometry(cx, cy, init_w, init_h);
        } else {
            auto* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
            if (!out && wrapper->backend) {
                out = wrapper->backend->get_output_for_toplevel(wrapper);
            }
            if (out && wrapper->backend) {
                set_wrapper_assigned_output(wrapper, out);
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0 && wrapper->scene_tree) {
                    if (!wrapper->is_maximized && !wrapper->is_fullscreen &&
                        wrapper->state_machine.snap_mode() == SnapMode::None) {
                        bool placed_on_parent = false;
                        if (wrapper->toplevel && wrapper->toplevel->parent) {
                            for (const auto& candidate : wrapper->backend->m_toplevels) {
                                if (!candidate || candidate.get() == wrapper || !candidate->scene_tree ||
                                    !candidate->toplevel || !candidate->toplevel->base ||
                                    !candidate->toplevel->base->surface || !candidate->toplevel->base->surface->mapped) {
                                    continue;
                                }
                                if (candidate->toplevel == wrapper->toplevel->parent) {
                                    const auto& cg = candidate->state_machine.geometry().current_geom;
                                    int32_t pw = cg.width;
                                    int32_t ph = cg.height;
                                    if (pw <= 0 || ph <= 0) {
                                        const struct wlr_box& pbox = candidate->toplevel->base->geometry;
                                        if (pw <= 0) pw = pbox.width;
                                        if (ph <= 0) ph = pbox.height;
                                    }
                                    const int32_t px = candidate->scene_tree->node.x;
                                    const int32_t py = candidate->scene_tree->node.y;
                                    int32_t cx = px + (pw - init_w) / 2;
                                    int32_t cy = py + (ph - init_h) / 2;
                                    const int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                                    const int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                                    cx = std::clamp(cx, wa.x, std::max(wa.x, max_x));
                                    cy = std::clamp(cy, wa.y, std::max(wa.y, max_y));
                                    wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
                                    placed_on_parent = true;
                                    break;
                                }
                            }
                        }
                        if (!placed_on_parent) {
                            const auto [cx, cy] = wrapper->backend->compute_cascade_position(
                                out, init_w, init_h, wrapper->workspace_id, wrapper);
                            wlr_scene_node_set_position(&wrapper->scene_tree->node, cx, cy);
                        }
                    } else {
                        int32_t cur_x = wrapper->scene_tree->node.x;
                        int32_t cur_y = wrapper->scene_tree->node.y;
                        int32_t max_x = wa.x + std::max(0, wa.width - init_w);
                        int32_t max_y = wa.y + std::max(0, wa.height - init_h);
                        cur_x = std::clamp(cur_x, wa.x, std::max(wa.x, max_x));
                        cur_y = std::clamp(cur_y, wa.y, std::max(wa.y, max_y));
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, cur_x, cur_y);
                    }
                }
            }
            if (!wrapper->is_maximized && !wrapper->is_fullscreen &&
                wrapper->state_machine.snap_mode() == SnapMode::None) {
                wrapper->state_machine.update_floating_geometry(
                    wrapper->scene_tree ? wrapper->scene_tree->node.x : 0,
                    wrapper->scene_tree ? wrapper->scene_tree->node.y : 0,
                    init_w,
                    init_h
                );
            }
        }
        auto* out = static_cast<struct wlr_output*>(wrapper->state_machine.geometry().assigned_output);
        if (!out && wrapper->backend) {
            out = wrapper->backend->get_output_for_toplevel(wrapper);
        }
        if (out) {
            set_wrapper_assigned_output(wrapper, out);
            wlr_fractional_scale_v1_notify_scale(surface, out->scale);
        }

        std::string app_id_str = wrapper->toplevel->app_id ? get_canonical_app_id(wrapper->toplevel->app_id) : "";
        const bool is_transient = (wrapper->toplevel->parent != nullptr);
        const bool diffusion_eligible = !is_launcher && !is_transient &&
                                    !wrapper->is_fullscreen &&
                                    !wrapper->backend->m_is_locked &&
                                    wrapper->backend->matches_pending_launch(app_id_str);
        const uint32_t launch_target_ws = (!is_launcher && !is_transient && !wrapper->is_fullscreen && wrapper->backend)
            ? wrapper->backend->take_pending_launch_workspace(app_id_str)
            : 0;
        if (!is_launcher && wrapper->backend) {
            wrapper->backend->clear_pending_launch_for_app(app_id_str);
        }
        bool launched_in_bg_ws = false;
        const bool launched_from_overview = (launch_target_ws > 0);
        if (launch_target_ws > 0 && wrapper->backend && wrapper->scene_tree) {
            auto& ws_mgr = WorkspaceManager::instance();
            const Workspace* target_ws = ws_mgr.get_workspace(launch_target_ws);
            struct wlr_scene_tree* target_tree = ws_mgr.get_workspace_scene_tree(launch_target_ws);
            if (target_ws && target_ws->kind == WorkspaceKind::Desktop && target_tree) {
                if (wrapper->workspace_id != launch_target_ws) {
                    wrapper->workspace_id = launch_target_ws;
                    wrapper->restore_workspace_id = launch_target_ws;
                    ws_mgr.add_window_to_workspace(launch_target_ws, reinterpret_cast<uint64_t>(wrapper));
                    wrapper->backend->restore_window_node(wrapper->scene_tree, launch_target_ws);
                    wlr_scene_node_set_enabled(&target_tree->node,
                                               target_ws->is_active || ws_mgr.has_active_animation());
                    log::info("[Workspace] Routed newly mapped native toplevel '{}' directly to workspace {}",
                              app_id_str, launch_target_ws);
                }
                launched_in_bg_ws = (launch_target_ws != ws_mgr.active_workspace_id());
            }
        }
        if (!app_id_str.empty() && TinexusServer::instance()) {
            TinexusServer::instance()->notify_app_started(app_id_str);
        }

        if (wrapper->is_fullscreen) {
            if (WorkspaceManager::instance().find_fullscreen_space_for_window(reinterpret_cast<uint64_t>(wrapper)) == 0) {
                wrapper->is_fullscreen = false;
                wrapper->backend->toplevel_set_fullscreen(wrapper, true);
            } else {
                OutputGeometry out_geom = wrapper->backend->get_output_geometry(out);
                wlr_scene_node_set_position(&wrapper->scene_tree->node, out_geom.global_x, out_geom.global_y);
            }
        } else if (wrapper->toplevel && wrapper->scene_tree && !wrapper->backend->m_is_locked && !is_launcher) {
            const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
            const int32_t total_w = init_w + (wrapper->frame ? 2 : 0);
            const int32_t total_h = init_h + (wrapper->frame ? 30 : 0);
            const int32_t geom_x = (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0)
                ? wrapper->toplevel->base->current.geometry.x : 0;
            const int32_t geom_y = (!wrapper->frame && wrapper->toplevel->base->current.geometry.width > 0)
                ? wrapper->toplevel->base->current.geometry.y : 0;
            if (launched_in_bg_ws || launched_from_overview) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(init_w, init_h);
                }
                apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                wrapper->opacity = 1.0;
            } else {
            bool started_diffusion = false;
            bool deferred_max_diffusion = false;
            if (diffusion_eligible && out && wrapper->backend) {
                if (wrapper->is_maximized) {
                    const WorkArea wa = wrapper->backend->get_output_work_area(out);
                    const WorkArea client_wa = adjust_work_area_for_frame(wa, wrapper->frame != nullptr);
                    int32_t buf_w = init_w;
                    int32_t buf_h = init_h;
                    get_scene_tree_max_buffer_size(wrapper->scene_tree, buf_w, buf_h);
                    const bool size_ready = (wa.width > 0 && wa.height > 0 &&
                                             std::abs(init_w - client_wa.width) <= 2 &&
                                             std::abs(init_h - client_wa.height) <= 2 &&
                                             std::abs(buf_w - client_wa.width) <= 2 &&
                                             std::abs(buf_h - client_wa.height) <= 2);
                    if (size_ready) {
                        AnimationManager::instance().cancel_animation(anim_id);
                        if (wrapper->frame) {
                            wrapper->frame->update_geometry(init_w, init_h);
                        }
                        apply_window_visual_transform_xy(wrapper->scene_tree, wrapper->frame, 1.0, 1.0, 1.0);
                        wlr_scene_node_set_position(&wrapper->scene_tree->node, wa.x, wa.y);
                        const DiffusionRect max_rect{
                            static_cast<double>(wa.x),
                            static_cast<double>(wa.y),
                            static_cast<double>(wa.width),
                            static_cast<double>(wa.height)
                        };
                        started_diffusion = wrapper->backend->start_diffusion_open_animation(
                            anim_id, wrapper->scene_tree, out, max_rect, DiffusionPadding{}, geom_x, geom_y, false);
                    } else if (wa.width > 0 && wa.height > 0) {
                        wrapper->backend->defer_maximized_diffusion(
                            anim_id, wrapper->scene_tree, out, wa, client_wa, false);
                        deferred_max_diffusion = true;
                        started_diffusion = true;
                    }
                } else {
                    if (wrapper->frame) {
                        wrapper->frame->update_geometry(init_w, init_h);
                    }
                    const bool has_shadow = (wrapper->frame && wrapper->frame->shadow_tree &&
                                             wrapper->frame->shadow_tree->node.enabled);
                    const DiffusionPadding pad = has_shadow
                        ? DiffusionPadding{static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowTop),
                                       static_cast<double>(DecorationAssetCache::kShadowSide),
                                       static_cast<double>(DecorationAssetCache::kShadowBottom)}
                        : DiffusionPadding{};
                    const DiffusionRect win_rect{
                        static_cast<double>(wrapper->scene_tree->node.x + geom_x),
                        static_cast<double>(wrapper->scene_tree->node.y + geom_y),
                        static_cast<double>(total_w),
                        static_cast<double>(total_h)
                    };
                    started_diffusion = wrapper->backend->start_diffusion_open_animation(
                        anim_id, wrapper->scene_tree, out, win_rect, pad, geom_x, geom_y, false);
                }
            }
            (void)deferred_max_diffusion;
            if (!started_diffusion) {
                const int32_t target_x = wrapper->scene_tree->node.x;
                const int32_t target_y = wrapper->scene_tree->node.y;
                constexpr double kStartScale = 0.94;
                constexpr int32_t kOpenLiftPx = 10;
                const int32_t init_ox = static_cast<int32_t>(std::lround(total_w * (1.0 - kStartScale) * 0.5));
                const int32_t init_oy = static_cast<int32_t>(std::lround(total_h * (1.0 - kStartScale) * 0.5));

                wlr_scene_node_set_position(&wrapper->scene_tree->node, target_x + init_ox, target_y + kOpenLiftPx + init_oy);
                apply_window_visual_transform(wrapper->scene_tree, wrapper->frame, kStartScale, 0.0);
                wrapper->opacity = 0.0;

                AnimationManager::instance().start_animation({
                    .window_id = anim_id,
                    .target_handle = wrapper,
                    .type = WindowAnimationType::Open,
                    .curve = AnimationCurve::EaseDecelerate,
                    .duration_sec = 0.250,
                    .start_geom = {target_x, target_y + kOpenLiftPx, total_w, total_h},
                    .target_geom = {target_x, target_y, total_w, total_h},
                    .start_opacity = 0.0,
                    .target_opacity = 1.0,
                    .start_scale = kStartScale,
                    .target_scale = 1.0,
                    .use_spring = true,
                    .spring_stiffness = 420.0,
                    .spring_damping = 39.5,
                    .on_step = [total_w, total_h](const WindowAnimation& a) {
                        auto* w = static_cast<ToplevelWrapper*>(a.target_handle);
                        if (!w || !w->scene_tree) return;
                        const int32_t ox = static_cast<int32_t>(std::lround(total_w * (1.0 - a.current_scale) * 0.5));
                        const int32_t oy = static_cast<int32_t>(std::lround(total_h * (1.0 - a.current_scale) * 0.5));
                        wlr_scene_node_set_position(&w->scene_tree->node, a.current_geom.x + ox, a.current_geom.y + oy);
                        apply_window_visual_transform(w->scene_tree, w->frame, a.current_scale, a.current_opacity);
                        w->opacity = a.current_opacity;
                    },
                    .on_complete = [target_x, target_y](const WindowAnimation& a) {
                        auto* w = static_cast<ToplevelWrapper*>(a.target_handle);
                        if (!w || !w->scene_tree) return;
                        wlr_scene_node_set_position(&w->scene_tree->node, target_x, target_y);
                        apply_window_visual_transform(w->scene_tree, w->frame, 1.0, 1.0);
                        w->opacity = 1.0;
                    }
                });
            }
            }
        }

        if (!is_launcher && wrapper->backend && wrapper->backend->m_foreign_toplevel_mgr && !wrapper->foreign_handle) {
            wrapper->backend->setup_foreign_toplevel_for_native(wrapper);
        }

        if (wrapper->backend && wrapper->toplevel && wrapper->toplevel->parent) {
            log::info("[XDGDialog] set_parent app_id='{}' -> parent_app_id='{}' modal={}",
                      wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                      wrapper->toplevel->parent->app_id ? wrapper->toplevel->parent->app_id : "unknown",
                      is_toplevel_modal(wrapper));
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, wrapper->toplevel->parent, nullptr);
            if (!launched_in_bg_ws && !launched_from_overview && is_toplevel_mapped_live(wrapper)) {
                wrapper->backend->raise_family_above(wrapper);
            }
        }
        if (launched_in_bg_ws || launched_from_overview) {
            wrapper->backend->capture_window_thumbnail(wrapper, true);
            wrapper->backend->schedule_workspace_windows_notify();
            wrapper->backend->mark_all_outputs_overlay_dirty(true);
            wrapper->backend->schedule_all_outputs_frame();
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_state();
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        } else {
            wrapper->backend->focus_toplevel(wrapper);
            if (TinexusServer::instance()) {
                TinexusServer::instance()->notify_workspace_windows_state();
            }
        }
    }

void WlrootsBackend::handle_toplevel_unmap(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, unmap);
        if (!wrapper) return;
        const uint64_t anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (wrapper->backend) {
            wrapper->backend->try_start_close_diffusion_for_toplevel(wrapper);
            wrapper->backend->discard_pending_close_snapshot(anim_id);
            wrapper->backend->cleanup_diffusion_state(anim_id, false);
        }
        AnimationManager::instance().cancel_animation(anim_id);
    }

void WlrootsBackend::handle_toplevel_commit(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, commit);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        if (!toplevel || !toplevel->base) return;
        if (toplevel->base->initial_commit) {
            log::info("[XDGShell] Initial commit for toplevel — configuring initial geometry and states");
            TinexusDecorationManager::instance().apply_pending_decoration_mode(toplevel);
            wrapper->backend->ensure_decoration_mode(wrapper);
            struct wlr_output* out = wrapper->backend->get_output_for_toplevel(wrapper);
            if (out) {
                WorkArea wa = wrapper->backend->get_output_work_area(out);
                if (wa.width > 0 && wa.height > 0 &&
                    is_xdg_surface_initialized(toplevel->base) &&
                    xdg_shell_version(toplevel) >= 4) {
                    wlr_xdg_toplevel_set_bounds(toplevel, std::max(100, wa.width), std::max(100, wa.height));
                }
                if (toplevel->base->surface) {
                    wlr_fractional_scale_v1_notify_scale(toplevel->base->surface, out->scale);
                }
            }
            if (wrapper->is_maximized || toplevel->requested.maximized) {
                wrapper->backend->toplevel_set_maximized(wrapper, true, false);
            } else if (wrapper->is_fullscreen || toplevel->requested.fullscreen) {
                wrapper->is_fullscreen = false;
                wrapper->backend->toplevel_set_fullscreen(wrapper, true);
            } else if (is_xdg_surface_initialized(toplevel->base)) {
                wlr_xdg_surface_schedule_configure(toplevel->base);
            }
        }
        if (toplevel && toplevel->base) {
            int32_t cur_w = toplevel->base->current.geometry.width;
            int32_t cur_h = toplevel->base->current.geometry.height;
            if (cur_w > 0 && cur_h > 0) {
                if (wrapper->frame) {
                    wrapper->frame->update_geometry(cur_w, cur_h);
                }
                if (wrapper->backend && wrapper->backend->has_pending_max_diffusion(reinterpret_cast<uint64_t>(wrapper))) {
                    wrapper->backend->maybe_trigger_pending_max_diffusion(
                        reinterpret_cast<uint64_t>(wrapper), cur_w, cur_h, false);
                }
                if (cur_w != wrapper->last_notified_w || cur_h != wrapper->last_notified_h ||
                    wrapper->is_maximized != wrapper->last_notified_max) {
                    wrapper->last_notified_w = cur_w;
                    wrapper->last_notified_h = cur_h;
                    wrapper->last_notified_max = wrapper->is_maximized;
                    if (wrapper->backend) {
                        wrapper->backend->schedule_workspace_windows_notify();
                    }
                }
            }
        }
        if (wrapper->scene_tree) {
            const WindowAnimation* active_anim =
                AnimationManager::instance().get_animation(reinterpret_cast<uint64_t>(wrapper));
            if (active_anim && !active_anim->finished) {
                if (active_anim->type == WindowAnimationType::OpenDiffusion) {
                    // Keep the real window untouched while diffusion renders its snapshot.
                    // Size changes finish with the old snapshot and reveal the new real size at t=1.
                } else if (active_anim->type == WindowAnimationType::Maximize ||
                    active_anim->type == WindowAnimationType::Unmaximize ||
                    active_anim->type == WindowAnimationType::Snap) {
                    apply_geom_morph_visual(wrapper, active_anim->current_geom, active_anim->current_opacity);
                } else {
                    apply_window_visual_transform(wrapper->scene_tree, wrapper->frame,
                                                  active_anim->current_scale, active_anim->current_opacity);
                }
            } else if (wrapper->opacity < 1.0) {
                apply_window_tree_opacity(wrapper, wrapper->opacity);
            }
        }
    }

void WlrootsBackend::handle_toplevel_set_parent(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, set_parent);
        if (!wrapper || !wrapper->toplevel) return;
        struct wlr_xdg_toplevel* parent = wrapper->toplevel->parent;
        // Check for self-parenting or circular ancestry
        struct wlr_xdg_toplevel* cur = parent;
        while (cur) {
            if (cur == wrapper->toplevel) {
                log::warn("[XDGShell] Circular toplevel parentage detected! Breaking cycle.");
                wrapper->toplevel->parent = nullptr;
                break;
            }
            cur = cur->parent;
        }
        if (wrapper->backend && wrapper->toplevel && wrapper->toplevel->parent) {
            log::info("[XDGDialog] set_parent app_id='{}' -> parent_app_id='{}' modal={}",
                      wrapper->toplevel->app_id ? wrapper->toplevel->app_id : "unknown",
                      wrapper->toplevel->parent->app_id ? wrapper->toplevel->parent->app_id : "unknown",
                      is_toplevel_modal(wrapper));
            wrapper->backend->maybe_focus_pending_close_dialog(wrapper, wrapper->toplevel->parent, nullptr);
            if (is_toplevel_mapped_live(wrapper)) {
                wrapper->backend->raise_family_above(wrapper);
            }
        }
    }

void WlrootsBackend::handle_toplevel_request_maximize(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_maximize);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[XDGShell] Request maximize state={}", toplevel->requested.maximized);
        if (!toplevel->base->initialized) {
            log::info("[XDGShell] Surface not initialized yet — deferring maximize to initial commit");
            wrapper->is_maximized = toplevel->requested.maximized;
            return;
        }
        const bool is_mapped = (toplevel->base->surface && toplevel->base->surface->mapped);
        wrapper->backend->toplevel_set_maximized(wrapper, toplevel->requested.maximized, is_mapped);
    }

void WlrootsBackend::handle_toplevel_request_fullscreen(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_fullscreen);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[FullscreenDebug] handle_toplevel_request_fullscreen: toplevel={}, app_id='{}', requested={}",
                  static_cast<void*>(toplevel),
                  (toplevel && toplevel->app_id) ? toplevel->app_id : "unknown",
                  toplevel ? toplevel->requested.fullscreen : false);
        if (!toplevel->base->initialized) {
            log::info("[XDGShell] Surface not initialized yet — deferring fullscreen to initial commit");
            wrapper->is_fullscreen = toplevel->requested.fullscreen;
            return;
        }
        wrapper->backend->toplevel_set_fullscreen(wrapper, toplevel->requested.fullscreen);
    }

void WlrootsBackend::handle_toplevel_request_minimize(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, request_minimize);
        struct wlr_xdg_toplevel* toplevel = wrapper->toplevel;
        log::info("[XDGShell] Request minimize for toplevel");
        if (!toplevel->base->initialized) {
            return;
        }
        wrapper->backend->toplevel_set_minimized(wrapper, true);
        wlr_xdg_surface_schedule_configure(toplevel->base);
    }

void WlrootsBackend::handle_toplevel_destroy(struct wl_listener* listener, void* /*data*/) {
        ToplevelWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        WlrootsBackend* backend = wrapper->backend;
        struct wlr_surface* surface = (wrapper->toplevel && wrapper->toplevel->base) ? wrapper->toplevel->base->surface : nullptr;

        log::info("[XDGShell] handle_toplevel_destroy for wrapper={}", static_cast<void*>(wrapper));

        // Bug 2: Remove surface record from SurfaceManager to prevent record accumulation
        if (wrapper->surface_id != 0) {
            SurfaceManager::instance().remove_surface(wrapper->surface_id);
            wrapper->surface_id = 0;
        }

        // 0. Cancel active animations immediately to prevent any callback or dereference
        const uint64_t destroy_anim_id = reinterpret_cast<uint64_t>(wrapper);
        if (backend) {
            backend->try_start_close_diffusion_for_toplevel(wrapper);
            backend->discard_pending_close_snapshot(destroy_anim_id);
            backend->cleanup_diffusion_state(destroy_anim_id, false);
        }
        AnimationManager::instance().cancel_animation(destroy_anim_id);

        // Clean up SSD frame if present
        if (wrapper->frame && wrapper->toplevel) {
            backend->detach_ssd_frame(wrapper);
        }

        // Clean up foreign toplevel handle & SHM thumbnail slot
        if (backend) {
            backend->cleanup_foreign_toplevel_native(wrapper);
            backend->release_window_thumbnail(reinterpret_cast<uint64_t>(wrapper));
        }

        // 1. Cancel/disarm timers (F-03 safety)
        if (wrapper->fade_timer != nullptr) {
            wl_event_source_remove(wrapper->fade_timer);
            wrapper->fade_timer = nullptr;
            log::info("[XDGShell] Disarmed fade_timer during toplevel destruction");
        }

        // 2. Clear/release grabs (F-03 safety)
        if (backend->m_grabbed_toplevel == wrapper) {
            backend->m_grabbed_toplevel = nullptr;
            backend->m_cursor_mode = CursorMode::Passthrough;
            backend->m_pending_snap = SnapMode::None;
            backend->m_grab_edges = 0;
            log::info("[XDGShell] Released cursor grab during toplevel destruction");
        }

        // 3. Cancel/remove references to the real wrapper
        backend->remove_focus_mru(wrapper);
        if (backend->m_active_toplevel == wrapper) {
            backend->m_active_toplevel = nullptr;
        }
        wrapper->state_machine.mark_closing();

        const bool was_lock = (surface && surface == backend->m_lock_surface);
        if (was_lock) {
            if (backend->m_greeter_mode) {
                log::info("[XDGShell] Greeter lock screen destroyed — marking greeter UNLOCKED");
                backend->m_greeter_locked = false;
                backend->sync_locked_flag();
                backend->set_lock_surface(nullptr);
                backend->set_layer_surfaces_enabled(true);
            } else {
                log::warn("[XDGShell] Lock screen toplevel destroyed while locked — keeping session LOCKED");
                backend->set_lock_surface(nullptr);
                backend->m_lock_sm.surface_destroyed();
                backend->sync_locked_flag();
                backend->update_lock_cover_geometry();
            }
        }

        // 4. Remove compositor registries / focus references
        if (surface) {
            if (FocusManager::instance().keyboard_focus() == surface) {
                FocusManager::instance().set_keyboard_focus(nullptr);
            }
            if (FocusManager::instance().pointer_surface() == surface) {
                FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
            }
        }

        // Remove wl_listeners safely and idempotently
        if (wrapper->map.link.next != nullptr) { wl_list_remove(&wrapper->map.link); wrapper->map.link.next = nullptr; }
        if (wrapper->unmap.link.next != nullptr) { wl_list_remove(&wrapper->unmap.link); wrapper->unmap.link.next = nullptr; }
        if (wrapper->commit.link.next != nullptr) { wl_list_remove(&wrapper->commit.link); wrapper->commit.link.next = nullptr; }
        if (wrapper->set_app_id.link.next != nullptr) { wl_list_remove(&wrapper->set_app_id.link); wrapper->set_app_id.link.next = nullptr; }
        if (wrapper->set_title.link.next != nullptr) { wl_list_remove(&wrapper->set_title.link); wrapper->set_title.link.next = nullptr; }
        if (wrapper->set_parent.link.next != nullptr) { wl_list_remove(&wrapper->set_parent.link); wrapper->set_parent.link.next = nullptr; }
        detach_xdg_dialog(wrapper);
        // Clear parent pointer on any surviving child so no dangling reference remains.
        if (wrapper->toplevel) {
            for (const auto& other : backend->m_toplevels) {
                if (other && other.get() != wrapper && other->toplevel &&
                    other->toplevel->parent == wrapper->toplevel) {
                    other->toplevel->parent = nullptr;
                }
            }
        }
        if (wrapper->destroy.link.next != nullptr) { wl_list_remove(&wrapper->destroy.link); wrapper->destroy.link.next = nullptr; }
        if (wrapper->request_maximize.link.next != nullptr) { wl_list_remove(&wrapper->request_maximize.link); wrapper->request_maximize.link.next = nullptr; }
        if (wrapper->request_fullscreen.link.next != nullptr) { wl_list_remove(&wrapper->request_fullscreen.link); wrapper->request_fullscreen.link.next = nullptr; }
        if (wrapper->request_minimize.link.next != nullptr) { wl_list_remove(&wrapper->request_minimize.link); wrapper->request_minimize.link.next = nullptr; }
        if (wrapper->request_move.link.next != nullptr) { wl_list_remove(&wrapper->request_move.link); wrapper->request_move.link.next = nullptr; }
        if (wrapper->request_resize.link.next != nullptr) { wl_list_remove(&wrapper->request_resize.link); wrapper->request_resize.link.next = nullptr; }
        if (wrapper->assigned_output_destroy.link.next != nullptr) { wl_list_remove(&wrapper->assigned_output_destroy.link); wrapper->assigned_output_destroy.link.next = nullptr; }
        wrapper->tracked_assigned_output = nullptr;

        // 5. Demote any Dedicated Fullscreen Space and remove from list
        const uint64_t win_id = reinterpret_cast<uint64_t>(wrapper);
        if (WorkspaceManager::instance().find_fullscreen_space_for_window(win_id) != 0) {
            WorkspaceManager::instance().demote_fullscreen_space(win_id, false);
        }
        WorkspaceManager::instance().remove_window_from_workspace(win_id);
        std::string dead_app_id = (wrapper->toplevel && wrapper->toplevel->app_id) ?
                                  get_canonical_app_id(wrapper->toplevel->app_id) : "";
        for (auto it = backend->m_toplevels.begin(); it != backend->m_toplevels.end(); ++it) {
            if (it->get() == wrapper) {
                backend->m_toplevels.erase(it);
                break;
            }
        }

        if (!dead_app_id.empty()) {
            bool has_remaining = false;
            for (const auto& other : backend->m_toplevels) {
                if (other->toplevel && other->toplevel->app_id) {
                    if (get_canonical_app_id(other->toplevel->app_id) == dead_app_id) {
                        has_remaining = true;
                        break;
                    }
                }
            }
            if (!has_remaining && TinexusServer::instance()) {
                TinexusServer::instance()->notify_app_closed(dead_app_id);
            }
        }

        // 6. Restore focus immediately without focus gap across Wayland and XWayland clients
        backend->restore_top_window_focus();
        if (TinexusServer::instance()) {
            TinexusServer::instance()->notify_workspace_state();
        }
    }

void WlrootsBackend::handle_new_input(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_input_listener);
        auto* device = static_cast<struct wlr_input_device*>(data);

        log::info("[Input] New input device detected: '{}' (type={})", device->name, static_cast<int>(device->type));

        switch (device->type) {
            case WLR_INPUT_DEVICE_KEYBOARD:
                log::info("[Input] Detected Keyboard: {}", device->name);
                self->setup_keyboard(device);
                break;
            case WLR_INPUT_DEVICE_POINTER:
                log::info("[Input] Detected Pointer: {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TABLET:
                log::info("[Input] Detected Tablet (Pointer): {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TOUCH:
                log::info("[Input] Detected Touchscreen: {}", device->name);
                self->setup_pointer(device);
                break;
            case WLR_INPUT_DEVICE_TABLET_PAD:
                log::info("[Input] Detected Tablet Pad: {}", device->name);
                break;
            case WLR_INPUT_DEVICE_SWITCH:
                log::info("[Input] Detected Switch: {}", device->name);
                self->setup_switch(device);
                break;
            default:
                log::info("[Input] Detected Unknown Device: {}", device->name);
                wlr_cursor_attach_input_device(self->m_cursor, device);
                break;
        }

        uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
        if (!self->m_keyboards.empty()) {
            caps |= WL_SEAT_CAPABILITY_KEYBOARD;
        }
        wlr_seat_set_capabilities(self->m_seat, caps);
    }

void WlrootsBackend::init_lock_key_startup_state() noexcept {
        if (m_num_lock_startup_initialized) return;
        m_num_lock_startup_initialized = true;
        m_num_lock_policy = tinexus::common::lockkeys::load_num_lock_policy_from_settings();

        // Check saved per-user state first, then read-only kernel sysfs LED for greeter -> session continuity.
        std::optional<bool> last_state = tinexus::common::lockkeys::load_last_num_lock_state();
        if (!last_state.has_value() && !m_greeter_mode) {
            last_state = tinexus::common::lockkeys::read_sysfs_num_lock_led();
        } else if (m_num_lock_policy == tinexus::common::lockkeys::NumLockStartupPolicy::Last && !m_greeter_mode) {
            if (auto sysfs_led = tinexus::common::lockkeys::read_sysfs_num_lock_led(); sysfs_led.has_value()) {
                last_state = sysfs_led;
            }
        }
        m_num_locked = tinexus::common::lockkeys::resolve_startup_num_lock(
            m_num_lock_policy, last_state.has_value(), last_state.value_or(true));
        log::info("[Input] Lock-key startup: policy={} has_last={} resolved_num_lock={}",
                  tinexus::common::lockkeys::num_lock_startup_policy_to_string(m_num_lock_policy),
                  last_state.has_value(), m_num_locked);
    }

std::pair<bool, bool> WlrootsBackend::probe_device_numpad(struct wlr_input_device* device) noexcept {
        // Returns {known, has_numpad}. If libinput query is unavailable, return {false, true}
        // so the "Num Lock is off" warning is shown conservatively rather than wrongly suppressed.
        if (!device || !wlr_input_device_is_libinput(device)) {
            return {false, true};
        }
        struct libinput_device* ldev = wlr_libinput_get_device_handle(device);
        if (!ldev || !libinput_device_has_capability(ldev, LIBINPUT_DEVICE_CAP_KEYBOARD)) {
            return {false, true};
        }
        static constexpr uint32_t kNumpadKeys[] = {
            KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5,
            KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9, KEY_KP0
        };
        for (uint32_t code : kNumpadKeys) {
            if (libinput_device_keyboard_has_key(ldev, code)) {
                return {true, true};
            }
        }
        return {true, false};
    }

void WlrootsBackend::recompute_has_numpad() noexcept {
        if (m_keyboards.empty()) {
            m_has_numpad = true;
            return;
        }
        bool any_unsure = false;
        bool any_numpad = false;
        for (const auto& kw : m_keyboards) {
            if (!kw) continue;
            if (!kw->numpad_known) any_unsure = true;
            if (kw->has_numpad) any_numpad = true;
        }
        m_has_numpad = (any_unsure || any_numpad);
    }

void WlrootsBackend::read_keyboard_lock_mods(struct wlr_keyboard* kb,
                                 bool& out_caps, bool& out_num, bool& out_scroll) const noexcept {
        out_caps = m_caps_locked;
        out_num = m_num_locked;
        out_scroll = m_scroll_locked;
        if (!kb) return;
        if (kb->xkb_state && kb->keymap) {
            const xkb_mod_index_t caps_idx = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CAPS);
            const xkb_mod_index_t num_idx  = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_NUM);
            if (caps_idx != XKB_MOD_INVALID) {
                out_caps = xkb_state_mod_index_is_active(kb->xkb_state, caps_idx, XKB_STATE_MODS_LOCKED) > 0;
            }
            if (num_idx != XKB_MOD_INVALID) {
                out_num = xkb_state_mod_index_is_active(kb->xkb_state, num_idx, XKB_STATE_MODS_LOCKED) > 0;
            }
        } else {
            out_caps = (kb->modifiers.locked & WLR_MODIFIER_CAPS) != 0;
            out_num  = (kb->modifiers.locked & WLR_MODIFIER_MOD2) != 0;
        }
    }

void WlrootsBackend::apply_lock_state_to_keyboard(struct wlr_keyboard* kb, bool notify_seat) noexcept {
        if (!kb) return;
        m_syncing_lock_mods = true;
        uint32_t locked = kb->modifiers.locked;
        uint32_t leds = 0;

        if (kb->keymap && kb->xkb_state) {
            const xkb_mod_index_t caps_idx = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_CAPS);
            const xkb_mod_index_t num_idx  = xkb_keymap_mod_get_index(kb->keymap, XKB_MOD_NAME_NUM);
            if (caps_idx != XKB_MOD_INVALID && caps_idx < 32) {
                const uint32_t mask = (1u << caps_idx);
                if (m_caps_locked) locked |= mask; else locked &= ~mask;
            }
            if (num_idx != XKB_MOD_INVALID && num_idx < 32) {
                const uint32_t mask = (1u << num_idx);
                if (m_num_locked) locked |= mask; else locked &= ~mask;
            }
            xkb_state_update_mask(kb->xkb_state,
                                  kb->modifiers.depressed,
                                  kb->modifiers.latched,
                                  locked,
                                  0, 0,
                                  kb->modifiers.group);
            kb->modifiers.locked = locked;

            const xkb_led_index_t caps_led = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_CAPS);
            const xkb_led_index_t num_led  = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_NUM);
            const xkb_led_index_t scr_led  = xkb_keymap_led_get_index(kb->keymap, XKB_LED_NAME_SCROLL);
            if (caps_led != XKB_LED_INVALID && m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (num_led  != XKB_LED_INVALID && m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (scr_led  != XKB_LED_INVALID && m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
        } else {
            if (m_caps_locked) locked |= WLR_MODIFIER_CAPS; else locked &= ~WLR_MODIFIER_CAPS;
            if (m_num_locked)  locked |= WLR_MODIFIER_MOD2; else locked &= ~WLR_MODIFIER_MOD2;
            kb->modifiers.locked = locked;
            if (m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
        }

        wlr_keyboard_led_update(kb, leds);
        if (notify_seat && m_seat) {
            wlr_seat_set_keyboard(m_seat, kb);
            wlr_seat_keyboard_notify_modifiers(m_seat, &kb->modifiers);
        }
        m_syncing_lock_mods = false;
    }

void WlrootsBackend::sync_all_keyboards_lock_state(struct wlr_keyboard* exclude_kb) noexcept {
        if (m_syncing_lock_mods) return;
        for (const auto& kw : m_keyboards) {
            if (!kw || !kw->keyboard || kw->keyboard == exclude_kb) continue;
            apply_lock_state_to_keyboard(kw->keyboard, false);
        }
        if (m_baseline_keyboard && m_baseline_keyboard != exclude_kb) {
            apply_lock_state_to_keyboard(m_baseline_keyboard, false);
        }
    }

void WlrootsBackend::broadcast_lock_key_state() noexcept {
        const std::string runtime_dir = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!runtime_dir.empty()) {
            // RuntimePaths::get_runtime_dir() already includes the "/tinexus" subdirectory.
            const std::filesystem::path json_path =
                std::filesystem::path(runtime_dir) / "lock-keys.json";
            tinexus::common::lockkeys::write_runtime_lock_keys_json_atomic(
                json_path, m_caps_locked, m_num_locked, m_has_numpad);
        }
        const std::string line = tinexus::common::lockkeys::format_lock_ctl_keys_line(
            m_caps_locked, m_num_locked, m_has_numpad);
        for (const auto& conn : m_lock_ctl_clients) {
            if (conn && conn->subscribed_keys && conn->fd >= 0) {
                send_lock_ctl_reply(conn->fd, line);
            }
        }
    }

void WlrootsBackend::setup_keyboard(struct wlr_input_device* device) {
        if (!device) return;
        auto* keyboard = wlr_keyboard_from_input_device(device);
        if (!keyboard) return;
        init_lock_key_startup_state();

        auto wrapper = std::make_unique<KeyboardWrapper>();
        wrapper->keyboard = keyboard;
        wrapper->backend = this;
        const auto [np_known, np_has] = probe_device_numpad(device);
        wrapper->numpad_known = np_known;
        wrapper->has_numpad = np_has;

        struct xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        if (context) {
            struct xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
            if (keymap) {
                wlr_keyboard_set_keymap(keyboard, keymap);
                xkb_keymap_unref(keymap);
            } else {
                log::warn("[Input] Failed to compile XKB keymap for keyboard '{}'",
                          device->name ? device->name : "unknown");
            }
            xkb_context_unref(context);
        } else {
            log::warn("[Input] Failed to create XKB context for keyboard '{}'",
                      device->name ? device->name : "unknown");
        }
        wlr_keyboard_set_repeat_info(keyboard, 25, 600);

        wrapper->modifiers.notify = handle_keyboard_modifiers;
        wl_signal_add(&keyboard->events.modifiers, &wrapper->modifiers);

        wrapper->key.notify = handle_keyboard_key;
        wl_signal_add(&keyboard->events.key, &wrapper->key);

        wrapper->destroy.notify = handle_keyboard_destroy;
        wl_signal_add(&device->events.destroy, &wrapper->destroy);

        wlr_seat_set_keyboard(m_seat, keyboard);
        m_keyboards.push_back(std::move(wrapper));
        recompute_has_numpad();

        // Apply canonical lock state & LEDs without losing state on hotplug / reconnect.
        apply_lock_state_to_keyboard(keyboard, true);
        broadcast_lock_key_state();

        // Immediately re-assert keyboard focus to the active surface (e.g. lockscreen or active window)
        FocusManager::instance().reassert_keyboard_focus();
    }

void WlrootsBackend::handle_keyboard_modifiers(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, modifiers);
        if (!wrapper || !wrapper->backend) return;
        WlrootsBackend* self = wrapper->backend;
        if (!self->m_syncing_lock_mods) {
            bool caps = self->m_caps_locked;
            bool num = self->m_num_locked;
            bool scroll = self->m_scroll_locked;
            self->read_keyboard_lock_mods(wrapper->keyboard, caps, num, scroll);
            const bool caps_changed = (caps != self->m_caps_locked);
            const bool num_changed  = (num  != self->m_num_locked);
            self->m_caps_locked = caps;
            self->m_num_locked  = num;
            self->m_scroll_locked = scroll;

            // Update LEDs on the active keyboard too so hardware LEDs always match XKB state.
            uint32_t leds = 0;
            if (self->m_caps_locked)   leds |= WLR_LED_CAPS_LOCK;
            if (self->m_num_locked)    leds |= WLR_LED_NUM_LOCK;
            if (self->m_scroll_locked) leds |= WLR_LED_SCROLL_LOCK;
            wlr_keyboard_led_update(wrapper->keyboard, leds);

            if (caps_changed || num_changed) {
                if (num_changed) {
                    tinexus::common::lockkeys::save_last_num_lock_state_atomic(self->m_num_locked);
                }
                self->sync_all_keyboards_lock_state(wrapper->keyboard);
                self->broadcast_lock_key_state();
            }
        }
        SeatManager::instance().notify_keyboard_modifiers(wrapper->keyboard);
    }

void WlrootsBackend::handle_keyboard_key(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, key);
        auto* event = static_cast<struct wlr_keyboard_key_event*>(data);
        if (wrapper && wrapper->backend) {
            wrapper->backend->note_user_activity();
        }

        // XKB keycode = evdev keycode + 8
        uint32_t keycode = event->keycode + 8;
        bool is_pressed = (event->state == WL_KEYBOARD_KEY_STATE_PRESSED);

        // Resolve XKB keysym for diagnostics and shortcut detection
        xkb_keysym_t primary_sym = XKB_KEY_NoSymbol;
        if (wrapper->keyboard->xkb_state) {
            const xkb_keysym_t* syms;
            int nsyms = xkb_state_key_get_syms(
                wrapper->keyboard->xkb_state, keycode, &syms);
            if (nsyms > 0) {
                primary_sym = syms[0];
                log::debug("[Keyboard] Key sym={} state={}",
                           primary_sym, static_cast<uint32_t>(event->state));
            }
        } else {
            log::warn("[Keyboard] xkb_state is NULL! Cannot resolve keycode {}", keycode);
        }

        // VT switching (Ctrl+Alt+F1..F12): must work regardless of lock state
        if (is_pressed &&
            primary_sym >= XKB_KEY_XF86Switch_VT_1 &&
            primary_sym <= XKB_KEY_XF86Switch_VT_12) {
            unsigned int vt = static_cast<unsigned int>(primary_sym - XKB_KEY_XF86Switch_VT_1 + 1);
            if (wrapper->backend && wrapper->backend->m_wlr_session) {
                log::info("[Keyboard] Switching to VT {}", vt);
                wlr_session_change_vt(wrapper->backend->m_wlr_session, vt);
            }
            return;
        }

        // Commit Alt+Tab MRU choice once Alt modifier key is released
        const bool is_alt_release = !is_pressed && (
            event->keycode == 56 || event->keycode == 100 ||
            primary_sym == XKB_KEY_Alt_L || primary_sym == XKB_KEY_Alt_R ||
            primary_sym == XKB_KEY_Meta_L || primary_sym == XKB_KEY_Meta_R);
        if (is_alt_release && !wrapper->backend->m_alttab_snapshot.empty()) {
            const uint8_t commit_idx = static_cast<uint8_t>(std::min<size_t>(
                wrapper->backend->m_alttab_index,
                std::min<size_t>(wrapper->backend->m_alttab_snapshot.size(),
                                 tinexus::ipcd::protocol::kMaxAltTabEntries) - 1));
            wrapper->backend->select_alttab_index(commit_idx, true);
        }

        // Interactive Alt+Tab HUD navigation with Left/Right/Up/Down arrows, Enter, and Escape
        if (!wrapper->backend->m_is_locked && !wrapper->backend->m_greeter_mode &&
            !wrapper->backend->m_alttab_snapshot.empty() && is_pressed) {
            if (primary_sym == XKB_KEY_Right || primary_sym == XKB_KEY_Down ||
                event->keycode == 106 /* KEY_RIGHT */ || event->keycode == 108 /* KEY_DOWN */) {
                wrapper->backend->cycle_focus(false);
                return;
            }
            if (primary_sym == XKB_KEY_Left || primary_sym == XKB_KEY_Up ||
                event->keycode == 105 /* KEY_LEFT */ || event->keycode == 103 /* KEY_UP */) {
                wrapper->backend->cycle_focus(true);
                return;
            }
            if (primary_sym == XKB_KEY_Return || primary_sym == XKB_KEY_KP_Enter ||
                event->keycode == 28 /* KEY_ENTER */) {
                const uint8_t commit_idx = static_cast<uint8_t>(std::min<size_t>(
                    wrapper->backend->m_alttab_index,
                    std::min<size_t>(wrapper->backend->m_alttab_snapshot.size(),
                                     tinexus::ipcd::protocol::kMaxAltTabEntries) - 1));
                wrapper->backend->select_alttab_index(commit_idx, true);
                return;
            }
            if (primary_sym == XKB_KEY_Escape || event->keycode == 1 /* KEY_ESC */) {
                wrapper->backend->cancel_pending_close();
                wrapper->backend->m_thumb_slow_mode = false;
                wrapper->backend->m_alttab_snapshot.clear();
                wrapper->backend->m_alttab_index = 0;
                wrapper->backend->m_alttab_total_eligible = 0;
                wrapper->backend->broadcast_alttab_state(false);
                return;
            }
        }

        // ── Global shortcut interception (Alt+Space → launcher, single Super tap → AppGridOverview) ──
        // SECURITY: when locked, ALL shortcuts are suppressed — keys go to lock client only.
        // In greeter mode (SDDM xdg-shell login), block all desktop/session shortcuts while
        // preserving hardware volume/brightness keys and typing into the greeter password box.
        if (!wrapper->backend->m_is_locked) {
            uint32_t wlr_mods = wlr_keyboard_get_modifiers(wrapper->keyboard);
            const uint32_t non_super_mods =
                wlr_mods & (WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
            const bool is_super_key =
                (primary_sym == XKB_KEY_Super_L || primary_sym == XKB_KEY_Super_R ||
                 primary_sym == XKB_KEY_Meta_L  || primary_sym == XKB_KEY_Meta_R  ||
                 event->keycode == 125 /* KEY_LEFTMETA */ || event->keycode == 126 /* KEY_RIGHTMETA */);

            if (wrapper->backend->m_greeter_mode) {
                wrapper->backend->m_super_tap_candidate = false;
            } else if (is_pressed) {
                if (is_super_key) {
                    if (non_super_mods == 0) {
                        wrapper->backend->m_super_tap_candidate = true;
                    }
                } else {
                    // Any non-Super key press cancels single-Super tap (e.g. Super+V, Super+1, Super+Tab)
                    wrapper->backend->m_super_tap_candidate = false;
                }
            } else if (is_super_key) {
                const bool fire_app_grid = wrapper->backend->m_super_tap_candidate;
                wrapper->backend->m_super_tap_candidate = false;
                if (fire_app_grid && !ShortcutEngine::instance().is_inhibited() && TinexusServer::instance()) {
                    log::info("[Keyboard] Single Super key tap — toggling AppGridOverview");
                    TinexusServer::instance()->notify_app_grid_requested();
                }
            }

            if (ShortcutEngine::instance().process_key_event(
                    wlr_mods, event->keycode, is_pressed, primary_sym, wrapper->backend->m_greeter_mode)) {
                wrapper->backend->m_super_tap_candidate = false;
                log::info("[Keyboard] Global shortcut intercepted — swallowing key event.");
                return;
            }
        } else {
            wrapper->backend->m_super_tap_candidate = false;
            // Lock mode safety: ensure focus is strictly on lock surface, or cleared if none
            if (wrapper->backend->m_lock_surface == nullptr) {
                if (FocusManager::instance().keyboard_focus() != nullptr) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                }
                return;
            }
            if (FocusManager::instance().keyboard_focus() != wrapper->backend->m_lock_surface) {
                log::warn("[Keyboard] Session locked but keyboard focus lost! Re-asserting lock surface focus.");
                FocusManager::instance().set_keyboard_focus(wrapper->backend->m_lock_surface);
            }
        }

        // Forward normal key to focused client via seat
        SeatManager::instance().notify_keyboard_key(
            wrapper->keyboard,
            event->time_msec,
            event->keycode,
            static_cast<uint32_t>(event->state));
    }

void WlrootsBackend::setup_pointer(struct wlr_input_device* device) {
        auto wrapper = std::make_unique<PointerWrapper>();
        wrapper->device = device;
        wrapper->backend = this;

        wrapper->destroy.notify = handle_pointer_destroy;
        wl_signal_add(&device->events.destroy, &wrapper->destroy);

        wlr_cursor_attach_input_device(m_cursor, device);
        configure_pointer_device(device);
        m_pointers.push_back(std::move(wrapper));
    }

void WlrootsBackend::handle_pointer_destroy(struct wl_listener* listener, void* data) {
        PointerWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        if (!wrapper) return;
        WlrootsBackend* self = wrapper->backend;

        const char* dev_name = (wrapper->device && wrapper->device->name) ? wrapper->device->name : "unknown";
        log::info("[Input] Pointer device destroyed: '{}'", dev_name);
        if (self && self->m_cursor && wrapper->device) {
            wlr_cursor_detach_input_device(self->m_cursor, wrapper->device);
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (self) {
            for (auto it = self->m_pointers.begin(); it != self->m_pointers.end(); ++it) {
                if (it->get() == wrapper) {
                    self->m_pointers.erase(it);
                    break;
                }
            }
        }
    }

void WlrootsBackend::handle_keyboard_destroy(struct wl_listener* listener, void* data) {
        KeyboardWrapper* wrapper = wl_container_of(listener, wrapper, destroy);
        if (!wrapper) return;
        WlrootsBackend* self = wrapper->backend;

        if (wrapper->modifiers.link.next) {
            wl_list_remove(&wrapper->modifiers.link);
            wrapper->modifiers.link.next = nullptr;
        }
        if (wrapper->key.link.next) {
            wl_list_remove(&wrapper->key.link);
            wrapper->key.link.next = nullptr;
        }
        if (wrapper->destroy.link.next) {
            wl_list_remove(&wrapper->destroy.link);
            wrapper->destroy.link.next = nullptr;
        }

        if (self) {
            for (auto it = self->m_keyboards.begin(); it != self->m_keyboards.end(); ++it) {
                if (it->get() == wrapper) {
                    self->m_keyboards.erase(it);
                    break;
                }
            }
            self->recompute_has_numpad();
            if (self->m_seat) {
                if (!self->m_keyboards.empty() && self->m_keyboards.back() && self->m_keyboards.back()->keyboard) {
                    self->apply_lock_state_to_keyboard(self->m_keyboards.back()->keyboard, true);
                } else if (self->m_baseline_keyboard) {
                    self->apply_lock_state_to_keyboard(self->m_baseline_keyboard, true);
                }
            }
            self->broadcast_lock_key_state();
        }
    }

void WlrootsBackend::handle_cursor_motion(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_motion_listener);
        auto* event = static_cast<struct wlr_pointer_motion_event*>(data);
        self->note_user_activity();
        wlr_cursor_move(self->m_cursor, &event->pointer->base, event->delta_x, event->delta_y);
        self->update_cursor_shake_detector(self->m_cursor->x, self->m_cursor->y);
        self->process_cursor_motion(event->time_msec);
    }

void WlrootsBackend::handle_cursor_motion_absolute(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_motion_absolute_listener);
        auto* event = static_cast<struct wlr_pointer_motion_absolute_event*>(data);
        self->note_user_activity();
        wlr_cursor_warp_absolute(self->m_cursor, &event->pointer->base, event->x, event->y);
        self->update_cursor_shake_detector(self->m_cursor->x, self->m_cursor->y);
        self->process_cursor_motion(event->time_msec);
    }

void WlrootsBackend::resolve_move_drag(int raw_x, int raw_y, struct wlr_output* out,
                           int& out_x, int& out_y, SnapMode& out_snap) const {
        out_x = raw_x;
        out_y = raw_y;
        out_snap = SnapMode::None;
        if (!out) {
            return;
        }

        const OutputGeometry out_geom = get_output_geometry(out);
        const WorkArea wa = out_geom.work_area();
        const bool has_output_above =
            m_output_layout &&
            (wlr_output_layout_output_at(m_output_layout, m_cursor->x,
                                         static_cast<double>(out_geom.global_y) - 1.0) != nullptr);

        if (!has_output_above && wa.height > 0) {
            out_y = std::max(raw_y, wa.y);
            const bool moving_up = (m_cursor->y < m_grab_y - 2.0);
            const bool touched_top_bar = (raw_y <= wa.y) && moving_up;
            const bool cursor_at_very_top = (m_cursor->y <= static_cast<double>(wa.y) + 4.0);
            if (touched_top_bar || cursor_at_very_top) {
                const int corner_thresh = 64;
                if (m_cursor->x <= out_geom.global_x + corner_thresh) {
                    out_snap = SnapMode::TopLeft;
                    return;
                }
                if (m_cursor->x >= out_geom.global_x + out_geom.logical_width - corner_thresh) {
                    out_snap = SnapMode::TopRight;
                    return;
                }
                out_snap = SnapMode::Top;
                return;
            }
        }

        out_snap = detect_snap_zone(m_cursor->x, m_cursor->y, out);
    }

void WlrootsBackend::process_cursor_motion(uint32_t time) {
        FocusManager::instance().set_skip_overlay_tree(nullptr);

        if (m_cursor_mode == CursorMode::Move && m_grabbed_toplevel != nullptr) {
            // Drag > 8px triggers un-snap / un-maximize
            double drag_dist = std::hypot(m_cursor->x - m_grab_x, m_cursor->y - m_grab_y);
            if (drag_dist > 8.0) {
                if (m_grabbed_toplevel->state_machine.state() == WindowState::Maximized) {
                    toplevel_set_maximized(m_grabbed_toplevel, false, false);
                    const auto& norm = m_grabbed_toplevel->state_machine.geometry().normal_geom;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (norm.width / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                } else if (m_grabbed_toplevel->state_machine.snap_mode() != SnapMode::None) {
                    toplevel_restore_snap(m_grabbed_toplevel, false);
                    const auto& norm = m_grabbed_toplevel->state_machine.geometry().normal_geom;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (norm.width / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                }
            }

            const int raw_x = m_grab_geo_x + static_cast<int>(m_cursor->x - m_grab_x);
            const int raw_y = m_grab_geo_y + static_cast<int>(m_cursor->y - m_grab_y);
            struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
            if (!out) out = get_output_for_toplevel(m_grabbed_toplevel);

            int new_x = raw_x;
            int new_y = raw_y;
            resolve_move_drag(raw_x, raw_y, out, new_x, new_y, m_pending_snap);

            wlr_scene_node_set_position(&m_grabbed_toplevel->scene_tree->node, new_x, new_y);
            if (m_grabbed_toplevel->state_machine.state() == WindowState::Normal &&
                m_grabbed_toplevel->state_machine.snap_mode() == SnapMode::None) {
                m_grabbed_toplevel->state_machine.update_floating_geometry(
                    new_x,
                    new_y,
                    m_grabbed_toplevel->state_machine.geometry().current_geom.width,
                    m_grabbed_toplevel->state_machine.geometry().current_geom.height
                );
            }

            update_snap_preview(m_pending_snap, out);
            return;
        } else if (m_cursor_mode == CursorMode::Move && m_grab_xwayland != nullptr) {
            double drag_dist = std::hypot(m_cursor->x - m_grab_x, m_cursor->y - m_grab_y);
            if (drag_dist > 8.0) {
                if (m_grab_xwayland->is_maximized) {
                    xwayland_set_maximized(m_grab_xwayland, false, false);
                    int32_t rw = m_grab_xwayland->saved_width > 0 ? m_grab_xwayland->saved_width : 800;
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (rw / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                } else if (m_grab_xwayland->state_machine.snap_mode() != SnapMode::None) {
                    AnimationManager::instance().cancel_animation(reinterpret_cast<uint64_t>(m_grab_xwayland));
                    m_grab_xwayland->state_machine.request_restore();
                    m_grab_xwayland->is_maximized = false;
                    if (m_grab_xwayland->foreign_handle) {
                        wlr_foreign_toplevel_handle_v1_set_maximized(m_grab_xwayland->foreign_handle, false);
                    }
                    wlr_xwayland_surface_set_maximized(m_grab_xwayland->xsurface, false, false);
                    const auto& norm = m_grab_xwayland->state_machine.geometry().normal_geom;
                    int32_t rw = norm.width > 0 ? norm.width : (m_grab_xwayland->saved_width > 0 ? m_grab_xwayland->saved_width : 800);
                    int32_t rh = norm.height > 0 ? norm.height : (m_grab_xwayland->saved_height > 0 ? m_grab_xwayland->saved_height : 600);
                    m_grab_geo_x = static_cast<int>(m_cursor->x - (rw / 2.0));
                    m_grab_geo_y = static_cast<int>(m_cursor->y - 15);
                    m_grab_x = m_cursor->x;
                    m_grab_y = m_cursor->y;
                    wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, m_grab_geo_x, m_grab_geo_y, rw, rh);
                    if (m_grab_xwayland->frame) {
                        m_grab_xwayland->frame->set_maximized(false);
                        m_grab_xwayland->frame->set_tiled(false);
                        m_grab_xwayland->frame->update_geometry(rw, rh);
                    }
                    if (m_grab_xwayland->scene_tree) {
                        apply_window_visual_transform_xy(m_grab_xwayland->scene_tree, m_grab_xwayland->frame, 1.0, 1.0, 1.0);
                    }
                }
            }

            const int raw_x = m_grab_geo_x + static_cast<int>(m_cursor->x - m_grab_x);
            const int raw_y = m_grab_geo_y + static_cast<int>(m_cursor->y - m_grab_y);
            struct wlr_output* out = wlr_output_layout_output_at(m_output_layout, m_cursor->x, m_cursor->y);
            if (!out) out = get_output_for_xwayland(m_grab_xwayland);

            int new_x = raw_x;
            int new_y = raw_y;
            resolve_move_drag(raw_x, raw_y, out, new_x, new_y, m_pending_snap);

            if (m_grab_xwayland->scene_tree) {
                wlr_scene_node_set_position(&m_grab_xwayland->scene_tree->node, new_x, new_y);
            }
            if (m_grab_xwayland->xsurface) {
                wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, new_x, new_y,
                                               m_grab_xwayland->xsurface->width,
                                               m_grab_xwayland->xsurface->height);
            }
            if (m_grab_xwayland->state_machine.state() == WindowState::Normal &&
                m_grab_xwayland->state_machine.snap_mode() == SnapMode::None) {
                m_grab_xwayland->state_machine.update_floating_geometry(
                    new_x,
                    new_y,
                    m_grab_xwayland->xsurface->width > 0 ? m_grab_xwayland->xsurface->width : 800,
                    m_grab_xwayland->xsurface->height > 0 ? m_grab_xwayland->xsurface->height : 600
                );
            }

            update_snap_preview(m_pending_snap, out);
            return;
        } else if (m_cursor_mode == CursorMode::Resize && m_grab_xwayland != nullptr) {
            double dx = m_cursor->x - m_grab_x;
            double dy = m_cursor->y - m_grab_y;
            int32_t init_x = m_grab_geo_x;
            int32_t init_y = m_grab_geo_y;
            int32_t init_w = m_grab_geobox.width;
            int32_t init_h = m_grab_geobox.height;
            int32_t new_x = init_x;
            int32_t new_y = init_y;
            int32_t new_w = init_w;
            int32_t new_h = init_h;

            if (m_grab_edges & WLR_EDGE_RIGHT) {
                new_w = std::clamp(init_w + static_cast<int32_t>(dx), 100, 32767);
            } else if (m_grab_edges & WLR_EDGE_LEFT) {
                new_w = std::clamp(init_w - static_cast<int32_t>(dx), 100, 32767);
                new_x = init_x + (init_w - new_w);
            }
            if (m_grab_edges & WLR_EDGE_BOTTOM) {
                new_h = std::clamp(init_h + static_cast<int32_t>(dy), 100, 32767);
            } else if (m_grab_edges & WLR_EDGE_TOP) {
                new_h = std::clamp(init_h - static_cast<int32_t>(dy), 100, 32767);
                new_y = init_y + (init_h - new_h);
            }
            if (m_grab_xwayland->scene_tree) {
                wlr_scene_node_set_position(&m_grab_xwayland->scene_tree->node, new_x, new_y);
            }
            if (m_grab_xwayland->xsurface) {
                wlr_xwayland_surface_configure(m_grab_xwayland->xsurface, new_x, new_y, new_w, new_h);
            }
            if (m_grab_xwayland->frame) {
                m_grab_xwayland->frame->update_geometry(new_w, new_h);
            }
            return;
        } else if (m_cursor_mode == CursorMode::Resize && m_grabbed_toplevel != nullptr) {
            double dx = m_cursor->x - m_grab_x;
            double dy = m_cursor->y - m_grab_y;

            int32_t init_x = m_grab_geo_x;
            int32_t init_y = m_grab_geo_y;
            int32_t init_w = m_grab_geobox.width;
            int32_t init_h = m_grab_geobox.height;

            int32_t new_x = init_x;
            int32_t new_y = init_y;
            int32_t new_w = init_w;
            int32_t new_h = init_h;

            int32_t min_w = std::max(100, m_grabbed_toplevel->toplevel->current.min_width);
            int32_t min_h = std::max(100, m_grabbed_toplevel->toplevel->current.min_height);
            int32_t max_w = m_grabbed_toplevel->toplevel->current.max_width > 0 ?
                            m_grabbed_toplevel->toplevel->current.max_width : 32767;
            int32_t max_h = m_grabbed_toplevel->toplevel->current.max_height > 0 ?
                            m_grabbed_toplevel->toplevel->current.max_height : 32767;

            if (m_grab_edges & WLR_EDGE_RIGHT) {
                new_w = std::clamp(init_w + static_cast<int32_t>(dx), min_w, max_w);
            } else if (m_grab_edges & WLR_EDGE_LEFT) {
                new_w = std::clamp(init_w - static_cast<int32_t>(dx), min_w, max_w);
                new_x = init_x + (init_w - new_w);
            }

            if (m_grab_edges & WLR_EDGE_BOTTOM) {
                new_h = std::clamp(init_h + static_cast<int32_t>(dy), min_h, max_h);
            } else if (m_grab_edges & WLR_EDGE_TOP) {
                new_h = std::clamp(init_h - static_cast<int32_t>(dy), min_h, max_h);
                new_y = init_y + (init_h - new_h);
            }

            if (m_grabbed_toplevel->scene_tree) {
                wlr_scene_node_set_position(&m_grabbed_toplevel->scene_tree->node, new_x, new_y);
            }
            if (m_grabbed_toplevel->toplevel && is_xdg_surface_initialized(m_grabbed_toplevel->toplevel->base)) {
                wlr_xdg_toplevel_set_size(m_grabbed_toplevel->toplevel, std::max(0, new_w), std::max(0, new_h));
                if (m_grabbed_toplevel->state_machine.state() == WindowState::Normal &&
                    m_grabbed_toplevel->state_machine.snap_mode() == SnapMode::None) {
                    m_grabbed_toplevel->state_machine.update_floating_geometry(new_x, new_y, new_w, new_h);
                }
                wlr_xdg_surface_schedule_configure(m_grabbed_toplevel->toplevel->base);
            }
            return;
        }

        // [3D.3] Scene-graph hit-test → FocusManager handles pointer enter/motion/leave
        PickResult pick{nullptr, 0.0, 0.0};
        if (m_is_locked) {
            if (m_lock_surface != nullptr) {
                const PickResult raw_pick = FocusManager::instance().pick_surface(
                    m_cursor->x, m_cursor->y);
                if (raw_pick.surface == m_lock_surface ||
                    (raw_pick.surface && raw_pick.surface->resource && m_lock_surface->resource &&
                     wl_resource_get_client(raw_pick.surface->resource) ==
                         wl_resource_get_client(m_lock_surface->resource))) {
                    pick = raw_pick;
                }
            }
            FocusManager::instance().update_pointer_focus(pick, time);
        } else {
            pick = FocusManager::instance().pick_surface(
                m_cursor->x, m_cursor->y);
            if (pick.surface) {
                if (auto* xdg_s = wlr_xdg_surface_try_from_wlr_surface(pick.surface);
                    xdg_s && xdg_s->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL && xdg_s->toplevel) {
                    ToplevelWrapper* hw = find_wrapper_for_xdg_toplevel(xdg_s->toplevel);
                    if (hw && find_blocking_modal_descendant(hw) != nullptr) {
                        pick = PickResult{nullptr, 0.0, 0.0};
                    }
                }
            }
            if (!FocusManager::instance().update_grabbed_pointer_motion(
                    m_cursor->x, m_cursor->y, pick, time)) {
                FocusManager::instance().update_pointer_focus(pick, time);
            }
        }

        // Update SSD window control hover state and CSD/SSD resize edge cursor when in passthrough
        const bool in_drag = (m_seat && m_seat->drag != nullptr);
        if (m_is_locked) {
            if (m_current_cursor_name != "default") {
                m_current_cursor_name = "default";
                apply_active_cursor_visual();
            }
        } else if (in_drag) {
            // Preserve drag-source cursor or compositor DnD feedback without resetting to "default"
            if (!m_drag_source_set_cursor || !m_client_cursor_surface) {
                set_cursor_shape_xcursor(resolve_dnd_cursor_name());
            }
        } else if (m_cursor_mode == CursorMode::Passthrough && m_scene) {
            double hx = 0.0, hy = 0.0;
            struct wlr_scene_node* hover_node = nullptr;
            const bool blocked_by_ov = is_point_blocked_by_overlay(m_cursor->x, m_cursor->y, false);
            if (m_overlay_scene && blocked_by_ov) {
                hover_node = wlr_scene_node_at(
                    &m_overlay_scene->tree.node, m_cursor->x, m_cursor->y, &hx, &hy);
            }
            if (!hover_node) {
                hover_node = wlr_scene_node_at(
                    &m_scene->tree.node, m_cursor->x, m_cursor->y, &hx, &hy);
            }
            HitTarget ht = TinexusDecorationManager::instance().handle_cursor_motion(
                hover_node, m_cursor->x, m_cursor->y);
            const bool over_layer_shell = is_surface_layer_shell(pick.surface);
            uint32_t hover_edges = WLR_EDGE_NONE;
            if (!over_layer_shell) {
                switch (ht) {
                    case HitTarget::BorderTop:         hover_edges = WLR_EDGE_TOP; break;
                    case HitTarget::BorderBottom:      hover_edges = WLR_EDGE_BOTTOM; break;
                    case HitTarget::BorderLeft:        hover_edges = WLR_EDGE_LEFT; break;
                    case HitTarget::BorderRight:       hover_edges = WLR_EDGE_RIGHT; break;
                    case HitTarget::BorderTopLeft:     hover_edges = WLR_EDGE_TOP | WLR_EDGE_LEFT; break;
                    case HitTarget::BorderTopRight:    hover_edges = WLR_EDGE_TOP | WLR_EDGE_RIGHT; break;
                    case HitTarget::BorderBottomLeft:  hover_edges = WLR_EDGE_BOTTOM | WLR_EDGE_LEFT; break;
                    case HitTarget::BorderBottomRight: hover_edges = WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT; break;
                    default: break;
                }
                if (hover_edges == WLR_EDGE_NONE && !blocked_by_ov && !m_is_locked) {
                    WindowWrapperBase* unused_target = nullptr;
                    hover_edges = detect_resize_edges(
                        m_cursor->x, m_cursor->y, WorkspaceManager::instance().active_workspace_id(),
                        hover_node, unused_target);
                }
            }
            if (hover_edges != WLR_EDGE_NONE) {
                set_cursor_for_resize_edges(hover_edges);
            } else if (over_layer_shell) {
                // Keep active client cursor steady on layer-shell surfaces (e.g., Dock icons)
                // unless returning from a resize border or showing shake/launch cursor feedback.
                if (!m_pending_launches.empty() || m_cursor_size_idx > 0 || m_current_cursor_name != "default") {
                    m_current_cursor_name = "default";
                    apply_active_cursor_visual();
                }
            } else {
                m_current_cursor_name = "default";
                apply_active_cursor_visual();
            }
        }

        if (m_drag_icons_tree && m_seat && m_seat->drag && m_seat->drag->icon) {
            wlr_scene_node_set_position(&m_drag_icons_tree->node,
                                        static_cast<int>(std::lround(m_cursor->x)),
                                        static_cast<int>(std::lround(m_cursor->y)));
        }

        // [3D.4] Update internal position tracker (lightweight)
        CursorManager::instance().update_position(m_cursor->x, m_cursor->y);
    }

void WlrootsBackend::handle_cursor_button(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_button_listener);
        auto* event = static_cast<struct wlr_pointer_button_event*>(data);
        self->note_user_activity();

        // Click-to-focus: on button press, find window from clicked scene node, focus & raise it
        if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
            self->m_super_tap_candidate = false;
            FocusManager::instance().set_skip_overlay_tree(nullptr);
            if (self->m_is_locked) {
                if (self->m_lock_surface != nullptr) {
                    FocusManager::instance().set_keyboard_focus(self->m_lock_surface);
                } else {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                    FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, event->time_msec);
                    return;
                }
            } else {
                const bool blocked_by_ov = self->is_point_blocked_by_overlay(self->m_cursor->x, self->m_cursor->y, false);
                const bool exclusive_overlay = self->has_exclusive_overlay_surface();
                double sx{0.0}, sy{0.0};
                struct wlr_scene_node* node = nullptr;
                if (self->m_overlay_scene && blocked_by_ov) {
                    node = wlr_scene_node_at(
                        &self->m_overlay_scene->tree.node,
                        self->m_cursor->x, self->m_cursor->y, &sx, &sy);
                }
                if (!node) {
                    node = wlr_scene_node_at(
                        &self->m_scene->tree.node,
                        self->m_cursor->x, self->m_cursor->y, &sx, &sy);
                }
                if (!blocked_by_ov && !exclusive_overlay && event->button == 0x110 /* BTN_LEFT */) {
                    WindowWrapperBase* resize_target = nullptr;
                    const uint32_t edges = self->detect_resize_edges(
                        self->m_cursor->x, self->m_cursor->y,
                        WorkspaceManager::instance().active_workspace_id(), node, resize_target);
                    if (edges != WLR_EDGE_NONE && resize_target != nullptr) {
                        log::debug("[Resize] Click at ({:.1f}, {:.1f}) node={} -> target={} edges=0x{:x}",
                                   self->m_cursor->x, self->m_cursor->y,
                                   static_cast<void*>(node), static_cast<void*>(resize_target), edges);
                        if (resize_target->wrapper_type == WrapperType::NativeToplevel) {
                            auto* rt = static_cast<ToplevelWrapper*>(resize_target);
                            if (ToplevelWrapper* modal = self->find_blocking_modal_descendant(rt)) {
                                self->focus_toplevel(modal);
                                return;
                            }
                            self->focus_toplevel(rt);
                        } else if (resize_target->wrapper_type == WrapperType::Xwayland) {
                            self->focus_xwayland(static_cast<XwaylandWrapper*>(resize_target));
                        }
                        self->request_resize(resize_target, edges);
                        return;
                    }
                }
                if (node) {
                    ToplevelWrapper* clicked_wrapper = self->find_toplevel_from_node(node);
                    if (clicked_wrapper != nullptr) {
                        if (ToplevelWrapper* modal = self->find_blocking_modal_descendant(clicked_wrapper)) {
                            log::info("[XDGDialog] Blocked pointer click on parent '{}' — focusing modal dialog",
                                      (clicked_wrapper->toplevel && clicked_wrapper->toplevel->app_id)
                                          ? clicked_wrapper->toplevel->app_id : "unknown");
                            if (!exclusive_overlay) {
                                self->focus_toplevel(modal);
                            }
                            return;
                        }
                        const char* app_name = (clicked_wrapper->toplevel && clicked_wrapper->toplevel->app_id)
                            ? clicked_wrapper->toplevel->app_id : "unknown";
                        log::info("[Window] Click at ({:.1f}, {:.1f}) focused toplevel '{}' ({})",
                                  self->m_cursor->x, self->m_cursor->y,
                                  app_name, static_cast<void*>(clicked_wrapper));
                        if (!exclusive_overlay) {
                            self->focus_toplevel(clicked_wrapper);
                        }

                        // If clicked window has an SSD frame, check if titlebar/window controls consume the event
                        if (clicked_wrapper->frame != nullptr) {
                            bool handled = TinexusDecorationManager::instance().handle_cursor_button(
                                node, self->m_cursor->x, self->m_cursor->y,
                                event->button, event->state, clicked_wrapper);
                            if (handled) {
                                return; // Consumed by Tinexus SSD titlebar or window controls!
                            }
                        }
                    } else {
                        XwaylandWrapper* clicked_xwayland = self->find_xwayland_from_node(node);
                        if (clicked_xwayland != nullptr) {
                            log::info("[XWayland] Click at ({:.1f}, {:.1f}) focused X11 window ({})",
                                      self->m_cursor->x, self->m_cursor->y,
                                      static_cast<void*>(clicked_xwayland));
                            self->focus_xwayland(clicked_xwayland);

                            // If clicked XWayland window has an SSD frame, check if titlebar/window controls consume the event
                            if (clicked_xwayland->frame != nullptr) {
                                bool handled = TinexusDecorationManager::instance().handle_cursor_button(
                                    node, self->m_cursor->x, self->m_cursor->y,
                                    event->button, event->state, clicked_xwayland);
                                if (handled) {
                                    return; // Consumed by Tinexus SSD titlebar or window controls!
                                }
                            }
                        } else {
                            // Check if click hit a layer-shell surface with keyboard interactivity (e.g. Launcher)
                            bool found_layer = false;
                            for (auto* ls : self->m_layer_surfaces) {
                                if (ls && ls->layer_surface && ls->layer_surface->surface && ls->scene_layer) {
                                    struct wlr_scene_node* cur = node;
                                    while (cur) {
                                        if (cur == &ls->scene_layer->tree->node) {
                                            if (ls->layer_surface->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
                                                log::info("[LayerShell] Click focused layer surface '{}'",
                                                          ls->layer_surface->wl_namespace ? ls->layer_surface->wl_namespace : "unnamed");
                                                FocusManager::instance().set_keyboard_focus(ls->layer_surface->surface);
                                            } else if (!exclusive_overlay) {
                                                // Clicking a non-keyboard-interactive layer (wallpaper/dock) must unfocus
                                                // interactive overlays like tinexus-shell flyouts so they dismiss cleanly.
                                                self->m_active_toplevel = nullptr;
                                                self->m_active_xwayland = nullptr;
                                                FocusManager::instance().set_keyboard_focus(nullptr);
                                            }
                                            found_layer = true;
                                            break;
                                        }
                                        cur = cur->parent ? &cur->parent->node : nullptr;
                                    }
                                    if (found_layer) break;
                                }
                            }
                            if (!found_layer && !exclusive_overlay) {
                                if (self->m_cursor->y <= 60.0) {
                                    log::debug("[Window] Click at ({:.1f}, {:.1f}) hit non-toplevel node {}",
                                               self->m_cursor->x, self->m_cursor->y, static_cast<void*>(node));
                                }
                                // Clear active window & keyboard focus when clicking desktop background / non-interactive layer
                                self->m_active_toplevel = nullptr;
                                self->m_active_xwayland = nullptr;
                                FocusManager::instance().set_keyboard_focus(nullptr);
                            }
                        }
                    }
                } else if (!self->has_exclusive_overlay_surface()) {
                    // Click hit empty background area with no node
                    self->m_active_toplevel = nullptr;
                    self->m_active_xwayland = nullptr;
                    FocusManager::instance().set_keyboard_focus(nullptr);
                }
            }
        } else if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            if (self->m_cursor_mode == CursorMode::Move) {
                if (self->m_grabbed_toplevel != nullptr) {
                    if (self->m_pending_snap == SnapMode::Top) {
                        self->toplevel_set_maximized(self->m_grabbed_toplevel, true);
                    } else if (self->m_pending_snap != SnapMode::None) {
                        self->toplevel_set_snap(self->m_grabbed_toplevel, self->m_pending_snap);
                    }
                    if (!self->m_grabbed_toplevel->is_fullscreen) {
                        self->restore_window_node(self->m_grabbed_toplevel->scene_tree, self->m_grabbed_toplevel->workspace_id);
                    }
                    self->m_pending_snap = SnapMode::None;
                    self->update_snap_preview(SnapMode::None, nullptr);
                } else if (self->m_grab_xwayland != nullptr) {
                    if (self->m_pending_snap == SnapMode::Top) {
                        self->xwayland_set_maximized(self->m_grab_xwayland, true);
                    } else if (self->m_pending_snap != SnapMode::None) {
                        self->xwayland_set_snap(self->m_grab_xwayland, self->m_pending_snap);
                    }
                    if (!self->m_grab_xwayland->is_fullscreen) {
                        self->restore_window_node(self->m_grab_xwayland->scene_tree, self->m_grab_xwayland->workspace_id);
                    }
                    self->m_pending_snap = SnapMode::None;
                    self->update_snap_preview(SnapMode::None, nullptr);
                }
            } else if (self->m_cursor_mode == CursorMode::Resize && self->m_grabbed_toplevel != nullptr) {
                if (self->m_grabbed_toplevel->toplevel &&
                    is_xdg_surface_initialized(self->m_grabbed_toplevel->toplevel->base)) {
                    wlr_xdg_toplevel_set_resizing(self->m_grabbed_toplevel->toplevel, false);
                    wlr_xdg_surface_schedule_configure(self->m_grabbed_toplevel->toplevel->base);
                }
            }

            if (self->m_cursor_mode != CursorMode::Passthrough) {
                log::info("[Window] Ended grab");
                self->m_cursor_mode = CursorMode::Passthrough;
                self->m_grabbed_toplevel = nullptr;
                self->m_grab_xwayland = nullptr;
                self->m_grab_edges = 0;
                self->m_current_cursor_name = "default";
                self->apply_active_cursor_visual();
                if (TinexusServer::instance()) {
                    TinexusServer::instance()->notify_workspace_windows_state();
                }
            }
        }

        auto filter_locked_pick = [self](const PickResult& raw) -> PickResult {
            if (!self->m_is_locked) return raw;
            if (self->m_lock_surface != nullptr && raw.surface != nullptr &&
                (raw.surface == self->m_lock_surface ||
                 (raw.surface->resource && self->m_lock_surface->resource &&
                  wl_resource_get_client(raw.surface->resource) ==
                      wl_resource_get_client(self->m_lock_surface->resource)))) {
                return raw;
            }
            return PickResult{nullptr, 0.0, 0.0};
        };

        if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
            // Refresh pointer enter/motion at current cursor coords before delivering press,
            // so newly mapped overlay modals under a stationary cursor receive button clicks.
            if (!FocusManager::instance().has_pointer_grab()) {
                const PickResult pick = filter_locked_pick(
                    FocusManager::instance().pick_surface(self->m_cursor->x, self->m_cursor->y));
                FocusManager::instance().update_pointer_focus(pick, event->time_msec);
            }
            FocusManager::instance().handle_pointer_button(self->m_cursor->x, self->m_cursor->y, true);
        }

        if (self->m_is_locked && self->m_lock_surface == nullptr) {
            return;
        }

        SeatManager::instance().notify_button(
            event->time_msec, event->button,
            static_cast<uint32_t>(event->state));

        if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            FocusManager::instance().handle_pointer_button(self->m_cursor->x, self->m_cursor->y, false);
            if (!FocusManager::instance().has_pointer_grab()) {
                const PickResult pick = filter_locked_pick(
                    FocusManager::instance().pick_surface(self->m_cursor->x, self->m_cursor->y));
                FocusManager::instance().update_pointer_focus(pick, event->time_msec);
            }
        }
    }

void WlrootsBackend::handle_cursor_axis(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_cursor_axis_listener);
        auto* event = static_cast<struct wlr_pointer_axis_event*>(data);
        self->note_user_activity();
        self->process_cursor_motion(event->time_msec);
        if (self->m_is_locked && self->m_lock_surface == nullptr) {
            return;
        }
        SeatManager::instance().notify_axis(
            event->time_msec,
            static_cast<uint32_t>(event->orientation),
            event->delta,
            event->delta_discrete,
            static_cast<uint32_t>(event->source),
            static_cast<uint32_t>(event->relative_direction));
    }

void WlrootsBackend::handle_cursor_frame(struct wl_listener* listener, void* data) {
        SeatManager::instance().notify_frame();
    }


void WlrootsBackend::sync_locked_flag() noexcept {
        m_is_locked = m_ext_session_locked || m_lock_sm.is_locked() || (m_greeter_mode && m_greeter_locked);
    }

void WlrootsBackend::set_locked(bool locked) noexcept {
        if (m_greeter_mode) {
            m_greeter_locked = locked;
            sync_locked_flag();
            log::info("[Backend] Greeter lock state: {}", m_is_locked ? "LOCKED" : "UNLOCKED");
            return;
        }
        if (locked) {
            request_lock();
        } else {
            log::warn("[Backend] Ignoring unauthenticated set_locked(false) in user session mode");
        }
    }

bool WlrootsBackend::is_locked() const noexcept { return m_is_locked; }

bool WlrootsBackend::is_greeter_mode() const noexcept { return m_greeter_mode; }

void WlrootsBackend::append_lock_log_file(log::Level lvl, std::string_view msg) noexcept {
        static constexpr size_t kMaxLockLogBytes = 256 * 1024;
        static constexpr size_t kKeepTailBytes   = 128 * 1024;
        const std::string rt = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!tinexus::common::RuntimePaths::ensure_private_dir(rt)) {
            return;
        }
        const std::string log_path = rt + "/lock.log";
        const char* lvl_str = (lvl == log::Level::Warn) ? "WARN"
                            : (lvl == log::Level::Error) ? "ERROR" : "INFO";
        const auto now_s = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string line = std::format("[{}] [{}] {}\n", now_s, lvl_str, msg);

        struct stat st{};
        if (::lstat(log_path.c_str(), &st) == 0) {
            if (S_ISLNK(st.st_mode) || st.st_uid != ::getuid()) {
                ::unlink(log_path.c_str());
            } else if (S_ISREG(st.st_mode) &&
                       static_cast<size_t>(st.st_size) + line.size() > kMaxLockLogBytes) {
                std::string tail;
                int rfd = ::open(log_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
                if (rfd >= 0) {
                    const off_t skip = (st.st_size > static_cast<off_t>(kKeepTailBytes))
                        ? (st.st_size - static_cast<off_t>(kKeepTailBytes)) : 0;
                    if (skip == 0 || ::lseek(rfd, skip, SEEK_SET) >= 0) {
                        char buf[4096];
                        ssize_t n = 0;
                        while ((n = ::read(rfd, buf, sizeof(buf))) > 0) {
                            tail.append(buf, static_cast<size_t>(n));
                        }
                        if (skip > 0) {
                            const auto nl = tail.find('\n');
                            if (nl != std::string::npos) {
                                tail.erase(0, nl + 1);
                            }
                        }
                    }
                    ::close(rfd);
                }
                const std::string tmp = log_path + ".tmp";
                ::unlink(tmp.c_str());
                int wfd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
                if (wfd >= 0) {
                    const std::string payload = tail + line;
                    ssize_t written = 0;
                    while (written < static_cast<ssize_t>(payload.size())) {
                        ssize_t w = ::write(wfd, payload.data() + written,
                                            payload.size() - static_cast<size_t>(written));
                        if (w > 0) written += w;
                        else if (errno == EINTR) continue;
                        else break;
                    }
                    ::fsync(wfd);
                    ::close(wfd);
                    ::rename(tmp.c_str(), log_path.c_str());
                    return;
                }
            }
        }

        int fd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) {
            ::fchmod(fd, 0600);
            ssize_t written = 0;
            while (written < static_cast<ssize_t>(line.size())) {
                ssize_t w = ::write(fd, line.data() + written, line.size() - static_cast<size_t>(written));
                if (w > 0) written += w;
                else if (errno == EINTR) continue;
                else break;
            }
            ::close(fd);
        }
    }

std::string WlrootsBackend::canonicalize_exe_path(const std::string& p) noexcept {
        std::error_code ec;
        std::filesystem::path can = std::filesystem::weakly_canonical(p, ec);
        if (!ec && !can.empty()) {
            return can.string();
        }
        return p;
    }

void WlrootsBackend::resolve_lock_binary_path() noexcept {
        std::vector<std::string> candidates;
        char self_buf[4096]{};
        ssize_t self_len = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
        if (self_len > 0) {
            self_buf[self_len] = '\0';
            std::filesystem::path self_dir = std::filesystem::path(self_buf).parent_path();
            if (self_dir != "/usr/bin") {
                candidates.push_back((self_dir / "tinexus-lock").string());
            }
        }
        candidates.push_back("/usr/bin/tinexus-lock");
        for (const auto& cand : candidates) {
            if (::access(cand.c_str(), X_OK) == 0) {
                m_lock_bin_path = canonicalize_exe_path(cand);
                log_lock_ctl(log::Level::Info, "[LockCtl] Resolved lock client binary: '{}'", m_lock_bin_path);
                return;
            }
        }
        m_lock_bin_path = "/usr/bin/tinexus-lock";
        log_lock_ctl(log::Level::Warn, "[LockCtl] Defaulting lock client binary path to '{}'", m_lock_bin_path);
    }

void WlrootsBackend::update_lock_cover_geometry() noexcept {
        if (!m_scene_tree_overlay || !m_output_layout) return;
        const bool should_show = !m_greeter_mode && (m_lock_sm.is_locked() || m_ext_session_locked) && !m_shutting_down;
        if (!should_show) {
            if (m_lock_cover_rect) {
                wlr_scene_node_set_enabled(&m_lock_cover_rect->node, false);
            }
            return;
        }
        struct wlr_box layout_box{};
        wlr_output_layout_get_box(m_output_layout, nullptr, &layout_box);
        if (layout_box.width <= 0 || layout_box.height <= 0) {
            return;
        }
        if (m_lock_cover_rect) {
            wlr_scene_node_destroy(&m_lock_cover_rect->node);
            m_lock_cover_rect = nullptr;
        }
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        m_lock_cover_rect = wlr_scene_rect_create(
            m_scene_tree_overlay, layout_box.width, layout_box.height, black);
        if (m_lock_cover_rect) {
            wlr_scene_node_set_position(&m_lock_cover_rect->node, layout_box.x, layout_box.y);
            wlr_scene_node_set_enabled(&m_lock_cover_rect->node, true);
            wlr_scene_node_lower_to_bottom(&m_lock_cover_rect->node);
        }
        // Always keep ext-session-lock surfaces above the safety cover rect.
        for (const auto& ls : m_lock_surfaces) {
            if (ls && ls->scene_tree) {
                wlr_scene_node_raise_to_top(&ls->scene_tree->node);
            }
        }
    }

bool WlrootsBackend::verify_lock_peer(int client_fd, pid_t& out_pid) const noexcept {
        out_pid = -1;
        struct ucred cred{};
        socklen_t len = sizeof(cred);
        if (::getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
            len != sizeof(cred)) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] SO_PEERCRED failed: {}", std::strerror(errno));
            return false;
        }
        if (cred.uid != ::getuid() || cred.pid <= 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer uid={} pid={} rejected (expected uid={})",
                         cred.uid, cred.pid, ::getuid());
            return false;
        }
        const pid_t tracked = m_lock_sm.tracked_pid();
        if (tracked <= 0 || cred.pid != tracked) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer pid={} != tracked lock pid={}", cred.pid, tracked);
            return false;
        }
        char proc_exe[64]{};
        std::snprintf(proc_exe, sizeof(proc_exe), "/proc/%d/exe", static_cast<int>(cred.pid));
        char exe_buf[4096]{};
        ssize_t n = ::readlink(proc_exe, exe_buf, sizeof(exe_buf) - 1);
        if (n <= 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] readlink({}) failed: {}", proc_exe, std::strerror(errno));
            return false;
        }
        exe_buf[n] = '\0';
        std::string exe_path(exe_buf);
        static constexpr const char kDeletedSuffix[] = " (deleted)";
        if (exe_path.size() >= sizeof(kDeletedSuffix) - 1 &&
            exe_path.compare(exe_path.size() - (sizeof(kDeletedSuffix) - 1),
                             sizeof(kDeletedSuffix) - 1, kDeletedSuffix) == 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Rejecting peer pid={} with deleted executable '{}'",
                         cred.pid, exe_path);
            return false;
        }
        const std::string canon_exe = canonicalize_exe_path(exe_path);
        if (exe_path != m_lock_bin_path && canon_exe != m_lock_bin_path) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer pid={} exe '{}' does not match '{}'",
                         cred.pid, exe_path, m_lock_bin_path);
            return false;
        }
        out_pid = cred.pid;
        return true;
    }

void WlrootsBackend::close_lock_ctl_client(LockCtlClientConn* conn) noexcept {
        if (!conn) return;
        if (conn->src) {
            wl_event_source_remove(conn->src);
            conn->src = nullptr;
        }
        if (conn->fd >= 0) {
            ::close(conn->fd);
            conn->fd = -1;
        }
        auto it = std::find_if(m_lock_ctl_clients.begin(), m_lock_ctl_clients.end(),
            [conn](const auto& p) { return p.get() == conn; });
        if (it != m_lock_ctl_clients.end()) {
            m_lock_ctl_clients.erase(it);
        }
    }

void WlrootsBackend::send_lock_ctl_reply(int fd, std::string_view msg) noexcept {
        ssize_t sent = 0;
        while (sent < static_cast<ssize_t>(msg.size())) {
            ssize_t w = ::send(fd, msg.data() + sent,
                               msg.size() - static_cast<size_t>(sent), MSG_NOSIGNAL);
            if (w > 0) {
                sent += w;
            } else if (errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
    }

int WlrootsBackend::handle_lock_ctl_client_fd(int fd, uint32_t mask, void* data) {
        auto* conn = static_cast<LockCtlClientConn*>(data);
        if (!conn || !conn->backend) return 0;
        WlrootsBackend* self = conn->backend;
        if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
            self->close_lock_ctl_client(conn);
            return 0;
        }
        char buf[64]{};
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                return 0;
            }
            self->close_lock_ctl_client(conn);
            return 0;
        }
        conn->buf.append(buf, static_cast<size_t>(n));
        if (conn->buf.size() > 64) {
            send_lock_ctl_reply(fd, "denied\n");
            self->close_lock_ctl_client(conn);
            return 0;
        }
        auto nl = conn->buf.find('\n');
        if (nl == std::string::npos) {
            return 0;
        }
        std::string cmd = conn->buf.substr(0, nl);
        while (!cmd.empty() && cmd.back() == '\r') {
            cmd.pop_back();
        }
        pid_t peer_pid = -1;
        if (cmd == "subscribe_keys" && self->verify_lock_peer(fd, peer_pid)) {
            conn->subscribed_keys = true;
            conn->buf.erase(0, nl + 1);
            const std::string line = tinexus::common::lockkeys::format_lock_ctl_keys_line(
                self->m_caps_locked, self->m_num_locked, self->m_has_numpad);
            send_lock_ctl_reply(fd, line);
            return 0;
        }
        if (cmd == "unlock" && self->verify_lock_peer(fd, peer_pid)) {
            if (self->m_lock_sm.unlock_request(peer_pid, monotonic_ms())) {
                log_lock_ctl(log::Level::Info, "[LockCtl] Authenticated unlock accepted for pid={}", peer_pid);
                send_lock_ctl_reply(fd, "ok\n");
                if (self->m_lock_unlock_timeout_timer) {
                    wl_event_source_timer_update(self->m_lock_unlock_timeout_timer, 1500);
                } else if (struct wl_event_loop* loop = wl_display_get_event_loop(self->m_display)) {
                    self->m_lock_unlock_timeout_timer =
                        wl_event_loop_add_timer(loop, handle_lock_unlock_timeout, self);
                    if (self->m_lock_unlock_timeout_timer) {
                        wl_event_source_timer_update(self->m_lock_unlock_timeout_timer, 1500);
                    }
                }
                self->close_lock_ctl_client(conn);
                return 0;
            }
        }
        log_lock_ctl(log::Level::Warn, "[LockCtl] Denied control request cmd='{}'", cmd);
        send_lock_ctl_reply(fd, "denied\n");
        self->close_lock_ctl_client(conn);
        return 0;
    }

int WlrootsBackend::handle_lock_ctl_accept(int listen_fd, uint32_t mask, void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) return 0;
        struct wl_event_loop* loop = wl_display_get_event_loop(self->m_display);
        if (!loop) return 0;
        for (;;) {
            int cfd = ::accept4(listen_fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (cfd < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (self->m_lock_ctl_clients.size() >= 16) {
                ::close(cfd);
                continue;
            }
            auto conn = std::make_unique<LockCtlClientConn>();
            conn->fd = cfd;
            conn->backend = self;
            conn->src = wl_event_loop_add_fd(loop, cfd, WL_EVENT_READABLE, handle_lock_ctl_client_fd, conn.get());
            if (!conn->src) {
                ::close(cfd);
                continue;
            }
            self->m_lock_ctl_clients.push_back(std::move(conn));
        }
        return 0;
    }

void WlrootsBackend::setup_lock_ctl_socket() noexcept {
        if (m_lock_ctl_listen_fd >= 0) return;
        const std::string runtime_dir = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!tinexus::common::RuntimePaths::ensure_private_dir(runtime_dir)) {
            log_lock_ctl(log::Level::Error, "[LockCtl] Failed to ensure private runtime dir '{}'", runtime_dir);
            return;
        }
        m_lock_ctl_sock_path = runtime_dir + "/lock-ctl.sock";
        struct sockaddr_un addr{};
        if (m_lock_ctl_sock_path.size() >= sizeof(addr.sun_path)) {
            log_lock_ctl(log::Level::Error, "[LockCtl] Socket path too long: '{}'", m_lock_ctl_sock_path);
            m_lock_ctl_sock_path.clear();
            return;
        }
        ::unlink(m_lock_ctl_sock_path.c_str());
        int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] socket() failed: {}", std::strerror(errno));
            return;
        }
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, m_lock_ctl_sock_path.c_str(), sizeof(addr.sun_path) - 1);
        if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] bind({}) failed: {}", m_lock_ctl_sock_path, std::strerror(errno));
            ::close(fd);
            return;
        }
        ::chmod(m_lock_ctl_sock_path.c_str(), 0600);
        if (::listen(fd, 8) != 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] listen() failed: {}", std::strerror(errno));
            ::close(fd);
            ::unlink(m_lock_ctl_sock_path.c_str());
            return;
        }
        struct wl_event_loop* loop = wl_display_get_event_loop(m_display);
        if (!loop) {
            ::close(fd);
            return;
        }
        m_lock_ctl_listen_fd = fd;
        m_lock_ctl_listen_src = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, handle_lock_ctl_accept, this);
        log_lock_ctl(log::Level::Info, "[LockCtl] Listening on '{}' (0600)", m_lock_ctl_sock_path);
    }

void WlrootsBackend::clear_lock_process_monitors() noexcept {
        if (m_lock_pidfd_src) {
            wl_event_source_remove(m_lock_pidfd_src);
            m_lock_pidfd_src = nullptr;
        }
        if (m_lock_pidfd >= 0) {
            ::close(m_lock_pidfd);
            m_lock_pidfd = -1;
        }
        if (m_lock_reap_poll_timer) {
            wl_event_source_remove(m_lock_reap_poll_timer);
            m_lock_reap_poll_timer = nullptr;
        }
        if (m_lock_unlock_timeout_timer) {
            wl_event_source_remove(m_lock_unlock_timeout_timer);
            m_lock_unlock_timeout_timer = nullptr;
        }
    }

void WlrootsBackend::finish_unlock_transition() noexcept {
        set_lock_surface(nullptr);
        sync_locked_flag();
        update_lock_cover_geometry();
        set_layer_surfaces_enabled(true);
        restore_top_window_focus();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        log_lock_ctl(log::Level::Info, "[LockCtl] Session transitioned cleanly to UNLOCKED");
    }

void WlrootsBackend::schedule_lock_respawn(int delay_ms) noexcept {
        if (m_shutting_down || m_greeter_mode) return;
        struct wl_event_loop* loop = m_display ? wl_display_get_event_loop(m_display) : nullptr;
        if (!loop) return;
        if (!m_lock_respawn_timer) {
            m_lock_respawn_timer = wl_event_loop_add_timer(loop, handle_lock_respawn_timer, this);
        }
        if (m_lock_respawn_timer) {
            wl_event_source_timer_update(m_lock_respawn_timer, delay_ms);
        }
    }

void WlrootsBackend::handle_lock_process_exited(pid_t pid, int status) noexcept {
        const bool was_expected = (m_lock_sm.state() == LockState::UNLOCKING);
        clear_lock_process_monitors();
        const auto respawn = m_lock_sm.lock_client_exited(pid, was_expected);
        sync_locked_flag();
        if (respawn.finished_unlock || m_lock_sm.state() == LockState::UNLOCKED) {
            finish_unlock_transition();
            return;
        }
        set_lock_surface(nullptr);
        FocusManager::instance().set_keyboard_focus(nullptr);
        FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        update_lock_cover_geometry();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        if (respawn.should_respawn) {
            const int delay = (respawn.backoff_ms > 0) ? respawn.backoff_ms : 250;
            log_lock_ctl(log::Level::Warn,
                         "[LockCtl] tinexus-lock (pid={}) exited unexpectedly (status={}) while LOCKED; respawning in {}ms",
                         pid, status, delay);
            schedule_lock_respawn(delay);
        }
    }

int WlrootsBackend::handle_lock_pidfd(int /*fd*/, uint32_t /*mask*/, void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self) return 0;
        const pid_t pid = self->m_lock_sm.tracked_pid();
        int status = 0;
        if (pid > 0) {
            pid_t w = ::waitpid(pid, &status, WNOHANG);
            if (w == 0) return 0;
        }
        self->handle_lock_process_exited(pid, status);
        return 0;
    }

int WlrootsBackend::handle_lock_reap_poll(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self) return 0;
        const pid_t pid = self->m_lock_sm.tracked_pid();
        if (pid <= 0) {
            self->clear_lock_process_monitors();
            return 0;
        }
        int status = 0;
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == 0) {
            if (self->m_lock_reap_poll_timer) {
                wl_event_source_timer_update(self->m_lock_reap_poll_timer, 200);
            }
            return 0;
        }
        self->handle_lock_process_exited(pid, status);
        return 0;
    }

int WlrootsBackend::handle_lock_respawn_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down || self->m_greeter_mode) return 0;
        if (self->m_lock_sm.state() == LockState::LOCKED && self->m_lock_sm.tracked_pid() <= 0) {
            self->spawn_tracked_lock_client();
        }
        return 0;
    }

int WlrootsBackend::handle_lock_unlock_timeout(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        if (self->m_lock_sm.should_force_unlock_timeout(monotonic_ms())) {
            const pid_t pid = self->m_lock_sm.tracked_pid();
            if (pid > 0) {
                log_lock_ctl(log::Level::Warn, "[LockCtl] Unlock grace timeout expired for pid={}, sending SIGKILL", pid);
                if (::kill(pid, SIGKILL) != 0 && errno == ESRCH) {
                    int st = 0;
                    ::waitpid(pid, &st, WNOHANG);
                    self->handle_lock_process_exited(pid, st);
                }
            }
        }
        return 0;
    }

bool WlrootsBackend::spawn_tracked_lock_client() noexcept {
        if (m_greeter_mode || m_shutting_down) return false;
        if (m_lock_sm.tracked_pid() > 0) return true;
        if (m_lock_bin_path.empty()) resolve_lock_binary_path();

        const std::string rundir_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
        std::string wayland_disp = m_wayland_socket;
        if (wayland_disp.empty()) {
            const char* wd = std::getenv("WAYLAND_DISPLAY");
            wayland_disp = (wd && *wd) ? wd : "wayland-0";
        }
        const std::string bin_path = m_lock_bin_path;

        clear_lock_process_monitors();
        pid_t pid = ::fork();
        if (pid < 0) {
            log_lock_ctl(log::Level::Error,
                         "[LockCtl] fork() failed while locked: {}; keeping black cover and scheduling retry",
                         std::strerror(errno));
            schedule_lock_respawn(150);
            return false;
        }
        if (pid == 0) {
            std::signal(SIGCHLD, SIG_DFL);
            std::signal(SIGPIPE, SIG_DFL);
            long open_max = ::sysconf(_SC_OPEN_MAX);
            int max_fd = (open_max > 3 && open_max <= 4096) ? static_cast<int>(open_max) : 1024;
            for (int fd = 3; fd < max_fd; ++fd) {
                ::close(fd);
            }
            ::setenv("XDG_RUNTIME_DIR", rundir_str.c_str(), 1);
            ::setenv("WAYLAND_DISPLAY", wayland_disp.c_str(), 1);
            ::setenv("QT_QPA_PLATFORM", "wayland", 1);
            ::setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);
            ::setenv("QT_PLUGIN_PATH", "/usr/lib/x86_64-linux-gnu/qt6/plugins", 0);
            ::setenv("QML_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
            ::setenv("QML2_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
            ::setsid();
            const char* const argv[] = { bin_path.c_str(), nullptr };
            ::execv(bin_path.c_str(), const_cast<char* const*>(argv));
            ::_exit(127);
        }

        m_lock_sm.lock_client_started(pid);
        sync_locked_flag();
        struct wl_event_loop* loop = m_display ? wl_display_get_event_loop(m_display) : nullptr;
        if (loop) {
            int pfd = static_cast<int>(::syscall(SYS_pidfd_open, pid, 0));
            if (pfd >= 0) {
                ::fcntl(pfd, F_SETFD, FD_CLOEXEC);
                m_lock_pidfd = pfd;
                m_lock_pidfd_src = wl_event_loop_add_fd(loop, pfd, WL_EVENT_READABLE, handle_lock_pidfd, this);
            } else if (errno == ESRCH) {
                int st = 0;
                ::waitpid(pid, &st, WNOHANG);
                handle_lock_process_exited(pid, st);
                return false;
            } else {
                m_lock_reap_poll_timer = wl_event_loop_add_timer(loop, handle_lock_reap_poll, this);
                if (m_lock_reap_poll_timer) {
                    wl_event_source_timer_update(m_lock_reap_poll_timer, 200);
                }
            }
        }
        log_lock_ctl(log::Level::Info, "[LockCtl] Spawned tracked lock client '{}' (pid={})", bin_path, pid);
        return true;
    }

bool WlrootsBackend::request_lock() noexcept {
        if (m_greeter_mode || m_shutting_down) {
            return false;
        }
        const bool transitioned = m_lock_sm.request_lock();
        sync_locked_flag();
        if (!transitioned) {
            return true;
        }
        log_lock_ctl(log::Level::Info, "[LockCtl] Session entering fail-closed LOCKED state");
        set_lock_surface(nullptr);
        set_layer_surfaces_enabled(false);
        update_lock_cover_geometry();
        FocusManager::instance().set_keyboard_focus(nullptr);
        FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        return spawn_tracked_lock_client();
    }

void WlrootsBackend::cleanup_lock_control() noexcept {
        clear_lock_process_monitors();
        if (m_lock_respawn_timer) {
            wl_event_source_remove(m_lock_respawn_timer);
            m_lock_respawn_timer = nullptr;
        }
        while (!m_lock_ctl_clients.empty()) {
            close_lock_ctl_client(m_lock_ctl_clients.back().get());
        }
        if (m_lock_ctl_listen_src) {
            wl_event_source_remove(m_lock_ctl_listen_src);
            m_lock_ctl_listen_src = nullptr;
        }
        if (m_lock_ctl_listen_fd >= 0) {
            ::close(m_lock_ctl_listen_fd);
            m_lock_ctl_listen_fd = -1;
        }
        if (!m_lock_ctl_sock_path.empty()) {
            ::unlink(m_lock_ctl_sock_path.c_str());
            m_lock_ctl_sock_path.clear();
        }
    }

void WlrootsBackend::set_lock_surface(struct wlr_surface* surface) noexcept {
        if (m_lock_surface == surface) return;
        if (m_lock_surface_destroy_listener.link.next) {
            wl_list_remove(&m_lock_surface_destroy_listener.link);
            m_lock_surface_destroy_listener.link.next = nullptr;
        }
        m_lock_surface = surface;
        if (m_lock_surface) {
            m_lock_surface_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_lock_surface_destroy_listener);
                if (b->m_lock_surface_destroy_listener.link.next) {
                    wl_list_remove(&b->m_lock_surface_destroy_listener.link);
                    b->m_lock_surface_destroy_listener.link.next = nullptr;
                }
                b->m_lock_surface = nullptr;
            };
            wl_signal_add(&m_lock_surface->events.destroy, &m_lock_surface_destroy_listener);
        }
    }

void WlrootsBackend::handle_new_session_lock(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_session_lock_listener);
        auto* lock = static_cast<struct wlr_session_lock_v1*>(data);
        if (self->m_current_lock != nullptr) {
            log::warn("[SessionLock] Session is already locked; rejecting duplicate lock request");
            wlr_session_lock_v1_destroy(lock);
            return;
        }

        log::info("[SessionLock] ext-session-lock-v1: lock requested (lock={})", static_cast<void*>(lock));
        self->m_current_lock = lock;
        self->m_ext_session_locked = true;
        self->sync_locked_flag();
        self->set_layer_surfaces_enabled(false);
        self->update_lock_cover_geometry();
        self->mark_all_outputs_overlay_dirty(true);

        self->m_session_lock_new_surface_listener.notify = handle_session_lock_new_surface;
        wl_signal_add(&lock->events.new_surface, &self->m_session_lock_new_surface_listener);

        self->m_session_lock_unlock_listener.notify = handle_session_lock_unlock;
        wl_signal_add(&lock->events.unlock, &self->m_session_lock_unlock_listener);

        self->m_session_lock_destroy_listener.notify = handle_session_lock_destroy;
        wl_signal_add(&lock->events.destroy, &self->m_session_lock_destroy_listener);
    }

void WlrootsBackend::handle_session_lock_new_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_new_surface_listener);
        auto* lock_surface = static_cast<struct wlr_session_lock_surface_v1*>(data);
        log::info("[SessionLock] New lock surface: surface={} output={}",
                  static_cast<void*>(lock_surface->surface), static_cast<void*>(lock_surface->output));

        auto wrapper = std::make_unique<SessionLockSurfaceWrapper>();
        wrapper->lock_surface = lock_surface;
        wrapper->backend = self;

        wrapper->scene_tree = wlr_scene_subsurface_tree_create(self->m_scene_tree_overlay, lock_surface->surface);
        if (!wrapper->scene_tree) {
            log::error("[SessionLock] wlr_scene_subsurface_tree_create returned null for lock surface");
            return;
        }
        wrapper->scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, scene_tree_destroy);
            safe_remove_listener(wrap->scene_tree_destroy);
            wrap->scene_tree = nullptr;
        };
        wl_signal_add(&wrapper->scene_tree->node.events.destroy, &wrapper->scene_tree_destroy);
        lock_surface->data = wrapper.get();

        struct wlr_box box{0, 0, 0, 0};
        if (lock_surface->output) {
            wlr_output_layout_get_box(self->m_output_layout, lock_surface->output, &box);
            int w = lock_surface->output->width;
            int h = lock_surface->output->height;
            wlr_output_effective_resolution(lock_surface->output, &w, &h);
            box.width = w;
            box.height = h;
        }
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        wlr_session_lock_surface_v1_configure(lock_surface, static_cast<uint32_t>(box.width), static_cast<uint32_t>(box.height));

        wrapper->destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, destroy);
            if (!wrap || !wrap->backend) return;
            WlrootsBackend* b = wrap->backend;
            if (wrap->lock_surface && b->m_lock_surface == wrap->lock_surface->surface) {
                b->set_lock_surface(nullptr);
            }
            if (wrap->destroy.link.next) { wl_list_remove(&wrap->destroy.link); wrap->destroy.link.next = nullptr; }
            if (wrap->commit.link.next)  { wl_list_remove(&wrap->commit.link);  wrap->commit.link.next  = nullptr; }
            safe_remove_listener(wrap->scene_tree_destroy);
            if (wrap->scene_tree) {
                wlr_scene_node_destroy(&wrap->scene_tree->node);
                wrap->scene_tree = nullptr;
            }
            auto it = std::find_if(b->m_lock_surfaces.begin(), b->m_lock_surfaces.end(),
                [wrap](const auto& p) { return p.get() == wrap; });
            if (it != b->m_lock_surfaces.end()) {
                b->m_lock_surfaces.erase(it);
            }
        };
        wl_signal_add(&lock_surface->events.destroy, &wrapper->destroy);

        wrapper->commit.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, commit);
            if (!wrap || !wrap->backend || !wrap->lock_surface) return;
            struct wlr_surface* surface = wrap->lock_surface->surface;
            if (surface && surface->mapped) {
                struct wlr_output* prim = wrap->backend->get_primary_output();
                const bool is_primary = (prim == nullptr || wrap->lock_surface->output == prim);
                if (wrap->scene_tree) {
                    wlr_scene_node_raise_to_top(&wrap->scene_tree->node);
                }
                if (wrap->backend->m_lock_surface == nullptr || is_primary) {
                    wrap->backend->set_lock_surface(surface);
                    FocusManager::instance().set_keyboard_focus(surface);
                }
                wrap->backend->dismiss_splash_curtain("ext-session-lock");
                wrap->backend->mark_output_overlay_dirty(wrap->lock_surface->output, true);
            }
        };
        wl_signal_add(&lock_surface->surface->events.commit, &wrapper->commit);

        const bool first_surface = self->m_lock_surfaces.empty();
        self->m_lock_surfaces.push_back(std::move(wrapper));
        self->update_lock_cover_geometry();
        if (first_surface && self->m_current_lock) {
            wlr_session_lock_v1_send_locked(self->m_current_lock);
        }
    }

void WlrootsBackend::handle_session_lock_unlock(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_unlock_listener);
        log::info("[SessionLock] Session UNLOCKED by authorized protocol client");
        self->m_ext_session_locked = false;
        self->sync_locked_flag();
        self->set_lock_surface(nullptr);
        self->set_layer_surfaces_enabled(true);
        self->mark_all_outputs_overlay_dirty(true);

        self->m_current_lock = nullptr;

        if (self->m_active_toplevel) {
            self->focus_toplevel(self->m_active_toplevel);
        } else if (!self->m_toplevels.empty()) {
            self->focus_toplevel(self->m_toplevels.back().get());
        } else {
            FocusManager::instance().set_keyboard_focus(nullptr);
        }
    }

void WlrootsBackend::handle_session_lock_destroy(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_destroy_listener);
        log::info("[SessionLock] Lock object destroyed");
        if (self->m_session_lock_new_surface_listener.link.next) {
            wl_list_remove(&self->m_session_lock_new_surface_listener.link);
            self->m_session_lock_new_surface_listener.link.next = nullptr;
        }
        if (self->m_session_lock_unlock_listener.link.next) {
            wl_list_remove(&self->m_session_lock_unlock_listener.link);
            self->m_session_lock_unlock_listener.link.next = nullptr;
        }
        if (self->m_session_lock_destroy_listener.link.next) {
            wl_list_remove(&self->m_session_lock_destroy_listener.link);
            self->m_session_lock_destroy_listener.link.next = nullptr;
        }
        self->m_current_lock = nullptr;
        // Decision 2: if lock was destroyed without unlock (e.g. client crash), keep safety cover active.
        self->update_lock_cover_geometry();
    }

std::unique_ptr<Backend> create_wlroots_backend(struct wl_display* display) {
    return std::make_unique<WlrootsBackend>(display);
}

} // namespace tinexus::comp
