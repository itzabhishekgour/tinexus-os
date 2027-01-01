// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"
#include "comp/output/output_frame_state.hpp"
#include "common/AtomicFile.hpp"
#include <cstring>
#include <systemd/sd-bus.h>
#include <thread>

namespace tinexus::comp {

namespace {

void send_plain_desktop_notification_async(std::string summary, std::string body) {
    // Run on a detached worker thread with value copies so the compositor render
    // thread is never blocked and shutdown cannot race with `this`.
    std::thread([summary = std::move(summary), body = std::move(body)]() {
        sd_bus* bus = nullptr;
        if (sd_bus_open_user(&bus) < 0 || !bus) {
            return;
        }
        sd_bus_message* msg = nullptr;
        sd_bus_error err = SD_BUS_ERROR_NULL;
        int r = sd_bus_message_new_method_call(
            bus, &msg,
            "org.freedesktop.Notifications",
            "/org/freedesktop/Notifications",
            "org.freedesktop.Notifications",
            "Notify");
        if (r >= 0 && msg) {
            r = sd_bus_message_append(
                msg, "susss",
                "Tinexus",
                static_cast<uint32_t>(0),
                "video-display-symbolic",
                summary.c_str(),
                body.c_str());
        }
        // Empty actions array (no action buttons) and empty hints dict.
        if (r >= 0 && msg) r = sd_bus_message_open_container(msg, 'a', "s");
        if (r >= 0 && msg) r = sd_bus_message_close_container(msg);
        if (r >= 0 && msg) r = sd_bus_message_open_container(msg, 'a', "{sv}");
        if (r >= 0 && msg) r = sd_bus_message_close_container(msg);
        if (r >= 0 && msg) r = sd_bus_message_append(msg, "i", static_cast<int32_t>(-1));
        if (r >= 0 && msg) {
            r = sd_bus_call(bus, msg, 2000000ULL, &err, nullptr);
            if (r < 0) {
                log::debug("[DisplayConfig] Plain notification not delivered: {}",
                           err.message ? err.message : std::strerror(-r));
            }
        }
        sd_bus_error_free(&err);
        if (msg) sd_bus_message_unref(msg);
        sd_bus_unref(bus);
    }).detach();
}

} // namespace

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
        size_t non_mirrored_enabled = 0;
        for (const auto& o : m_outputs) {
            if (o && o->get_wlr_output() && o->get_wlr_output()->enabled && !o->mirror_source()) {
                ++non_mirrored_enabled;
            }
        }
        WorkspaceManager::instance().set_instant_switch(non_mirrored_enabled > 1);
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
                std::ostringstream out;
                std::vector<std::string> connected_ids;
                connected_ids.reserve(m_outputs.size());
                for (const auto& o_ptr : m_outputs) {
                    if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                    struct wlr_output* o = o_ptr->get_wlr_output();
                    connected_ids.push_back(DisplayConfigStore::make_stable_id(
                        o->make ? o->make : "",
                        o->model ? o->model : "",
                        o->serial ? o->serial : "",
                        o->name ? o->name : ""));
                }
                for (const auto& o_ptr : m_outputs) {
                    if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                    struct wlr_output* o = o_ptr->get_wlr_output();
                    const std::string conn_str = o->name ? o->name : "";
                    const std::string out_id = DisplayConfigStore::make_stable_id(
                        o->make ? o->make : "",
                        o->model ? o->model : "",
                        o->serial ? o->serial : "",
                        conn_str);
                    const OutputProfileEntry* saved_entry =
                        m_display_store.find_output_entry(out_id, conn_str, connected_ids);
                    const auto resolved = resolve_output_telemetry_mode(
                        o,
                        saved_entry ? saved_entry->width : 0,
                        saved_entry ? saved_entry->height : 0,
                        saved_entry ? saved_entry->refresh_mhz : 0);
                    int32_t cur_w = resolved.width;
                    int32_t cur_h = resolved.height;
                    int32_t cur_mhz = resolved.refresh_mhz;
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
                std::string write_err;
                if (!tinexus::common::write_file_atomic_locked(path, out.str(), &write_err, 0644)) {
                    log::warn("[DisplayTelemetry] Failed to atomically write '{}': {}", path, write_err);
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

                if (m_projection_mode == 0 && m_outputs.size() >= 2) {
                    if (!m_has_custom_positions) {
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
                    } else {
                        enforce_non_overlapping_extend_outputs(true);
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

std::unordered_map<struct wlr_output*, struct wlr_box> WlrootsBackend::snapshot_output_boxes() const {
        std::unordered_map<struct wlr_output*, struct wlr_box> boxes;
        if (!m_output_layout) return boxes;
        for (const auto& o_ptr : m_outputs) {
            if (!o_ptr || !o_ptr->get_wlr_output()) continue;
            struct wlr_output* o = o_ptr->get_wlr_output();
            if (!wlr_output_layout_get(m_output_layout, o)) continue;
            struct wlr_box box{};
            wlr_output_layout_get_box(m_output_layout, o, &box);
            boxes[o] = box;
        }
        return boxes;
    }

void WlrootsBackend::sync_windows_after_layout_change(
    const std::unordered_map<struct wlr_output*, struct wlr_box>& old_boxes,
    struct wlr_output* fallback,
    bool mirror_rehome_to_primary,
    struct wlr_output* dead_output) {
        if (!m_output_layout) return;

        auto find_old_output_for_point = [&](int32_t px, int32_t py) -> struct wlr_output* {
            for (const auto& [out, box] : old_boxes) {
                if (px >= box.x && px < box.x + box.width &&
                    py >= box.y && py < box.y + box.height) {
                    return out;
                }
            }
            return nullptr;
        };

        auto is_live_in_layout = [&](struct wlr_output* o) -> bool {
            return o && o != dead_output && o->enabled &&
                   wlr_output_layout_get(m_output_layout, o) != nullptr;
        };

        auto clamp_restore_box = [](int32_t rx, int32_t ry, int32_t rw, int32_t rh,
                                    const WorkArea& wa) -> WindowBox {
            if (wa.width <= 0 || wa.height <= 0) {
                return WindowBox{rx, ry, rw, rh};
            }
            const int32_t eff_w = rw > 0 ? rw : 800;
            const int32_t eff_h = rh > 0 ? rh : 600;
            const int32_t nx = std::clamp(rx, wa.x, wa.x + std::max(0, wa.width - eff_w));
            const int32_t ny = std::clamp(ry, wa.y, wa.y + std::max(0, wa.height - eff_h));
            return WindowBox{nx, ny, eff_w, eff_h};
        };

        auto is_point_on_live_output = [&](int32_t px, int32_t py) -> bool {
            struct wlr_output* hit = wlr_output_layout_output_at(m_output_layout, px, py);
            return is_live_in_layout(hit);
        };

        const WorkArea fb_wa = fallback ? get_output_work_area(fallback) : WorkArea{};
        const OutputGeometry fb_geom = fallback ? get_output_geometry(fallback) : OutputGeometry{};
        const WindowBox fb_full = fb_geom.full_box();

        // 1. XDG toplevels (Normal, Maximized, Fullscreen, Minimized + saved restore geometry)
        for (auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
            const bool is_min = (top->state_machine.state() == WindowState::Minimized);
            const int32_t cur_w = std::max(100, top->toplevel->base->current.geometry.width > 0
                                                    ? top->toplevel->base->current.geometry.width
                                                    : (top->saved_width > 0 ? top->saved_width : 800));
            const int32_t cur_h = std::max(100, top->toplevel->base->current.geometry.height > 0
                                                    ? top->toplevel->base->current.geometry.height
                                                    : (top->saved_height > 0 ? top->saved_height : 600));
            const int32_t ref_x = is_min ? top->saved_x : top->scene_tree->node.x;
            const int32_t ref_y = is_min ? top->saved_y : top->scene_tree->node.y;

            auto* assigned = static_cast<struct wlr_output*>(top->state_machine.geometry().assigned_output);
            if (!assigned || old_boxes.find(assigned) == old_boxes.end()) {
                if (struct wlr_output* from_old = find_old_output_for_point(ref_x + cur_w / 2, ref_y + cur_h / 2)) {
                    assigned = from_old;
                } else if (struct wlr_output* from_old_tl = find_old_output_for_point(ref_x + 16, ref_y + 16)) {
                    assigned = from_old_tl;
                }
            }

            // Step A: If the window's output moved, shift active + saved restore geometry by the same offset.
            if (is_live_in_layout(assigned)) {
                if (auto it = old_boxes.find(assigned); it != old_boxes.end()) {
                    struct wlr_box new_box{};
                    wlr_output_layout_get_box(m_output_layout, assigned, &new_box);
                    const int32_t dx = new_box.x - it->second.x;
                    const int32_t dy = new_box.y - it->second.y;
                    if (dx != 0 || dy != 0) {
                        wlr_scene_node_set_position(&top->scene_tree->node,
                                                    top->scene_tree->node.x + dx,
                                                    top->scene_tree->node.y + dy);
                        top->saved_x += dx;
                        top->saved_y += dy;
                        top->state_machine.shift_geometry(dx, dy);
                    }
                }
            }

            // Step B: Rehome if orphaned, forced by Mirror mode, or still outside every live output.
            const int32_t chk_x = is_min ? top->saved_x : top->scene_tree->node.x;
            const int32_t chk_y = is_min ? top->saved_y : top->scene_tree->node.y;
            const bool inside_any = is_point_on_live_output(chk_x + cur_w / 2, chk_y + cur_h / 2) ||
                                    is_point_on_live_output(chk_x + 16, chk_y + 16);
            const bool needs_rehome = !is_live_in_layout(assigned) ||
                                      (mirror_rehome_to_primary && fallback && assigned != fallback) ||
                                      !inside_any;
            if (!needs_rehome || !fallback) continue;

            set_wrapper_assigned_output(top.get(), fallback);
            if (top->is_fullscreen) {
                const WindowBox rbox = clamp_restore_box(
                    top->saved_x, top->saved_y, top->saved_width, top->saved_height, fb_wa);
                top->saved_x = rbox.x;
                top->saved_y = rbox.y;
                top->state_machine.set_normal_geometry(rbox);
                top->state_machine.set_current_geometry(fb_full);
                wlr_scene_node_set_position(&top->scene_tree->node, fb_full.x, fb_full.y);
                if (is_xdg_surface_initialized(top->toplevel->base)) {
                    wlr_xdg_toplevel_set_size(top->toplevel, std::max(0, fb_full.width), std::max(0, fb_full.height));
                    wlr_xdg_surface_schedule_configure(top->toplevel->base);
                }
            } else if (top->is_maximized) {
                const WindowBox rbox = clamp_restore_box(
                    top->saved_x, top->saved_y, top->saved_width, top->saved_height, fb_wa);
                top->saved_x = rbox.x;
                top->saved_y = rbox.y;
                top->state_machine.set_normal_geometry(rbox);
                wlr_scene_node_set_position(&top->scene_tree->node, fb_wa.x, fb_wa.y);
                if (is_xdg_surface_initialized(top->toplevel->base)) {
                    wlr_xdg_toplevel_set_size(top->toplevel, std::max(0, fb_wa.width), std::max(0, fb_wa.height));
                    wlr_xdg_surface_schedule_configure(top->toplevel->base);
                }
                top->state_machine.update_work_area(fb_wa);
            } else if (is_min) {
                const WindowBox rbox = clamp_restore_box(
                    top->saved_x, top->saved_y, top->saved_width, top->saved_height, fb_wa);
                top->saved_x = rbox.x;
                top->saved_y = rbox.y;
                top->state_machine.set_normal_geometry(rbox);
                top->state_machine.set_current_geometry(rbox);
                wlr_scene_node_set_position(&top->scene_tree->node, rbox.x, rbox.y);
            } else if (fb_wa.width > 0 && fb_wa.height > 0) {
                const WindowBox cbox = clamp_restore_box(
                    top->scene_tree->node.x, top->scene_tree->node.y, cur_w, cur_h, fb_wa);
                wlr_scene_node_set_position(&top->scene_tree->node, cbox.x, cbox.y);
                top->saved_x = cbox.x;
                top->saved_y = cbox.y;
                top->state_machine.update_floating_geometry(cbox.x, cbox.y, cur_w, cur_h);
            }
            if (top->toplevel->base->surface) {
                wlr_fractional_scale_v1_notify_scale(top->toplevel->base->surface, fallback->scale);
            }
        }

        // 2. XWayland surfaces (Normal, Maximized, Fullscreen, Minimized + saved restore geometry)
        for (auto& xw : m_xwayland_surfaces) {
            if (!xw || !xw->xsurface || !xw->scene_tree) continue;
            const bool is_min = (xw->state_machine.state() == WindowState::Minimized);
            const int32_t cur_w = xw->xsurface->width > 0 ? xw->xsurface->width : (xw->saved_width > 0 ? xw->saved_width : 800);
            const int32_t cur_h = xw->xsurface->height > 0 ? xw->xsurface->height : (xw->saved_height > 0 ? xw->saved_height : 600);
            const int32_t ref_x = is_min ? xw->saved_x : xw->scene_tree->node.x;
            const int32_t ref_y = is_min ? xw->saved_y : xw->scene_tree->node.y;

            auto* assigned = static_cast<struct wlr_output*>(xw->state_machine.geometry().assigned_output);
            if (!assigned || old_boxes.find(assigned) == old_boxes.end()) {
                if (struct wlr_output* from_old = find_old_output_for_point(ref_x + cur_w / 2, ref_y + cur_h / 2)) {
                    assigned = from_old;
                } else if (struct wlr_output* from_old_tl = find_old_output_for_point(ref_x + 16, ref_y + 16)) {
                    assigned = from_old_tl;
                }
            }

            if (is_live_in_layout(assigned)) {
                if (auto it = old_boxes.find(assigned); it != old_boxes.end()) {
                    struct wlr_box new_box{};
                    wlr_output_layout_get_box(m_output_layout, assigned, &new_box);
                    const int32_t dx = new_box.x - it->second.x;
                    const int32_t dy = new_box.y - it->second.y;
                    if (dx != 0 || dy != 0) {
                        const int32_t nx = xw->scene_tree->node.x + dx;
                        const int32_t ny = xw->scene_tree->node.y + dy;
                        wlr_scene_node_set_position(&xw->scene_tree->node, nx, ny);
                        xw->saved_x += dx;
                        xw->saved_y += dy;
                        xw->state_machine.shift_geometry(dx, dy);
                        if (!is_min) {
                            wlr_xwayland_surface_configure(xw->xsurface, nx, ny, cur_w, cur_h);
                        }
                    }
                }
            }

            const int32_t chk_x = is_min ? xw->saved_x : xw->scene_tree->node.x;
            const int32_t chk_y = is_min ? xw->saved_y : xw->scene_tree->node.y;
            const bool inside_any = is_point_on_live_output(chk_x + cur_w / 2, chk_y + cur_h / 2) ||
                                    is_point_on_live_output(chk_x + 16, chk_y + 16);
            const bool needs_rehome = !is_live_in_layout(assigned) ||
                                      (mirror_rehome_to_primary && fallback && assigned != fallback) ||
                                      !inside_any;
            if (!needs_rehome || !fallback) continue;

            set_wrapper_assigned_output(xw.get(), fallback);
            if (xw->is_fullscreen) {
                const WindowBox rbox = clamp_restore_box(
                    xw->saved_x, xw->saved_y, xw->saved_width, xw->saved_height, fb_wa);
                xw->saved_x = rbox.x;
                xw->saved_y = rbox.y;
                xw->state_machine.set_normal_geometry(rbox);
                xw->state_machine.set_current_geometry(fb_full);
                wlr_scene_node_set_position(&xw->scene_tree->node, fb_full.x, fb_full.y);
                wlr_xwayland_surface_configure(xw->xsurface, fb_full.x, fb_full.y, fb_full.width, fb_full.height);
            } else if (xw->is_maximized) {
                const WindowBox rbox = clamp_restore_box(
                    xw->saved_x, xw->saved_y, xw->saved_width, xw->saved_height, fb_wa);
                xw->saved_x = rbox.x;
                xw->saved_y = rbox.y;
                xw->state_machine.set_normal_geometry(rbox);
                wlr_scene_node_set_position(&xw->scene_tree->node, fb_wa.x, fb_wa.y);
                wlr_xwayland_surface_configure(xw->xsurface, fb_wa.x, fb_wa.y, fb_wa.width, fb_wa.height);
                xw->state_machine.update_work_area(fb_wa);
            } else if (is_min) {
                const WindowBox rbox = clamp_restore_box(
                    xw->saved_x, xw->saved_y, xw->saved_width, xw->saved_height, fb_wa);
                xw->saved_x = rbox.x;
                xw->saved_y = rbox.y;
                xw->state_machine.set_normal_geometry(rbox);
                xw->state_machine.set_current_geometry(rbox);
                wlr_scene_node_set_position(&xw->scene_tree->node, rbox.x, rbox.y);
            } else if (fb_wa.width > 0 && fb_wa.height > 0) {
                const WindowBox cbox = clamp_restore_box(
                    xw->scene_tree->node.x, xw->scene_tree->node.y, cur_w, cur_h, fb_wa);
                wlr_scene_node_set_position(&xw->scene_tree->node, cbox.x, cbox.y);
                xw->saved_x = cbox.x;
                xw->saved_y = cbox.y;
                xw->state_machine.update_floating_geometry(cbox.x, cbox.y, cur_w, cur_h);
                wlr_xwayland_surface_configure(xw->xsurface, cbox.x, cbox.y, cur_w, cur_h);
            }
        }

        if (fallback && m_cursor) {
            wlr_cursor_warp_closest(m_cursor, nullptr, m_cursor->x, m_cursor->y);
        }
    }

void WlrootsBackend::fill_missing_entry_geometry(OutputProfileEntry& e,
                                                 const struct wlr_output* o) const noexcept {
        if (!o) return;
        if (e.width <= 0 || e.height <= 0) {
            if (o->current_mode && o->current_mode->width > 0 && o->current_mode->height > 0) {
                e.width = o->current_mode->width;
                e.height = o->current_mode->height;
            } else if (o->width > 0 && o->height > 0) {
                e.width = o->width;
                e.height = o->height;
            } else if (struct wlr_output_mode* pref = wlr_output_preferred_mode(const_cast<struct wlr_output*>(o))) {
                e.width = pref->width;
                e.height = pref->height;
            }
        }
        if (e.scale < 0.5f || e.scale > 4.0f) {
            e.scale = (o->scale >= 0.5f && o->scale <= 4.0f) ? o->scale : 1.0f;
        }
    }

bool WlrootsBackend::enforce_non_overlapping_extend_outputs(bool sync_windows) noexcept {
        if (!m_output_layout ||
            m_projection_mode != static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend) ||
            m_outputs.size() < 2) {
            return false;
        }
        struct wlr_output* primary = get_primary_output();
        std::vector<OutputProfileEntry> entries;
        std::vector<TinexusOutput*> wrappers;
        entries.reserve(m_outputs.size());
        wrappers.reserve(m_outputs.size());

        for (const auto& op : m_outputs) {
            if (!op || !op->get_wlr_output()) continue;
            struct wlr_output* o = op->get_wlr_output();
            if (!o->enabled || op->mirror_source() != nullptr) continue;
            if (!wlr_output_layout_get(m_output_layout, o)) continue;
            struct wlr_box box{};
            wlr_output_layout_get_box(m_output_layout, o, &box);
            int32_t eff_w = 0, eff_h = 0;
            wlr_output_effective_resolution(o, &eff_w, &eff_h);
            if (eff_w <= 0 || eff_h <= 0) {
                eff_w = box.width;
                eff_h = box.height;
            }
            if (eff_w <= 0 || eff_h <= 0) continue;
            OutputProfileEntry e{};
            e.connector = o->name ? o->name : "";
            e.enabled = true;
            e.primary = (o == primary);
            e.x = box.x;
            e.y = box.y;
            // Already effective logical dimensions; avoid double-scaling or double-rotating.
            e.width = eff_w;
            e.height = eff_h;
            e.scale = 1.0f;
            e.transform = 0;
            entries.push_back(std::move(e));
            wrappers.push_back(op.get());
        }
        if (entries.size() < 2) {
            return false;
        }

        const std::vector<OutputProfileEntry> before = entries;
        if (!DisplayConfigStore::resolve_non_overlapping_extend_layout(entries)) {
            return false;
        }

        const auto old_boxes = snapshot_output_boxes();
        bool moved_any = false;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].x == before[i].x && entries[i].y == before[i].y) {
                continue;
            }
            struct wlr_output* o = wrappers[i]->get_wlr_output();
            log::info("[DisplayLayout] Snapped overlapping Extend output '{}' from ({}, {}) to ({}, {})",
                      entries[i].connector, before[i].x, before[i].y, entries[i].x, entries[i].y);
            layout_attach_output_at(o, entries[i].x, entries[i].y);
            wrappers[i]->invalidate_backdrop_cache();
            moved_any = true;
        }
        if (moved_any && sync_windows) {
            sync_windows_after_layout_change(old_boxes, primary, false, nullptr);
            update_background_fill();
            update_workspace_viewport();
            update_lock_cover_geometry();
            publish_display_telemetry();
            mark_all_outputs_overlay_dirty(true);
            schedule_all_outputs_frame();
        }
        return moved_any;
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

        // Enforce non-overlapping Extend positions before applying any layout.
        if (m_projection_mode == static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend)) {
            for (auto& e : entries) {
                if (TinexusOutput* w = find_output_wrapper(e.connector)) {
                    fill_missing_entry_geometry(e, w->get_wlr_output());
                }
            }
            const auto before = entries;
            if (DisplayConfigStore::resolve_non_overlapping_extend_layout(entries)) {
                for (size_t i = 0; i < entries.size(); ++i) {
                    if (entries[i].x != before[i].x || entries[i].y != before[i].y) {
                        log::info("[DisplayLayout] Snapped overlapping Extend profile output '{}' from ({}, {}) to ({}, {})",
                                  entries[i].connector, before[i].x, before[i].y, entries[i].x, entries[i].y);
                    }
                }
            }
        }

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

