// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"
#include "comp/wlr_buffer_compat.hpp"

namespace tinexus::comp {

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
        // An unprivileged compositor cannot read /run/tinexus-splash (0700 root) or
        // SIGTERM a root-owned early-boot splash (KI-100). Root-side handover is owned
        // by tinexus-splash itself (DRM master takeover, VT switch, monotonic timeout)
        // and root ExecStartPre in sddm/greetd drop-ins. Here we only signal a splash
        // owned by the same UID (user session / tests) or when actually running as root.
        const std::string user_splash_pid =
            tinexus::common::RuntimePaths::get_runtime_dir() + "/splash/splash.pid";
        std::vector<std::string> pid_paths = {user_splash_pid};
        if (::geteuid() == 0) {
            pid_paths.emplace_back("/run/tinexus-splash/splash.pid");
            pid_paths.emplace_back("/run/tinexus-splash.pid");
        }
        for (const auto& pid_path : pid_paths) {
            std::ifstream pf(pid_path);
            if (!pf.is_open()) continue;
            pid_t pid = 0;
            if (!(pf >> pid) || pid <= 1) continue;
            std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
            std::string comm_name;
            if (comm.is_open() && std::getline(comm, comm_name)) {
                if (comm_name.rfind("tinexus-splash", 0) == 0) {
                    if (::kill(pid, SIGTERM) == 0) {
                        log::info("[Splash] Sent SIGTERM handover to early boot splash (pid={}, path={})",
                                  pid, pid_path);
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
            safe_wlr_buffer_drop(it->second.logo_buf);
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
                safe_wlr_buffer_drop(entry.logo_buf);
            }
        }
        m_splash_curtains.clear();
        for (auto& [sz, frames] : m_splash_spinner_cache) {
            (void)sz;
            for (struct wlr_buffer* b : frames) {
                if (b) safe_wlr_buffer_drop(b);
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
                    if (b) safe_wlr_buffer_drop(b);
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
                if (it->second.logo_buf) safe_wlr_buffer_drop(it->second.logo_buf);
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
                        safe_wlr_buffer_drop(logo_buf);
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

} // namespace tinexus::comp
