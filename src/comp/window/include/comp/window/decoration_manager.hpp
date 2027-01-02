// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_DECORATION_MANAGER_HPP
#define TINEXUS_COMP_DECORATION_MANAGER_HPP

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include "comp/window/decoration_assets.hpp"

extern "C" {
#include <wayland-server-core.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
struct wlr_xwayland_surface;
#define static
#include <wlr/types/wlr_scene.h>
#undef static
}

namespace tinexus::comp {

enum class HitTarget : uint8_t {
    None,
    TitlebarDrag,
    CloseButton,
    MinimizeButton,
    MaximizeButton,
    BorderTop,
    BorderBottom,
    BorderLeft,
    BorderRight,
    BorderTopLeft,
    BorderTopRight,
    BorderBottomLeft,
    BorderBottomRight
};

struct DecorationTheme {
    float title_bg_active[4]{0.133f, 0.129f, 0.118f, 1.0f};   // #22211E (Tinexus Dusk)
    float title_bg_inactive[4]{0.110f, 0.106f, 0.094f, 1.0f}; // #1C1B18
    float divider_active[4]{0.200f, 0.192f, 0.176f, 1.0f};    // #33312D
    float divider_inactive[4]{0.165f, 0.157f, 0.145f, 1.0f};  // #2A2825
    float border_active[4]{0.200f, 0.192f, 0.176f, 1.0f};     // #33312D
    float border_inactive[4]{0.149f, 0.145f, 0.133f, 1.0f};   // #262522
    float control_stroke[4]{0.620f, 0.608f, 0.576f, 1.0f};    // #9E9B93 (Tinexus Dusk)
    float close_fill[4]{0.973f, 0.443f, 0.443f, 1.0f};        // #F87171 (Warm Red Dusk)
    float close_border[4]{0.973f, 0.443f, 0.443f, 1.0f};
    float min_fill[4]{0.290f, 0.871f, 0.502f, 1.0f};          // #4ADE80 (Warm Green Dusk)
    float min_border[4]{0.290f, 0.871f, 0.502f, 1.0f};
    float max_fill[4]{0.980f, 0.800f, 0.082f, 1.0f};          // #FACC15 (Warm Yellow Dusk)
    float max_border[4]{0.980f, 0.800f, 0.082f, 1.0f};
    float inactive_fill[4]{0.369f, 0.361f, 0.337f, 1.0f};     // #5E5C56
    float inactive_border[4]{0.369f, 0.361f, 0.337f, 1.0f};

    static DecorationTheme preset_for_mode(bool dark_mode);
    static DecorationTheme load_from_config(const std::string& path = "");
};

struct IWindowActionHandler {
    virtual ~IWindowActionHandler() = default;
    virtual void request_move(void* wrapper) = 0;
    virtual void request_resize(void* wrapper, uint32_t edges) = 0;
    virtual void request_maximize(void* wrapper, bool maximize) = 0;
    virtual void request_minimize(void* wrapper, bool minimize) = 0;
    virtual void request_close(void* wrapper) = 0;
    [[nodiscard]] virtual bool is_window_maximized(void* wrapper) const = 0;
    virtual void on_decoration_mode_changed(struct wlr_xdg_toplevel* /*toplevel*/) {}
};

struct TinexusWindowFrame {
    struct wlr_scene_tree* frame_tree{nullptr};   // Root node under m_scene_tree_normal
    struct wlr_scene_tree* shadow_tree{nullptr};  // Dual-layer soft shadow 9-slice child tree
    struct wlr_scene_tree* client_tree{nullptr};  // Child node holding the client surface at (1, 29)

