// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_DIFFUSION_GL_WARP_HPP
#define TINEXUS_COMP_DIFFUSION_GL_WARP_HPP

#include "comp/animation/diffusion_geometry.hpp"
#include <cstdint>

struct wlr_renderer;
struct wlr_buffer;
struct wlr_texture;

namespace tinexus::comp {

class DiffusionGlWarpRenderer {
public:
    DiffusionGlWarpRenderer() = default;
    ~DiffusionGlWarpRenderer();

    DiffusionGlWarpRenderer(const DiffusionGlWarpRenderer&) = delete;
    DiffusionGlWarpRenderer& operator=(const DiffusionGlWarpRenderer&) = delete;

    bool init(struct wlr_renderer* renderer) noexcept;
    void shutdown() noexcept;

    [[nodiscard]] bool is_ready() const noexcept { return m_ready; }

    bool render(struct wlr_renderer* renderer,
                struct wlr_texture* snapshot_tex,
                struct wlr_buffer* dst_buffer,
                const DiffusionMeshParams& params,
                double scale) noexcept;

private:
    struct wlr_renderer* m_renderer{nullptr};
    void* m_egl_display{nullptr};
    void* m_egl_context{nullptr};
    uint32_t m_prog_2d{0};
    uint32_t m_prog_oes{0};
    bool m_has_oes{false};
    bool m_ready{false};
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_DIFFUSION_GL_WARP_HPP
