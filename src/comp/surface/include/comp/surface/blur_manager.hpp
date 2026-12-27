// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// blur_manager.hpp — Wayland Blur Protocol + GLES2 Dual-Kawase Pipeline
// Ref: org-kde-kwin-blur.xml & docs/05_UI_UX_GUIDELINES.md §6.1
// ============================================================================
#ifndef TINEXUS_COMP_BLUR_MANAGER_HPP
#define TINEXUS_COMP_BLUR_MANAGER_HPP

#include <cstdint>
#include <memory>
#include <pixman.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern "C" {
#include <wayland-server-core.h>
}

struct wlr_buffer;
struct wlr_output;
struct wlr_renderer;
struct wlr_surface;
struct wl_display;
struct wl_resource;
struct wl_listener;

namespace tinexus::comp {

struct BlurConfig {
    int radius{24};
    uint32_t tint{0x1A1917D1}; // Tinexus Dusk translucent glass tint (rgba(26,25,23,0.82))
    float vibrancy{1.25f};     // Saturation vibrancy boost in upsample composite

    static BlurConfig load_from_config(const std::string& path = "");
};

struct BlurTargetBox {
    int32_t x{0};
    int32_t y{0};
    int32_t width{0};
    int32_t height{0};
    float corner_radius{0.0f};
    float tint_rgba[4]{0.102f, 0.098f, 0.090f, 0.82f};
    float vibrancy{1.25f};
    float opacity{1.0f};
    int32_t radius{24};
    bool is_snap_preview{false};
};

struct BlurSurfaceState {
    struct wlr_surface* surface{nullptr};
    pixman_region32_t region;
    bool has_custom_region{false};
    int radius{24};
    uint32_t tint{0x1A1917D1};
    float corner_radius{0.0f};
    struct wl_listener destroy_listener{};
};

class BlurManager {
public:
    static BlurManager& instance();

    bool initialize(struct wl_display* display);
    void shutdown();

    [[nodiscard]] const BlurConfig& config() const noexcept { return m_config; }
    void set_config(const BlurConfig& config);
    void load_config(const std::string& path = "");
    void apply_appearance_mode(bool dark_mode);

    // Protocol handlers
    void register_surface_blur(struct wlr_surface* surface, struct wl_resource* blur_resource);
    void set_surface_blur_region(struct wlr_surface* surface, struct wl_resource* region_resource);
    void set_surface_corner_radius(struct wlr_surface* surface, float corner_radius);
    void commit_surface_blur(struct wlr_surface* surface);
    void unregister_surface_blur(struct wlr_surface* surface, bool explicit_unset = false);

    // Queries
    bool is_surface_blurred(struct wlr_surface* surface) const;
    bool is_surface_explicitly_unset(struct wlr_surface* surface) const;
    const BlurSurfaceState* get_surface_state(struct wlr_surface* surface) const;
    bool is_namespace_blurred(const std::string& ns) const;

    // ── GLES2 Dual-Kawase Offscreen Pipeline (Slice C) ───────────────────────
    bool init_gl(struct wlr_renderer* renderer);
    [[nodiscard]] bool is_gles2_ready() const noexcept;
    void release_output_resources(struct wlr_output* output);
    void invalidate_output(struct wlr_output* output);
    void invalidate_all();

    // Expands backdrop damage by blur kernel radius (~24px) where it touches active blur boxes.
    static void expand_damage_near_blur(const pixman_region32_t* damage,
                                        const std::vector<BlurTargetBox>& targets,
                                        int32_t blur_pad_px,
                                        pixman_region32_t* out_expanded_damage,
                                        bool* out_intersects_blur);

    // Runs Dual-Kawase downsample + upsample FBO ping-pong pyramid only when needed.
    bool prepare_output_blur(struct wlr_output* output,
                             struct wlr_renderer* renderer,
                             struct wlr_buffer* backdrop_buffer,
                             bool backdrop_near_blur_dirty,
                             const std::vector<BlurTargetBox>& targets);

