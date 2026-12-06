// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_DECORATION_ASSETS_HPP
#define TINEXUS_COMP_DECORATION_ASSETS_HPP

#include <cstdint>
#include <vector>

extern "C" {
struct wlr_buffer;
}

namespace tinexus::comp {

struct DecorationTheme;

/**
 * Baked, reference-counted HiDPI RGBA asset cache shared across all
 * server-side decorated windows. Generates 2x supersampled ARGB8888 buffers
 * backing both GLES2 and Pixman scene-graph rendering paths identically.
 */
class DecorationAssetCache {
public:
    static constexpr int32_t kAssetScale = 2;
    static constexpr int32_t kCornerRadius = 11;
    static constexpr int32_t kTitlebarHeight = 28;
    static constexpr int32_t kControlWidth = 24;
    static constexpr int32_t kControlHeight = 20;
    static constexpr int32_t kControlGap = 4;
    static constexpr int32_t kControlMarginRight = 10;
    static constexpr int32_t kControlTop = 4;
    static constexpr int32_t kControlStripWidth = kControlWidth * 3 + kControlGap * 2;

    // 9-slice shadow geometry in logical coordinates around [0..total_w, 0..total_h]
    static constexpr int32_t kShadowSide = 32;
    static constexpr int32_t kShadowTop = 22;
    static constexpr int32_t kShadowBottom = 42;
    static constexpr int32_t kShadowInset = 36;
    static constexpr int32_t kShadowEdgeDepth = 2; // extends 2px under 1px frame border

    struct ShadowSlices {
        struct wlr_buffer* tl{nullptr};
        struct wlr_buffer* t{nullptr};
        struct wlr_buffer* tr{nullptr};
        struct wlr_buffer* l{nullptr};
        struct wlr_buffer* r{nullptr};
        struct wlr_buffer* bl{nullptr};
        struct wlr_buffer* b{nullptr};
        struct wlr_buffer* br{nullptr};
    };

    DecorationAssetCache() = default;
    ~DecorationAssetCache();

    DecorationAssetCache(const DecorationAssetCache&) = delete;
    DecorationAssetCache& operator=(const DecorationAssetCache&) = delete;

    void rebuild(const DecorationTheme& theme);
    void release();

    [[nodiscard]] bool is_ready() const noexcept { return m_ready; }

    [[nodiscard]] const ShadowSlices& shadow(bool active) const noexcept {
        return active ? m_shadow_active : m_shadow_inactive;
    }

    [[nodiscard]] struct wlr_buffer* corner_tl(bool active) const noexcept {
        return active ? m_corner_tl_active : m_corner_tl_inactive;
    }
    [[nodiscard]] struct wlr_buffer* corner_tr(bool active) const noexcept {
        return active ? m_corner_tr_active : m_corner_tr_inactive;
    }
    [[nodiscard]] struct wlr_buffer* corner_bl(bool active) const noexcept {
        return active ? m_corner_bl_active : m_corner_bl_inactive;
    }
    [[nodiscard]] struct wlr_buffer* corner_br(bool active) const noexcept {
        return active ? m_corner_br_active : m_corner_br_inactive;
    }

    enum class ButtonKind : uint8_t { Close, Minimize, Maximize };

    [[nodiscard]] struct wlr_buffer* control_button(ButtonKind kind, bool active, bool hovered) const noexcept;

private:
    bool m_ready{false};

    ShadowSlices m_shadow_active;
    ShadowSlices m_shadow_inactive;

    struct wlr_buffer* m_corner_tl_active{nullptr};
    struct wlr_buffer* m_corner_tr_active{nullptr};
    struct wlr_buffer* m_corner_bl_active{nullptr};
    struct wlr_buffer* m_corner_br_active{nullptr};
    struct wlr_buffer* m_corner_tl_inactive{nullptr};
    struct wlr_buffer* m_corner_tr_inactive{nullptr};
    struct wlr_buffer* m_corner_bl_inactive{nullptr};
    struct wlr_buffer* m_corner_br_inactive{nullptr};

    struct wlr_buffer* m_close_active{nullptr};
    struct wlr_buffer* m_close_hover{nullptr};
    struct wlr_buffer* m_close_inactive{nullptr};
    struct wlr_buffer* m_min_active{nullptr};
    struct wlr_buffer* m_min_hover{nullptr};
    struct wlr_buffer* m_min_inactive{nullptr};
    struct wlr_buffer* m_max_active{nullptr};
    struct wlr_buffer* m_max_hover{nullptr};
    struct wlr_buffer* m_max_inactive{nullptr};
};

/**
 * Wraps a caller-provided ARGB8888 pixel buffer (row-major, width * height uint32_t)
 * in a reference-counted wlr_buffer for zero-copy wlr_scene_buffer submission.
 */
struct wlr_buffer* create_argb_buffer(int32_t width, int32_t height, std::vector<uint32_t>&& pixels);

} // namespace tinexus::comp

#endif // TINEXUS_COMP_DECORATION_ASSETS_HPP