    // 8-slice drop shadow buffers around the frame box (center empty -> zero client darken leak)
    struct wlr_scene_buffer* shadow_tl{nullptr};
    struct wlr_scene_buffer* shadow_t{nullptr};
    struct wlr_scene_buffer* shadow_tr{nullptr};
    struct wlr_scene_buffer* shadow_l{nullptr};
    struct wlr_scene_buffer* shadow_r{nullptr};
    struct wlr_scene_buffer* shadow_bl{nullptr};
    struct wlr_scene_buffer* shadow_b{nullptr};
    struct wlr_scene_buffer* shadow_br{nullptr};

    // HiDPI antialiased rounded top & bottom corners + crisp titlebar/border geometry
    struct wlr_scene_buffer* corner_tl{nullptr};
    struct wlr_scene_buffer* corner_tr{nullptr};
    struct wlr_scene_buffer* corner_bl{nullptr};
    struct wlr_scene_buffer* corner_br{nullptr};
    struct wlr_scene_rect* titlebar_top_bg{nullptr};
    struct wlr_scene_rect* titlebar_bg{nullptr};
    struct wlr_scene_rect* titlebar_divider{nullptr};
    struct wlr_scene_rect* border_top{nullptr};
    struct wlr_scene_rect* border_bottom{nullptr};
    struct wlr_scene_rect* border_left{nullptr};
    struct wlr_scene_rect* border_right{nullptr};

    // Top-right geometric outline window controls (□ Maximize, ▽ Minimize, × Close)
    struct wlr_scene_tree* controls_tree{nullptr};
    struct wlr_scene_buffer* btn_close{nullptr};
    struct wlr_scene_buffer* btn_min{nullptr};
    struct wlr_scene_buffer* btn_max{nullptr};

    int32_t client_width{800};
    int32_t client_height{600};
    bool is_active{false};
    bool is_fullscreen{false};
    bool is_maximized{false};
    bool is_tiled{false};
    HitTarget hovered_control{HitTarget::None};

    void update_geometry(int32_t w, int32_t h);
    void set_active(bool active);
    void set_fullscreen(bool fullscreen);
    void set_maximized(bool maximized);
    void set_tiled(bool tiled);
    void set_hovered_control(HitTarget hovered);
    void set_visual_transform(double scale, float opacity);
    void set_visual_transform_xy(double scale_x, double scale_y, float opacity);
    void set_morph_size(int32_t target_cw, int32_t target_ch, float opacity);
    void refresh_visual_buffers();
    [[nodiscard]] HitTarget hit_test(double local_x, double local_y) const;
};

class TinexusDecorationManager {
public:
    static TinexusDecorationManager& instance() noexcept;

    bool init(struct wl_display* display, IWindowActionHandler* action_handler, struct wlr_scene_tree* scene_tree_normal);
    void shutdown();

    [[nodiscard]] const DecorationTheme& theme() const noexcept { return m_theme; }
    [[nodiscard]] const DecorationAssetCache& assets() const noexcept { return m_assets; }
    void set_theme(const DecorationTheme& theme);
    void load_theme(const std::string& path = "");

    // Policy check: true for native first-party Tinexus apps (always CSD).
    static bool is_native_csd_app(const char* app_id) noexcept;
    // Policy check: true for external browsers that default to CSD unless they
    // explicitly request SERVER_SIDE via zxdg_toplevel_decoration_v1.
    static bool is_default_csd_browser(const char* app_id) noexcept;

    // Decoration negotiation queries
    [[nodiscard]] bool client_wants_csd(struct wlr_xdg_toplevel* toplevel) const;
    [[nodiscard]] bool client_wants_ssd(struct wlr_xdg_toplevel* toplevel) const;
    void apply_pending_decoration_mode(struct wlr_xdg_toplevel* toplevel);

    // Frame lifecycle (Native Wayland toplevels)
    TinexusWindowFrame* create_frame(struct wlr_xdg_toplevel* toplevel, struct wlr_scene_tree* parent = nullptr);
    void destroy_frame(struct wlr_xdg_toplevel* toplevel);
    [[nodiscard]] TinexusWindowFrame* get_frame(struct wlr_xdg_toplevel* toplevel) const;