        const auto old_boxes = snapshot_output_boxes();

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
            const bool was_enabled = o->enabled;
            if (!o->enabled) {
                out_ptr->enable();
            }
            uint8_t flags = 0;
            if (e.width > 0 && e.height > 0) flags |= (1u << 0);
            if (e.scale >= 0.5f && e.scale <= 4.0f) flags |= (1u << 1);
            if (o->adaptive_sync_supported) flags |= (1u << 2);
            flags |= (1u << 4); // transform
            const bool cfg_differs = (output_config_diff_flags(
                o, flags, e.width, e.height, e.refresh_mhz, e.scale, e.vrr, e.transform) != 0);
            const bool pos_differs = output_layout_needs_move(m_output_layout, o, e.x, e.y);
            if (!was_enabled || cfg_differs) {
                out_ptr->request_display_config(
                    e.width, e.height, e.refresh_mhz, e.scale, e.vrr, false, flags, {}, 4000, e.transform);
            }
            if (pos_differs) {
                layout_attach_output_at(o, e.x, e.y);
            }
            TinexusOutput* mirror_src = nullptr;
            if (!e.mirror_of.empty() && e.mirror_of != e.connector) {
                mirror_src = find_output_wrapper(e.mirror_of);
            } else if (prof.projection_mode == 1 && e.connector != m_primary_connector) {
                mirror_src = find_output_wrapper(m_primary_connector);
            }
            const bool mirror_differs = (out_ptr->mirror_source() != mirror_src);
            out_ptr->set_mirror_source(mirror_src);
            if (!was_enabled || cfg_differs || pos_differs || mirror_differs) {
                out_ptr->invalidate_backdrop_cache();
            }
        }

        // Rehome orphaned layers and sync/rehome windows across moved/disabled outputs.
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
        }
        sync_mirrored_layer_surfaces();
        sync_windows_after_layout_change(
            old_boxes, primary,
            m_projection_mode == static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Mirror),
            nullptr);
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
        if (next.projection_mode == static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend)) {
            for (auto& e : next.entries) {
                if (TinexusOutput* w = find_output_wrapper(e.connector)) {
                    fill_missing_entry_geometry(e, w->get_wlr_output());
                }
            }
            DisplayConfigStore::resolve_non_overlapping_extend_layout(next.entries);
        }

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

        const auto old_boxes = snapshot_output_boxes();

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

        for (auto& op : m_outputs) {
            if (op && op.get() != dead_out && op->mirror_source() == dead_out) {
                op->set_mirror_source(nullptr);
            }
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
        }
        sync_mirrored_layer_surfaces();
        sync_windows_after_layout_change(old_boxes, fallback, false, dead_wlr);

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

