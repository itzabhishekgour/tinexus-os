// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"
#include "comp/output/output_frame_state.hpp"

namespace tinexus::comp {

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
        if (!output_layout_needs_move(m_output_layout, o, x, y)) {
            return;
        }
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

bool WlrootsBackend::trigger_session_lock_if_enabled() noexcept {
        if (!m_lock_on_sleep || m_greeter_mode || is_locked()) {
            return true;
        }
        log::info("[Power] Locking session before blank/sleep");
        request_lock();
        return is_locked();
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
            if (err.name && std::strcmp(err.name, "org.freedesktop.login1.OperationInProgress") == 0) {
                log::debug("[Power] logind Suspend already in progress: {}",
                           err.message ? err.message : std::strerror(-r));
            } else {
                log::warn("[Power] logind Suspend failed: {}", err.message ? err.message : std::strerror(-r));
            }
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
            if (!self->trigger_session_lock_if_enabled()) {
                log::error("[Power] Refusing idle suspend because compositor failed to confirm locked state");
                self->m_sleep_triggered = false;
            } else {
                request_logind_suspend();
            }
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
                        log::info("[Power] Laptop lid closed — ensuring session lock before logind suspends");
                        if (!w->backend->trigger_session_lock_if_enabled()) {
                            log::error("[Power] Failed to confirm locked state on lid close");
                        }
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

} // namespace tinexus::comp
