// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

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

} // namespace tinexus::comp