bool WlrootsBackend::is_output_mirrored(const struct wlr_output* out) const noexcept {
        if (!out) return false;
        for (const auto& op : m_outputs) {
            if (op && op->get_wlr_output() == out) {
                return op->mirror_source() != nullptr;
            }
        }
        return false;
    }

void WlrootsBackend::sync_mirrored_layer_surfaces() {
        for (auto* w : m_layer_surfaces) {
            if (!w || !w->layer_surface || !w->scene_layer || !w->scene_layer->tree) continue;
            const char* ns = w->layer_surface->wl_namespace;
            const bool is_lock_ns = (ns && (std::strcmp(ns, "tinexus-lock") == 0 ||
                                            std::strcmp(ns, "lock") == 0 ||
                                            std::strcmp(ns, "lockscreen") == 0));
            if (is_lock_ns) continue;
            if (is_output_mirrored(w->layer_surface->output)) {
                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, false);
            } else if (!m_is_locked && w->layer_surface->surface && w->layer_surface->surface->mapped) {
                if (is_dock_layer_namespace(ns) && m_shell_appgrid_blur_active) {
                    continue;
                }
                wlr_scene_node_set_enabled(&w->scene_layer->tree->node, true);
            }
        }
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

        // Check whether a matching saved profile explicitly disables this newly
        // attached output BEFORE committing its first enable modeset.
        bool start_disabled_by_profile = false;
        {
            std::vector<OutputProfileEntry> existing;
            existing.reserve(self->m_outputs.size());
            for (const auto& o_ptr : self->m_outputs) {
                if (!o_ptr || !o_ptr->get_wlr_output()) continue;
                struct wlr_output* o = o_ptr->get_wlr_output();
                OutputProfileEntry e{};
                e.connector = o->name ? o->name : "";
                e.id = DisplayConfigStore::make_stable_id(
                    o->make ? o->make : "",
                    o->model ? o->model : "",
                    o->serial ? o->serial : "",
                    e.connector);
                e.enabled = o->enabled;
                existing.push_back(std::move(e));
            }
            const std::string new_id = DisplayConfigStore::make_stable_id(
                wlr_out->make ? wlr_out->make : "",
                wlr_out->model ? wlr_out->model : "",
                wlr_out->serial ? wlr_out->serial : "",
                out_name);
            start_disabled_by_profile =
                self->m_display_store.should_start_output_disabled(new_id, out_name, existing);
        }

        auto output = std::make_unique<TinexusOutput>(wlr_out, self->m_wlr_allocator, self->m_wlr_renderer, self->m_scene);
        if (output->initialize(!start_disabled_by_profile)) {
            if (!start_disabled_by_profile) {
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
                    if (start_disabled_by_profile) {
                        send_plain_desktop_notification_async(
                            "Display",
                            "External display connected but turned off by your saved layout. Open Settings > Display.");
                    }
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
            if (self->m_outputs.size() >= 2 && self->m_projection_mode == 0) {
                self->enforce_non_overlapping_extend_outputs(true);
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

} // namespace tinexus::comp