    // Composites blurred, vibrancy-boosted, dithered, SDF-clipped backdrop into dst_buffer FBO.
    bool composite_output_blur(struct wlr_output* output,
                               struct wlr_renderer* renderer,
                               struct wlr_buffer* dst_buffer,
                               const std::vector<BlurTargetBox>& targets);

    struct PreviewQuadItem {
        uint32_t tex_id{0};
        uint32_t tex_target{0}; // GL_TEXTURE_2D or GL_TEXTURE_EXTERNAL_OES
        float    dst_x{0.0f};
        float    dst_y{0.0f};
        float    dst_w{0.0f};
        float    dst_h{0.0f};
        float    uv_u0{0.0f};
        float    uv_v0{0.0f};
        float    uv_u1{1.0f};
        float    uv_v1{1.0f};
        int32_t  clip_x{0};
        int32_t  clip_y{0};
        int32_t  clip_w{0};
        int32_t  clip_h{0};
        float    sdf_rect_x{0.0f};
        float    sdf_rect_y{0.0f};
        float    sdf_rect_w{0.0f};
        float    sdf_rect_h{0.0f};
        float    corner_radius{0.0f};
        float    top_corner_radius{-1.0f}; // < 0 means match corner_radius; 0 = square top seam
        float    opacity{1.0f};
        float    src_w{0.0f}; // Source buffer/region width for adaptive downscale filter
        float    src_h{0.0f}; // Source buffer/region height for adaptive downscale filter
        bool     high_quality_filter{true};
        bool     force_opaque{false};
        bool     invert_y{false};
        bool     is_solid_color{false};
        float    solid_color[4]{0.0f, 0.0f, 0.0f, 1.0f}; // Premultiplied RGBA
    };

    // Runtime check for software GL rasterizers (llvmpipe, softpipe, swrast, swiftshader)
    // and virtualized GPUs (virgl, svga, llvmpipe) that benefit from lighter filtering.
    [[nodiscard]] bool is_software_gl() const noexcept;
    [[nodiscard]] bool is_virtual_gl() const noexcept;
    [[nodiscard]] std::string gl_renderer_string() const;

    // Draws live window surface textures with SDF rounded-rect clipping & scissor bounds.
    bool composite_preview_quads(struct wlr_renderer* renderer,
                                 struct wlr_buffer* dst_buffer,
                                 const std::vector<PreviewQuadItem>& items);

    // Applies multiplicative Planckian color temperature attenuation directly on dst_buffer FBO.
    bool apply_color_temperature(struct wlr_output* output,
                                 struct wlr_renderer* renderer,
                                 struct wlr_buffer* dst_buffer,
                                 float g_gain,
                                 float b_gain);

    // Diagnostic telemetry for resource leak verification
    [[nodiscard]] size_t active_gpu_output_count() const noexcept;

private:
    BlurManager();
    ~BlurManager();

    BlurManager(const BlurManager&) = delete;
    BlurManager& operator=(const BlurManager&) = delete;

    struct GLImpl;
    std::unique_ptr<GLImpl> m_gl;

    struct wl_global* m_global{nullptr};
    struct wl_display* m_display{nullptr};

    BlurConfig m_config;
    std::unordered_map<struct wlr_surface*, std::unique_ptr<BlurSurfaceState>> m_surfaces;
    std::unordered_set<struct wlr_surface*> m_explicitly_unset;
    std::unordered_set<std::string> m_blurred_namespaces{
        "topbar", "tinexus-shell", "tinexus-panel", "tinexus-alttab",
        "launcher", "tinexus-launcher",
        "dock", "tinexus-dock", "dock-menu", "dock-stacks",
        "notifications", "tinexus-notifications",
        "tinexus-desktop-menu"
    };
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_BLUR_MANAGER_HPP
