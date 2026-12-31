// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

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
