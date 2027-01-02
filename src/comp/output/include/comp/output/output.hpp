// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_OUTPUT_OUTPUT_HPP
#define TINEXUS_COMP_OUTPUT_OUTPUT_HPP

#include "comp/surface/blur_manager.hpp"
#include <wayland-server-core.h>
#include <functional>
#include <string>
#include <vector>

struct wlr_output;
struct wlr_allocator;
struct wlr_buffer;
struct wlr_renderer;
struct wlr_render_pass;
struct wlr_scene;
struct wlr_scene_tree;
struct wlr_swapchain;

namespace tinexus::comp {

struct OutputCompositeInfo {
    struct wlr_scene* overlay_scene{nullptr};
    struct wlr_scene_tree* top_layer_tree{nullptr};
    bool fullscreen_active{false};
    bool has_modal_overlay{false};
    bool has_visible_overlay{false};
    bool is_locked{false};
    std::vector<BlurTargetBox> blur_targets;
    bool has_snap_preview{false};
    BlurTargetBox snap_preview_box{};
};

class IOutputCompositeDelegate {
public:
    virtual ~IOutputCompositeDelegate() = default;
    virtual void query_output_composite_info(struct wlr_output* output, OutputCompositeInfo& out_info) = 0;
    virtual bool render_output_live_previews(struct wlr_output* /*output*/,
                                             struct wlr_renderer* /*renderer*/,
                                             struct wlr_buffer* /*dst_buffer*/,
                                             const struct timespec& /*now*/) { return false; }
    virtual void render_output_lock_surfaces(struct wlr_output* /*output*/,
                                             struct wlr_render_pass* /*pass*/,
                                             int32_t /*fb_w*/,
                                             int32_t /*fb_h*/) {}
    virtual struct wlr_scene* get_overlay_scene() const noexcept { return nullptr; }
    virtual bool has_active_overlay_animations() const = 0;
    virtual void step_overlay_animations(double dt) = 0;
    virtual bool step_global_animations(const struct timespec& /*now*/, double /*first_frame_dt*/) { return false; }
    virtual void reset_global_anim_clock() noexcept {}
    virtual bool is_session_active() const noexcept { return true; }
    virtual bool is_session_locked() const noexcept { return false; }
    virtual void on_mirror_source_committed(struct wlr_output* /*source*/) {}
    virtual void on_output_config_applied(struct wlr_output* /*output*/, uint8_t /*flags*/) {}
};

class TinexusOutput {
public:
    using DestroyCallback = std::function<void(TinexusOutput*)>;

    TinexusOutput(struct wlr_output* output, struct wlr_allocator* allocator, struct wlr_renderer* renderer, struct wlr_scene* scene);
    ~TinexusOutput();

    bool initialize(bool start_enabled = true);
    void enable();
    void disable();
    void resume_after_session_reactivation();
    void invalidate_backdrop_cache();
    bool request_display_config(int32_t width,
                                int32_t height,
                                int32_t refresh_mhz,
                                float scale,
                                bool vrr_enabled,
                                bool night_light,
                                uint8_t flags,
                                std::function<void(bool)> on_applied = {},
                                uint16_t night_light_temp = 4000,
                                uint8_t transform = 0);
    void set_mirror_source(TinexusOutput* source) noexcept;
    void add_mirror_dependent() noexcept;
    void remove_mirror_dependent() noexcept;
    [[nodiscard]] bool has_mirror_dependents() const noexcept { return m_mirror_dependents > 0; }
    [[nodiscard]] struct wlr_buffer* last_backdrop_buffer() const noexcept { return m_last_backdrop_buffer; }
    [[nodiscard]] struct wlr_buffer* last_composed_buffer() const noexcept { return m_last_composed_buffer; }
    [[nodiscard]] bool last_composed_was_locked() const noexcept { return m_last_composed_was_locked; }
    void invalidate_unlocked_composed_buffer() noexcept;
    [[nodiscard]] TinexusOutput* mirror_source() const noexcept { return m_mirror_source; }
    void set_destroy_callback(DestroyCallback cb);
    void set_composite_delegate(IOutputCompositeDelegate* delegate);
    void mark_overlay_dirty(bool schedule_frame = true);
    void request_frame_dump(const std::string& path);
    static void publish_primary_display_state(const struct wlr_output* output);

    // Core render loop (Direct-Scanout bypass, GLES2 Dual-Kawase blur, or Pixman fallback)
    void frame();

    struct wlr_output* get_wlr_output() const { return m_output; }

private:
    struct PendingDisplayConfig {
        bool active{false};
        int32_t width{0};
        int32_t height{0};
        int32_t refresh_mhz{0};
        float scale{1.0f};
        bool vrr_enabled{false};
        bool night_light{false};
        uint8_t flags{0};
        uint16_t night_light_temp{4000};
        uint8_t transform{0};
        uint8_t retries_left{0};
        std::function<void(bool)> on_applied;
    };

    bool apply_config_internal(const PendingDisplayConfig& cfg, bool allow_scene_buffer, bool* out_changed = nullptr);
    void release_backdrop_resources();
    void sync_mirror_sw_cursor_lock() noexcept;
    void release_mirror_sw_cursor_lock() noexcept;
    bool pause_commits_if_drm_master_lost(int err) noexcept;
    void clear_eacces_pause_state(bool log_recovery) noexcept;
    void cancel_eacces_retry_timer() noexcept;
    static int handle_eacces_retry_timer(void* data);

    struct wlr_output* m_output{nullptr};
    struct wlr_allocator* m_allocator{nullptr};
    struct wlr_renderer* m_renderer{nullptr};
    struct wlr_scene* m_scene{nullptr};
    IOutputCompositeDelegate* m_delegate{nullptr};

    struct wlr_swapchain* m_backdrop_swapchain{nullptr};
    struct wlr_buffer* m_last_backdrop_buffer{nullptr};
    struct wlr_buffer* m_last_composed_buffer{nullptr};
    bool m_last_composed_was_locked{false};
    uint32_t m_mirror_dependents{0};
    bool m_mirror_sw_cursor_locked{false};
    TinexusOutput* m_mirror_source{nullptr};
    std::string m_pending_frame_dump_path;
    bool m_overlay_dirty{false};
    bool m_commit_paused_eacces{false};
    bool m_eacces_retry_exhausted_logged{false};
    uint8_t m_eacces_retry_count{0};
    struct wl_event_source* m_eacces_retry_timer{nullptr};
    bool m_backdrop_blur_stale{false};
    bool m_was_compositing{false};
    bool m_night_light_enabled{false};
    bool m_night_light_hw_gamma{true};
    uint16_t m_night_light_temp{4000};
    float m_night_light_g{1.0f};
    float m_night_light_b{1.0f};
    std::vector<BlurTargetBox> m_prev_blur_targets;
    OutputCompositeInfo m_composite_info;
    PendingDisplayConfig m_pending_config{};

    struct timespec m_last_frame_time{0, 0};
    DestroyCallback m_destroy_callback;

    struct wl_listener m_frame_listener{};
    struct wl_listener m_request_state_listener{};
    struct wl_listener m_destroy_listener{};

    static void handle_frame(struct wl_listener* listener, void* data);
    static void handle_request_state(struct wl_listener* listener, void* data);
    static void handle_destroy(struct wl_listener* listener, void* data);
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_OUTPUT_OUTPUT_HPP
