// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_ANIMATION_MANAGER_HPP
#define TINEXUS_COMP_ANIMATION_MANAGER_HPP

#include "comp/animation/animation.hpp"
#include "comp/window/window_state.hpp"
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <functional>
#include <cmath>

namespace tinexus::comp {

enum class WindowAnimationType : uint8_t {
    None,
    Open,
    OpenDiffusion,
    Close,
    CloseDiffusion,
    Minimize,
    MinimizeDiffusion,
    Restore,
    RestoreDiffusion,
    Maximize,
    Unmaximize,
    Snap,
    FocusTransition
};

inline const char* to_string(WindowAnimationType type) noexcept {
    switch (type) {
        case WindowAnimationType::None: return "None";
        case WindowAnimationType::Open: return "Open";
        case WindowAnimationType::OpenDiffusion: return "OpenDiffusion";
        case WindowAnimationType::Close: return "Close";
        case WindowAnimationType::CloseDiffusion: return "CloseDiffusion";
        case WindowAnimationType::Minimize: return "Minimize";
        case WindowAnimationType::MinimizeDiffusion: return "MinimizeDiffusion";
        case WindowAnimationType::Restore: return "Restore";
        case WindowAnimationType::RestoreDiffusion: return "RestoreDiffusion";
        case WindowAnimationType::Maximize: return "Maximize";
        case WindowAnimationType::Unmaximize: return "Unmaximize";
        case WindowAnimationType::Snap: return "Snap";
        case WindowAnimationType::FocusTransition: return "FocusTransition";
    }
    return "Unknown";
}

struct WindowAnimation {
    uint64_t window_id{0};
    void* target_handle{nullptr};
    WindowAnimationType type{WindowAnimationType::None};
    AnimationCurve curve{AnimationCurve::EaseDecelerate};

    double elapsed_sec{0.0};
    double duration_sec{0.150}; // 150ms default snappy desktop transition

    // Geometry interpolation
    WindowBox start_geom{};
    WindowBox target_geom{};
    WindowBox current_geom{};

    // Opacity
    double start_opacity{1.0};
    double target_opacity{1.0};
    double current_opacity{1.0};

    // Scale
    double start_scale{1.0};
    double target_scale{1.0};
    double current_scale{1.0};

    // Physical Spring Mode (Slice D): uses damped harmonic SpringState when true
    bool use_spring{false};
    double spring_stiffness{420.0};
    double spring_damping{39.5};
    double initial_velocity{0.0};
    SpringState spring_progress{};

    // Monotonic clock anchoring: when true, t is measured from the first tick's
    // steady_clock timestamp so a large initial dt after idle never skips frames.
    bool use_monotonic_clock{false};
    bool monotonic_started{false};
    std::chrono::steady_clock::time_point monotonic_start_time{};

    // Callbacks
    std::function<void(const WindowAnimation&)> on_step;
    std::function<void(const WindowAnimation&)> on_complete;
    std::function<void(const WindowAnimation&)> on_cancel;

    bool finished{false};
};

class AnimationManager {
public:
    static AnimationManager& instance() noexcept;

    AnimationManager() = default;
    ~AnimationManager() = default;

    AnimationManager(const AnimationManager&) = delete;
    AnimationManager& operator=(const AnimationManager&) = delete;

    void set_frame_scheduler(std::function<void()> schedule_frame) noexcept {
        m_schedule_frame = std::move(schedule_frame);
    }

    void start_animation(WindowAnimation anim);
    void cancel_animation(uint64_t window_id) noexcept;
    void cancel_all() noexcept;

    [[nodiscard]] bool has_active_animations() const noexcept {
        return !m_active_animations.empty();
    }

    [[nodiscard]] size_t active_animation_count() const noexcept {
        return m_active_animations.size();
    }

    [[nodiscard]] bool has_animation(uint64_t window_id) const noexcept {
        return m_active_animations.find(window_id) != m_active_animations.end();
    }

    const WindowAnimation* get_animation(uint64_t window_id) const noexcept;

    void tick(double dt);

    static double interpolate(double t, AnimationCurve curve) noexcept;

private:
    std::unordered_map<uint64_t, WindowAnimation> m_active_animations;
    std::function<void()> m_schedule_frame;
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_ANIMATION_MANAGER_HPP
