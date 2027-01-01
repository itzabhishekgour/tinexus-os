// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"
#include "common/AtomicFile.hpp"

extern "C" {
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
}

namespace tinexus::comp {

namespace {

struct wlr_backend* find_headless_backend(struct wlr_backend* root) {
    if (!root) return nullptr;
    if (wlr_backend_is_headless(root)) {
        return root;
    }
    if (wlr_backend_is_multi(root)) {
        struct wlr_backend* found = nullptr;
        wlr_multi_for_each_backend(
            root,
            [](struct wlr_backend* b, void* data) {
                auto** out = static_cast<struct wlr_backend**>(data);
                if (!*out && wlr_backend_is_headless(b)) {
                    *out = b;
                }
            },
            &found);
        return found;
    }
    return nullptr;
}

} // namespace

bool WlrootsBackend::dump_output_frame(const std::string& connector, const std::string& path) {
        if (!find_headless_backend(m_wlr_backend)) {
            return false;
        }
        TinexusOutput* target = find_output_wrapper(connector);
        if (!target || !target->get_wlr_output()) {
            return false;
        }
        target->request_frame_dump(path);
        return true;
    }

bool WlrootsBackend::dump_layout_state(const std::string& path) {
        if (!find_headless_backend(m_wlr_backend)) {
            return false;
        }
        std::ostringstream out;
        struct wlr_output* prim = get_primary_output();
        out << "projection|" << static_cast<int>(m_projection_mode) << "\n";
        for (const auto& op : m_outputs) {
            if (!op || !op->get_wlr_output()) continue;
            struct wlr_output* o = op->get_wlr_output();
            struct wlr_box box{};
            bool in_layout = false;
            bool auto_cfg = false;
            if (m_output_layout) {
                if (struct wlr_output_layout_output* lo = wlr_output_layout_get(m_output_layout, o)) {
                    in_layout = true;
                    auto_cfg = lo->auto_configured;
                    wlr_output_layout_get_box(m_output_layout, o, &box);
                }
            }
            out << "out|" << (o->name ? o->name : "unknown")
                << "|" << (o->enabled ? 1 : 0)
                << "|" << (in_layout ? 1 : 0)
                << "|" << (auto_cfg ? 1 : 0)
                << "|" << box.x
                << "|" << box.y
                << "|" << box.width
                << "|" << box.height
                << "|" << ((prim && prim == o) ? 1 : 0)
                << "|" << o->software_cursor_locks << "\n";
        }
        for (const auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
            auto* assigned = static_cast<struct wlr_output*>(top->state_machine.geometry().assigned_output);
            const char* app = top->toplevel->app_id ? top->toplevel->app_id : "";
            const char* out_name = (assigned && assigned->name) ? assigned->name : "";
            const int32_t w = top->toplevel->base->current.geometry.width;
            const int32_t h = top->toplevel->base->current.geometry.height;
            out << "win|" << app
                << "|" << top->scene_tree->node.x
                << "|" << top->scene_tree->node.y
                << "|" << w
                << "|" << h
                << "|" << out_name
                << "|" << to_string(top->state_machine.state())
                << "|" << top->saved_x
                << "|" << top->saved_y << "\n";
        }
        std::string err;
        return tinexus::common::write_file_atomic_locked(path, out.str(), &err, 0600);
    }

bool WlrootsBackend::move_window_for_test(const std::string& app_id, int32_t x, int32_t y) {
        if (!find_headless_backend(m_wlr_backend) || !m_output_layout) {
            return false;
        }
        for (auto& top : m_toplevels) {
            if (!top || !top->toplevel || !top->toplevel->base || !top->scene_tree) continue;
            const char* app = top->toplevel->app_id ? top->toplevel->app_id : "";
            if (app_id != app) continue;
            const int32_t cw = std::max(100, top->toplevel->base->current.geometry.width);
            const int32_t ch = std::max(100, top->toplevel->base->current.geometry.height);
            wlr_scene_node_set_position(&top->scene_tree->node, x, y);
            top->saved_x = x;
            top->saved_y = y;
            top->state_machine.update_floating_geometry(x, y, cw, ch);
            if (struct wlr_output* o = wlr_output_layout_output_at(m_output_layout, x + cw / 2, y + ch / 2)) {
                set_wrapper_assigned_output(top.get(), o);
            }
            return true;
        }
        return false;
    }

bool WlrootsBackend::headless_add_output_for_test(uint32_t width, uint32_t height) {
        struct wlr_backend* hb = find_headless_backend(m_wlr_backend);
        if (!hb) return false;
        return wlr_headless_add_output(hb, width, height) != nullptr;
    }

bool WlrootsBackend::headless_remove_output_for_test(const std::string& connector) {
        if (!find_headless_backend(m_wlr_backend)) return false;
        TinexusOutput* target = find_output_wrapper(connector);
        if (!target || !target->get_wlr_output()) return false;
        wlr_output_destroy(target->get_wlr_output());
        return true;
    }

void WlrootsBackend::warp_cursor(double x, double y) {
        if (m_cursor) {
            wlr_cursor_warp(m_cursor, nullptr, x, y);
            process_cursor_motion(0);
            log::info("[Cursor] Warped cursor to ({}, {})", x, y);
        }
    }

void WlrootsBackend::simulate_click(uint32_t button, uint32_t state) {
        if (m_cursor) {
            struct wlr_pointer_button_event ev{};
            ev.time_msec = 0;
            ev.button = button;
            ev.state = static_cast<enum wl_pointer_button_state>(state);
            handle_cursor_button(&m_cursor_button_listener, &ev);
        }
    }

bool WlrootsBackend::inject_key_for_test(uint32_t keycode, uint32_t state) {
        if (!find_headless_backend(m_wlr_backend)) {
            return false;
        }
        struct wlr_keyboard* kb = (!m_keyboards.empty() && m_keyboards.back() && m_keyboards.back()->keyboard)
            ? m_keyboards.back()->keyboard
            : m_baseline_keyboard;
        if (!kb) {
            return false;
        }
        KeyboardWrapper tmp{};
        tmp.keyboard = kb;
        tmp.backend = this;
        struct wlr_keyboard_key_event ev{};
        ev.time_msec = 0;
        ev.keycode = keycode;
        ev.update_state = true;
        ev.state = static_cast<enum wl_keyboard_key_state>(state);
        handle_keyboard_key(&tmp.key, &ev);
        return true;
    }

bool WlrootsBackend::dump_screenshot(const std::string& path) {
        if (m_outputs.empty()) {
            log::error("[Backend] No outputs available for screenshot");
            return false;
        }
        auto* out = m_outputs.front()->get_wlr_output();
        if (!out) {
            log::error("[Backend] Output pointer is null");
            return false;
        }

        struct wlr_scene_output* scene_output = wlr_scene_get_scene_output(m_scene, out);
        if (!scene_output) {
            log::error("[Backend] Scene output pointer is null");
            return false;
        }

        struct wlr_output_state state;
        wlr_output_state_init(&state);
        if (!wlr_scene_output_build_state(scene_output, &state, nullptr)) {
            log::error("[Backend] Failed to build scene output state");
            wlr_output_state_finish(&state);
            return false;
        }

        if (!state.buffer) {
            log::error("[Backend] Output state buffer is null after build_state");
            wlr_output_state_finish(&state);
            return false;
        }

        int w = out->width;
        int h = out->height;
        const uint8_t* raw_pixels = nullptr;
        size_t stride_bytes = 0;
        bool need_end_access = false;

        if (m_wlr_renderer && wlr_renderer_is_pixman(m_wlr_renderer)) {
            pixman_image_t* img = wlr_pixman_renderer_get_buffer_image(m_wlr_renderer, state.buffer);
            if (img) {
                raw_pixels = reinterpret_cast<const uint8_t*>(pixman_image_get_data(img));
                w = pixman_image_get_width(img);
                h = pixman_image_get_height(img);
                stride_bytes = static_cast<size_t>(pixman_image_get_stride(img));
                log::info("[Backend] Captured screenshot via pixman image: {}x{}, stride={}", w, h, stride_bytes);
            }
        }

        if (!raw_pixels) {
            void* data = nullptr;
            uint32_t fmt = 0;
            size_t s = 0;
            if (wlr_buffer_begin_data_ptr_access(state.buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &fmt, &s)) {
                raw_pixels = static_cast<const uint8_t*>(data);
                stride_bytes = s;
                w = state.buffer->width;
                h = state.buffer->height;
                need_end_access = true;
                log::info("[Backend] Captured screenshot via data ptr: {}x{}, stride={}", w, h, stride_bytes);
            }
        }

        if (!raw_pixels) {
            log::error("[Backend] Failed to obtain raw pixel pointer for screenshot");
            wlr_output_state_finish(&state);
            return false;
        }

        std::ofstream ppm(path, std::ios::binary);
        if (!ppm.is_open()) {
            log::error("[Backend] Failed to open '{}' for writing screenshot", path);
            if (need_end_access) wlr_buffer_end_data_ptr_access(state.buffer);
            wlr_output_state_finish(&state);
            return false;
        }

        ppm << "P6\n" << w << " " << h << "\n255\n";
        for (int y = 0; y < h; ++y) {
            const uint32_t* row = reinterpret_cast<const uint32_t*>(raw_pixels + (y * stride_bytes));
            for (int x = 0; x < w; ++x) {
                uint32_t px = row[x];
                uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFF);
                uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFF);
                uint8_t b = static_cast<uint8_t>(px & 0xFF);
                ppm.put(static_cast<char>(r));
                ppm.put(static_cast<char>(g));
                ppm.put(static_cast<char>(b));
            }
        }
        ppm.close();

        if (need_end_access) {
            wlr_buffer_end_data_ptr_access(state.buffer);
        }

        wlr_output_commit_state(out, &state);
        wlr_output_state_finish(&state);

        log::info("[Backend] Successfully saved screenshot to '{}' ({}x{})", path, w, h);
        return true;
    }

} // namespace tinexus::comp