    // Frame lifecycle (XWayland surfaces)
    TinexusWindowFrame* create_xwayland_frame(struct wlr_xwayland_surface* xsurface, struct wlr_scene_tree* parent = nullptr);
    void destroy_xwayland_frame(struct wlr_xwayland_surface* xsurface);
    [[nodiscard]] TinexusWindowFrame* get_xwayland_frame(struct wlr_xwayland_surface* xsurface) const;
    void set_xwayland_active(struct wlr_xwayland_surface* xsurface, bool active);
    void update_xwayland_geometry(struct wlr_xwayland_surface* xsurface, int32_t w, int32_t h);

    // Handle cursor button / motion on frame (resolves exact frame from node ancestry)
    bool handle_cursor_button(struct wlr_scene_node* node, double cursor_x, double cursor_y,
                              uint32_t button, uint32_t state, void* wrapper);
    HitTarget handle_cursor_motion(struct wlr_scene_node* node, double cursor_x, double cursor_y);

    // Focus state updates
    void set_toplevel_active(struct wlr_xdg_toplevel* toplevel, bool active);

    // Fullscreen / maximized / tiled state updates
    void set_toplevel_fullscreen(struct wlr_xdg_toplevel* toplevel, bool fullscreen);
    void set_toplevel_maximized(struct wlr_xdg_toplevel* toplevel, bool maximized);
    void set_toplevel_tiled(struct wlr_xdg_toplevel* toplevel, bool tiled);

    // Geometry updates from commit
    void update_toplevel_geometry(struct wlr_xdg_toplevel* toplevel, int32_t w, int32_t h);

private:
    TinexusDecorationManager() = default;
    ~TinexusDecorationManager() = default;

    TinexusWindowFrame* find_frame_from_node(struct wlr_scene_node* node) const;
    TinexusWindowFrame* create_frame_impl(void* window_key, struct wlr_scene_tree* parent, const char* label);
    void destroy_frame_impl(void* window_key);
    [[nodiscard]] TinexusWindowFrame* get_frame_impl(void* window_key) const;

    struct DecorationContext;

    static enum wlr_xdg_toplevel_decoration_v1_mode resolve_decoration_mode(
        struct wlr_xdg_toplevel_decoration_v1* decoration) noexcept;
    static void apply_decoration_context(DecorationContext* ctx);
    static void handle_new_toplevel_decoration(struct wl_listener* listener, void* data);
    static void handle_decoration_request_mode(struct wl_listener* listener, void* data);
    static void handle_decoration_surface_commit(struct wl_listener* listener, void* data);
    static void handle_decoration_destroy(struct wl_listener* listener, void* data);

    struct DecorationContext {
        struct wlr_xdg_toplevel_decoration_v1* decoration{nullptr};
        struct wl_listener request_mode{};
        struct wl_listener surface_commit{};
        struct wl_listener destroy{};
        TinexusDecorationManager* manager{nullptr};
        enum wlr_xdg_toplevel_decoration_v1_mode pending_mode{
            WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE};
        bool has_pending_mode{false};
    };

    struct wl_display* m_display{nullptr};
    IWindowActionHandler* m_action_handler{nullptr};
    struct wlr_scene_tree* m_scene_tree_normal{nullptr};
    struct wlr_xdg_decoration_manager_v1* m_manager_v1{nullptr};
    struct wl_listener m_new_decoration_listener{};

    std::unordered_map<void*, std::unique_ptr<TinexusWindowFrame>> m_frames;
    std::vector<std::unique_ptr<DecorationContext>> m_contexts;
    DecorationTheme m_theme;
    DecorationAssetCache m_assets;
    TinexusWindowFrame* m_hovered_frame{nullptr};

    // Double-click detection on titlebar
    uint32_t m_last_click_time{0};
    void* m_last_click_wrapper{nullptr};
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_DECORATION_MANAGER_HPP
