// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

extern "C" {
#include <wayland-server-core.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_buffer.h>
}

namespace tinexus::comp {

// Workaround for wlroots-0.19.2 render/allocator/shm.c (KI-091):
// shm_buffer_destroy() frees struct wlr_shm_buffer without calling
// wlr_buffer_finish(), leaving dangling wl_list nodes in pixman_renderer->buffers
// and wlr_damage_ring->buffers. Calling wlr_buffer_finish() right before
// wlr_buffer_drop() on an unlocked, unacquired SHM-only buffer detaches those
// listeners cleanly and is idempotent on patched wlroots builds.
inline void safe_wlr_buffer_finish_if_shm_ready(struct wlr_buffer* buf) noexcept {
    if (!buf || buf->dropped || buf->n_locks != 0 || buf->accessing_data_ptr) {
        return;
    }
    if (!buf->impl || !buf->impl->get_shm || buf->impl->get_dmabuf) {
        return;
    }
    if (!wl_list_empty(&buf->events.release.listener_list)) {
        return;
    }
    wlr_buffer_finish(buf);
}

inline void safe_wlr_buffer_drop(struct wlr_buffer* buf) noexcept {
    safe_wlr_buffer_finish_if_shm_ready(buf);
    wlr_buffer_drop(buf);
}

inline void safe_wlr_swapchain_destroy(struct wlr_swapchain* sc) noexcept {
    if (!sc) return;
    for (int i = 0; i < WLR_SWAPCHAIN_CAP; ++i) {
        if (!sc->slots[i].acquired && sc->slots[i].buffer) {
            safe_wlr_buffer_finish_if_shm_ready(sc->slots[i].buffer);
        }
    }
    wlr_swapchain_destroy(sc);
}

} // namespace tinexus::comp
