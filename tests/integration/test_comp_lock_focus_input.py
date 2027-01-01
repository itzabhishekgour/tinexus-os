#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless integration test for centralized lock focus & input enforcement.

Covers both ext-session-lock-v1 and the fallback layer-shell lock:
  1. Launcher open at lock time loses focus immediately on lock and never
     receives keyboard, pointer, or key events while locked.
  2. Before any lock surface exists (lock requested / before commit),
     launcher, shell flyout, XDG window, and XDG popup cannot take focus
     or receive key/pointer events.
  3. While a lock surface is mapped, launcher launched during lock, shell
     flyout commit, XDG window map, and explicit focus IPC cannot steal
     focus or receive key/pointer events; typed keys reach ONLY the lock client.
  4. After the lock client is SIGKILLed (dead-lock gap), session stays locked
     and no non-lock surface can receive focus or input.
"""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

CLIENT_SRC = r"""
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct wl_keyboard *g_kbd = NULL;
static struct wl_pointer *g_ptr = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static struct ext_session_lock_manager_v1 *g_lock_mgr = NULL;
static struct wl_output *g_out = NULL;

static struct wl_surface *g_main_surf = NULL;
static struct wl_surface *g_popup_surf = NULL;
static bool g_cfg = false;
static uint32_t g_cfg_w = 0, g_cfg_h = 0;
static bool g_locked = false;
static int g_kbd_focused = 0;
static int g_kbd_enter_count = 0;
static int g_keys_received = 0;
static int g_ptr_enter_count = 0;
static int g_ptr_btn_count = 0;
static const char *g_role = "";
static const char *g_ev_path = NULL;

static struct wl_buffer *make_buf(int w, int h, uint32_t argb) {
    size_t sz = (size_t)w * (size_t)h * 4;
    char name[64];
    snprintf(name, sizeof(name), "/tx-lfi-%d-%p", getpid(), (void *)&name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return NULL;
    shm_unlink(name);
    if (ftruncate(fd, (off_t)sz) < 0) { close(fd); return NULL; }
    uint32_t *px = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { close(fd); return NULL; }
    for (int i = 0; i < w * h; ++i) px[i] = argb;
    munmap(px, sz);
    struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)sz);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buf;
}

static void emit_state(const char *tag) {
    printf("EVENT %s kbd_focused=%d kbd_enters=%d keys=%d ptr_enters=%d ptr_btns=%d\n",
           tag, g_kbd_focused, g_kbd_enter_count, g_keys_received, g_ptr_enter_count, g_ptr_btn_count);
    fflush(stdout);
    if (g_ev_path) {
        char tmp[512];
        snprintf(tmp, sizeof(tmp), "%s.tmp", g_ev_path);
        FILE *f = fopen(tmp, "w");
        if (f) {
            fprintf(f, "kbd_focused=%d kbd_enters=%d keys=%d ptr_enters=%d ptr_btns=%d\n",
                    g_kbd_focused, g_kbd_enter_count, g_keys_received, g_ptr_enter_count, g_ptr_btn_count);
            fclose(f);
            rename(tmp, g_ev_path);
        }
    }
}

static void kbd_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int fd, uint32_t sz) {
    (void)d;(void)k;(void)fmt;(void)sz;
    if (fd >= 0) close(fd);
}
static void kbd_enter(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *s, struct wl_array *keys) {
    (void)d;(void)k;(void)ser;(void)s;(void)keys;
    g_kbd_focused = 1;
    g_kbd_enter_count++;
    emit_state("KBD_ENTER");
}
static void kbd_leave(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *s) {
    (void)d;(void)k;(void)ser;(void)s;
    g_kbd_focused = 0;
    emit_state("KBD_LEAVE");
}
static void kbd_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t state) {
    (void)d;(void)k;(void)ser;(void)t;(void)key;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        g_keys_received++;
        emit_state("KEY");
    }
}
static void kbd_mods(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t dp, uint32_t lt, uint32_t lk, uint32_t g) {
    (void)d;(void)k;(void)ser;(void)dp;(void)lt;(void)lk;(void)g;
}
static void kbd_rep(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) {(void)d;(void)k;(void)r;(void)dl;}
static const struct wl_keyboard_listener kbd_l = { kbd_keymap, kbd_enter, kbd_leave, kbd_key, kbd_mods, kbd_rep };

static void ptr_enter(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d;(void)p;(void)ser;(void)s;(void)x;(void)y;
    g_ptr_enter_count++;
    emit_state("PTR_ENTER");
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s) {(void)d;(void)p;(void)ser;(void)s;}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {(void)d;(void)p;(void)t;(void)x;(void)y;}
static void ptr_btn(void *d, struct wl_pointer *p, uint32_t ser, uint32_t t, uint32_t btn, uint32_t state) {
    (void)d;(void)p;(void)ser;(void)t;(void)btn;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        g_ptr_btn_count++;
        emit_state("PTR_BTN");
    }
}
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {(void)d;(void)p;(void)t;(void)a;(void)v;}
static void ptr_frame(void *d, struct wl_pointer *p) {(void)d;(void)p;}
static void ptr_axis_src(void *d, struct wl_pointer *p, uint32_t s) {(void)d;(void)p;(void)s;}
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {(void)d;(void)p;(void)t;(void)a;}
static void ptr_axis_disc(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {(void)d;(void)p;(void)a;(void)v;}
static const struct wl_pointer_listener ptr_l = {
    ptr_enter, ptr_leave, ptr_motion, ptr_btn, ptr_axis, ptr_frame, ptr_axis_src, ptr_axis_stop, ptr_axis_disc
};

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g_kbd) {
        g_kbd = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(g_kbd, &kbd_l, NULL);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g_ptr) {
        g_ptr = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(g_ptr, &ptr_l, NULL);
    }
}
static void seat_name(void *d, struct wl_seat *seat, const char *n) {(void)d;(void)seat;(void)n;}
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "wl_seat")) {
        g_seat = wl_registry_bind(r, n, &wl_seat_interface, v < 5 ? v : 5);
        wl_seat_add_listener(g_seat, &seat_l, NULL);
    } else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "zwlr_layer_shell_v1")) g_ls = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "ext_session_lock_manager_v1")) g_lock_mgr = wl_registry_bind(r, n, &ext_session_lock_manager_v1_interface, 1);
    else if (!strcmp(i, "wl_output") && !g_out) g_out = wl_registry_bind(r, n, &wl_output_interface, v < 3 ? v : 3);
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };

static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_cfg(void *d, struct xdg_surface *s, uint32_t ser) {(void)d; g_cfg = true; xdg_surface_ack_configure(s, ser);}
static const struct xdg_surface_listener xs_l = { xs_cfg };
static void xt_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) {(void)d;(void)t;(void)w;(void)h;(void)a;}
static void xt_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t;}
static const struct xdg_toplevel_listener xt_l = { xt_cfg, xt_close };
static void ls_cfg(void *d, struct zwlr_layer_surface_v1 *s, uint32_t ser, uint32_t w, uint32_t h) {
    (void)d; g_cfg = true; g_cfg_w = w; g_cfg_h = h;
    zwlr_layer_surface_v1_ack_configure(s, ser);
}
static void ls_closed(void *d, struct zwlr_layer_surface_v1 *s) {(void)d;(void)s;}
static const struct zwlr_layer_surface_v1_listener ls_l = { ls_cfg, ls_closed };
static void xp_cfg(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w, int32_t h) {(void)d;(void)p;(void)x;(void)y;(void)w;(void)h;}
static void xp_done(void *d, struct xdg_popup *p) {(void)d;(void)p;}
static const struct xdg_popup_listener xp_l = { xp_cfg, xp_done };
static void lock_locked(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; g_locked = true; printf("LOCKED\n"); fflush(stdout);}
static void lock_finished(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; printf("FINISHED\n"); fflush(stdout);}
static const struct ext_session_lock_v1_listener lock_l = { lock_locked, lock_finished };
static void lsurf_cfg(void *d, struct ext_session_lock_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    (void)d; g_cfg = true; g_cfg_w = w; g_cfg_h = h;
    ext_session_lock_surface_v1_ack_configure(ls, ser);
}
static const struct ext_session_lock_surface_v1_listener lsurf_l = { lsurf_cfg };

static bool wait_cfg(struct wl_display *dpy) {
    for (int i = 0; i < 40 && !g_cfg; ++i) {
        if (wl_display_roundtrip(dpy) < 0) return false;
        usleep(10000);
    }
    return g_cfg;
}

static void pump_with_stdin(struct wl_display *dpy, struct wl_buffer *buf, struct wl_surface *surf,
                            int w, int h, struct ext_session_lock_v1 *lk) {
    int fd_wl = wl_display_get_fd(dpy);
    fd_set rfds;
    while (1) {
        wl_display_flush(dpy);
        FD_ZERO(&rfds);
        FD_SET(fd_wl, &rfds);
        FD_SET(0, &rfds);
        struct timeval tv = {0, 50000};
        int maxfd = fd_wl > 0 ? fd_wl : 0;
        int r = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) break;
        if (FD_ISSET(fd_wl, &rfds)) {
            if (wl_display_dispatch(dpy) < 0) break;
        }
        if (FD_ISSET(0, &rfds)) {
            char line[128];
            if (!fgets(line, sizeof(line), stdin)) break;
            if (!strncmp(line, "commit", 6) && surf && buf) {
                wl_surface_attach(surf, buf, 0, 0);
                wl_surface_damage(surf, 0, 0, w, h);
                wl_surface_commit(surf);
                wl_display_roundtrip(dpy);
                printf("COMMITTED\n");
                fflush(stdout);
            } else if (!strncmp(line, "map_lock_surf", 13) && lk && g_out) {
                g_main_surf = wl_compositor_create_surface(g_comp);
                struct ext_session_lock_surface_v1 *ls =
                    ext_session_lock_v1_get_lock_surface(lk, g_main_surf, g_out);
                ext_session_lock_surface_v1_add_listener(ls, &lsurf_l, NULL);
                g_cfg = false;
                if (!wait_cfg(dpy)) exit(9);
                struct wl_buffer *lb = make_buf((int)g_cfg_w, (int)g_cfg_h, 0xFF00AA00);
                wl_surface_attach(g_main_surf, lb, 0, 0);
                wl_surface_damage(g_main_surf, 0, 0, (int32_t)g_cfg_w, (int32_t)g_cfg_h);
                wl_surface_commit(g_main_surf);
                wl_display_roundtrip(dpy);
                printf("LOCK_SURF_MAPPED\n");
                fflush(stdout);
            } else if (!strncmp(line, "unlock", 6) && lk) {
                ext_session_lock_v1_unlock_and_destroy(lk);
                wl_display_roundtrip(dpy);
                printf("UNLOCKED\n");
                fflush(stdout);
            } else if (!strncmp(line, "report", 6)) {
                wl_display_roundtrip(dpy);
                emit_state("REPORT");
            } else if (!strncmp(line, "quit", 4)) {
                break;
            }
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    g_role = argv[1];
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm || !g_wm || !g_ls || !g_out) return 3;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    if (!strcmp(g_role, "xdg")) {
        const char *app_id = argc > 2 ? argv[2] : "test-win";
        bool with_popup = (argc > 3 && !strcmp(argv[3], "popup"));
        g_main_surf = wl_compositor_create_surface(g_comp);
        struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, g_main_surf);
        xdg_surface_add_listener(xs, &xs_l, NULL);
        struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
        xdg_toplevel_add_listener(xt, &xt_l, NULL);
        xdg_toplevel_set_app_id(xt, app_id);
        xdg_toplevel_set_title(xt, app_id);
        wl_surface_commit(g_main_surf);
        if (!wait_cfg(dpy)) return 4;
        struct wl_buffer *b = make_buf(600, 400, 0xFFCC2222);
        xdg_surface_set_window_geometry(xs, 0, 0, 600, 400);
        wl_surface_attach(g_main_surf, b, 0, 0);
        wl_surface_damage(g_main_surf, 0, 0, 600, 400);
        wl_surface_commit(g_main_surf);
        if (with_popup) {
            struct xdg_positioner *pos = xdg_wm_base_create_positioner(g_wm);
            xdg_positioner_set_size(pos, 200, 200);
            xdg_positioner_set_anchor_rect(pos, 10, 10, 20, 20);
            g_popup_surf = wl_compositor_create_surface(g_comp);
            struct xdg_surface *pxs = xdg_wm_base_get_xdg_surface(g_wm, g_popup_surf);
            xdg_surface_add_listener(pxs, &xs_l, NULL);
            struct xdg_popup *xp = xdg_surface_get_popup(pxs, xs, pos);
            xdg_popup_add_listener(xp, &xp_l, NULL);
            xdg_positioner_destroy(pos);
            g_cfg = false;
            wl_surface_commit(g_popup_surf);
            wait_cfg(dpy);
            struct wl_buffer *pb = make_buf(200, 200, 0xFFFF8800);
            wl_surface_attach(g_popup_surf, pb, 0, 0);
            wl_surface_damage(g_popup_surf, 0, 0, 200, 200);
            wl_surface_commit(g_popup_surf);
        }
        wl_display_roundtrip(dpy);
        printf("READY\n");
        fflush(stdout);
        pump_with_stdin(dpy, b, g_main_surf, 600, 400, NULL);
    } else if (!strcmp(g_role, "layer")) {
        const char *ns = argc > 2 ? argv[2] : "launcher";
        int kb_mode = argc > 3 ? atoi(argv[3]) : 1; // 1=exclusive, 2=on-demand
        int h = argc > 4 ? atoi(argv[4]) : 300;
        uint32_t layer = (argc > 5 && !strcmp(argv[5], "top"))
            ? ZWLR_LAYER_SHELL_V1_LAYER_TOP : ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
        g_main_surf = wl_compositor_create_surface(g_comp);
        struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(
            g_ls, g_main_surf, g_out, layer, ns);
        zwlr_layer_surface_v1_add_listener(ls, &ls_l, NULL);
        zwlr_layer_surface_v1_set_size(ls, 600, (uint32_t)h);
        zwlr_layer_surface_v1_set_keyboard_interactivity(ls, (uint32_t)kb_mode);
        zwlr_layer_surface_v1_set_anchor(ls, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
        wl_surface_commit(g_main_surf);
        if (!wait_cfg(dpy)) return 5;
        struct wl_buffer *b = make_buf(600, h, 0xFF2266CC);
        struct wl_region *reg_in = wl_compositor_create_region(g_comp);
        wl_region_add(reg_in, 0, 0, 600, h);
        wl_surface_set_input_region(g_main_surf, reg_in);
        wl_region_destroy(reg_in);
        wl_surface_attach(g_main_surf, b, 0, 0);
        wl_surface_damage(g_main_surf, 0, 0, 600, h);
        wl_surface_commit(g_main_surf);
        wl_display_roundtrip(dpy);
        printf("READY\n");
        fflush(stdout);
        pump_with_stdin(dpy, b, g_main_surf, 600, h, NULL);
    } else if (!strcmp(g_role, "ext-lock")) {
        if (!g_lock_mgr) return 6;
        struct ext_session_lock_v1 *lk = ext_session_lock_manager_v1_lock(g_lock_mgr);
        ext_session_lock_v1_add_listener(lk, &lock_l, NULL);
        wl_display_flush(dpy);
        wl_display_roundtrip(dpy);
        printf("READY\n");
        fflush(stdout);
        pump_with_stdin(dpy, NULL, NULL, 0, 0, lk);
    } else if (!strcmp(g_role, "fallback-lock")) {
        g_ev_path = argc > 2 ? argv[2] : NULL;
        g_main_surf = wl_compositor_create_surface(g_comp);
        struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(
            g_ls, g_main_surf, g_out, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "tinexus-lock");
        zwlr_layer_surface_v1_add_listener(ls, &ls_l, NULL);
        zwlr_layer_surface_v1_set_size(ls, 0, 0);
        zwlr_layer_surface_v1_set_anchor(ls,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_keyboard_interactivity(ls, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
        wl_surface_commit(g_main_surf);
        if (!wait_cfg(dpy)) return 7;
        int lw = g_cfg_w > 0 ? (int)g_cfg_w : 1280;
        int lh = g_cfg_h > 0 ? (int)g_cfg_h : 720;
        struct wl_buffer *b = make_buf(lw, lh, 0xFF00AA00);
        wl_surface_attach(g_main_surf, b, 0, 0);
        wl_surface_damage(g_main_surf, 0, 0, lw, lh);
        wl_surface_commit(g_main_surf);
        wl_display_roundtrip(dpy);
        emit_state("FB_READY");
        while (wl_display_dispatch(dpy) >= 0) {}
    }
    wl_display_disconnect(dpy);
    return 0;
}
"""


class ClientProc:
    def __init__(self, args, env, name):
        self.name = name
        self.proc = subprocess.Popen(
            args,
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self.events = []
        self.lock = threading.Lock()
        self.state = {
            "kbd_focused": 0,
            "kbd_enters": 0,
            "keys": 0,
            "ptr_enters": 0,
            "ptr_btns": 0,
        }
        self._thread = threading.Thread(target=self._reader, daemon=True)
        self._thread.start()

    def _reader(self):
        for line in self.proc.stdout:
            line = line.strip()
            with self.lock:
                self.events.append(line)
                if line.startswith("EVENT "):
                    for tok in line.split()[2:]:
                        if "=" in tok:
                            k, v = tok.split("=", 1)
                            self.state[k] = int(v)

    def send(self, cmd: str):
        if self.proc.poll() is None and self.proc.stdin:
            self.proc.stdin.write(cmd + "\n")
            self.proc.stdin.flush()

    def wait_line(self, token: str, timeout: float = 5.0) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with self.lock:
                if any(token in e for e in self.events):
                    return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.02)
        return False

    def snapshot(self):
        self.send("report")
        time.sleep(0.08)
        with self.lock:
            return dict(self.state)

    def wait_for_key(self, min_keys: int, timeout: float = 3.0) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with self.lock:
                if self.state["keys"] >= min_keys:
                    return True
            time.sleep(0.02)
        return False

    def wait_for_kbd(self, focused: int, timeout: float = 3.0) -> bool:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with self.lock:
                if self.state["kbd_focused"] == focused:
                    return True
            time.sleep(0.02)
        return False

    def stop(self):
        try:
            self.send("quit")
            self.proc.wait(timeout=2)
        except Exception:
            try:
                self.proc.kill()
                self.proc.wait(timeout=2)
            except Exception:
                pass


def build_client(tmp: Path, proto_dir: Path, out_bin: Path):
    gen_dir = tmp / "gen"
    gen_dir.mkdir(exist_ok=True)
    protos = [
        ("xdg-shell", Path("/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml")),
        ("wlr-layer-shell-unstable-v1", proto_dir / "wlr-layer-shell-unstable-v1.xml"),
        ("ext-session-lock-v1", Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")),
    ]
    c_files = []
    for name, xml in protos:
        if not xml.exists():
            alt = Path("/usr/share/wayland-protocols")
            found = list(alt.rglob(f"{name}.xml"))
            if found:
                xml = found[0]
            else:
                alt2 = Path(__file__).resolve().parents[2] / "protocols" / f"{name}.xml"
                if alt2.exists():
                    xml = alt2
                else:
                    raise FileNotFoundError(f"missing protocol xml: {name}")
        h = gen_dir / f"{name}-client-protocol.h"
        c = gen_dir / f"{name}-protocol.c"
        subprocess.run(["wayland-scanner", "client-header", str(xml), str(h)], check=True)
        subprocess.run(["wayland-scanner", "private-code", str(xml), str(c)], check=True)
        c_files.append(str(c))
    src = tmp / "client.c"
    src.write_text(CLIENT_SRC, encoding="utf-8")
    subprocess.run(
        ["gcc", "-O2", str(src)] + c_files + [f"-I{gen_dir}", "-lwayland-client", "-o", str(out_bin)],
        check=True,
    )


def send_fifo(fifo_path: Path, cmd: str):
    fd = os.open(str(fifo_path), os.O_WRONLY | os.O_NONBLOCK)
    try:
        os.write(fd, (cmd + "\n").encode("utf-8"))
    finally:
        os.close(fd)


def start_comp(iso_comp: Path, rt: Path, home: Path, cfg: Path, log_path: Path):
    env = os.environ.copy()
    env.update({
        "XDG_RUNTIME_DIR": str(rt),
        "HOME": str(home),
        "XDG_CONFIG_HOME": str(cfg),
        "WLR_BACKENDS": "headless",
        "WLR_RENDERER": "pixman",
        "WLR_LIBINPUT_NO_DEVICES": "1",
        "TINEXUS_NO_XWAYLAND": "1",
        "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={rt / 'no-sys-bus'}",
        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={rt / 'no-ses-bus'}",
        "LIBSEAT_BACKEND": "noop",
    })
    log_f = open(log_path, "w", encoding="utf-8")
    proc = subprocess.Popen([str(iso_comp)], env=env, stdout=log_f, stderr=subprocess.STDOUT)
    sock = None
    deadline = time.monotonic() + 8.0
    while time.monotonic() < deadline:
        cands = sorted(rt.glob("wayland-*"))
        cands = [c for c in cands if not c.name.endswith(".lock")]
        if cands:
            sock = cands[0].name
            break
        if proc.poll() is not None:
            log_f.close()
            raise RuntimeError(f"comp exited early ({proc.returncode}):\n{log_path.read_text()}")
        time.sleep(0.05)
    if not sock:
        proc.kill()
        log_f.close()
        raise RuntimeError(f"no wayland socket:\n{log_path.read_text()}")
    fifo = rt / "tinexus" / "comp-cmd.fifo"
    deadline = time.monotonic() + 5.0
    while time.monotonic() < deadline and not fifo.exists():
        time.sleep(0.05)
    cli_env = env.copy()
    cli_env["WAYLAND_DISPLAY"] = sock
    return proc, log_f, fifo, cli_env


def stop_comp(proc, log_f):
    if proc.poll() is None:
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
    log_f.close()
    return proc.returncode


def read_kv_file(path: Path):
    res = {"kbd_focused": 0, "kbd_enters": 0, "keys": 0, "ptr_enters": 0, "ptr_btns": 0}
    if not path.exists():
        return res
    for tok in path.read_text(encoding="utf-8", errors="replace").split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            res[k] = int(v)
    return res


def assert_clean(label: str, cond: bool, msg: str):
    if not cond:
        raise AssertionError(f"[{label}] {msg}")


def reap_pid_file(pid_file: Path):
    if not pid_file.exists():
        return
    leaked = []
    for line in pid_file.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line.isdigit():
            continue
        pid = int(line)
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            try:
                os.kill(pid, 0)
                time.sleep(0.02)
            except ProcessLookupError:
                break
        else:
            leaked.append(pid)
    assert not leaked, f"Leaked spawned stub lock processes: {leaked}"


def test_ext_session_lock(tmp: Path, iso_comp: Path, launcher_bin: Path, cli_bin: Path):
    print("--- Phase 1: ext-session-lock-v1 ---")
    rt = tmp / "rt1"
    home = tmp / "home1"
    cfg = tmp / "cfg1"
    for d in (rt, home, cfg):
        d.mkdir(mode=0o700, exist_ok=True)
    log_path = tmp / "comp1.log"
    # Stage a harmless sibling stub tinexus-lock BEFORE Phase 1 so KI-006 respawn
    # after SIGKILL NEVER falls back to /usr/bin/tinexus-lock!
    stub_pids = tmp / "ext_spawned_locks.pid"
    stub_lock = iso_comp.parent / "tinexus-lock"
    stub_lock.write_text(f"#!/bin/sh\necho $$ >> '{stub_pids}'\nexec sleep 15\n", encoding="utf-8")
    stub_lock.chmod(0o755)
    comp, log_f, fifo, cenv = start_comp(iso_comp, rt, home, cfg, log_path)
    clients = []
    try:
        normal = ClientProc([str(cli_bin), "xdg", "normal-app", "popup"], cenv, "normal")
        clients.append(normal)
        assert_clean("ext", normal.wait_line("READY"), "normal client failed to start")

        launcher_pre = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-pre")
        clients.append(launcher_pre)
        assert_clean("ext", launcher_pre.wait_line("READY"), "launcher-pre failed to start")
        assert_clean("ext", launcher_pre.wait_for_kbd(1), "launcher-pre should have focus before lock")

        shell = ClientProc([str(cli_bin), "layer", "tinexus-shell", "2", "300", "top"], cenv, "shell")
        clients.append(shell)
        assert_clean("ext", shell.wait_line("READY"), "shell failed to start")

        # Request ext-session-lock WITHOUT mapping lock surface yet
        locker = ClientProc([str(cli_bin), "ext-lock"], cenv, "locker")
        clients.append(locker)
        assert_clean("ext", locker.wait_line("READY"), "locker failed to start")
        time.sleep(0.15)

        # Wait for launcher-pre to lose focus upon lock
        assert_clean("ext-pre-surf", launcher_pre.wait_for_kbd(0, 2.0),
                     "launcher-pre kept keyboard focus after ext-session-lock started (before lock surface)")

        # Launch a launcher DURING lock (before lock surface exists!)
        launcher_pre_surf = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-pre-surf")
        clients.append(launcher_pre_surf)
        assert_clean("ext-pre-surf", launcher_pre_surf.wait_line("READY"), "launcher-pre-surf failed")
        shell.send("commit")
        xdg_pre = ClientProc([str(cli_bin), "xdg", "xdg-pre"], cenv, "xdg-pre")
        clients.append(xdg_pre)
        assert_clean("ext-pre-surf", xdg_pre.wait_line("READY"), "xdg-pre failed")
        send_fifo(fifo, "focus xdg-pre")
        time.sleep(0.1)
        # Re-assert launcher commit & pointer/key input before lock surface exists
        launcher_pre.send("commit")
        launcher_pre_surf.send("commit")
        send_fifo(fifo, "warp 300 100")
        send_fifo(fifo, "click_ssd")
        send_fifo(fifo, "inject_key 30 1")
        send_fifo(fifo, "inject_key 30 0")
        time.sleep(0.15)

        for c in (normal, launcher_pre, launcher_pre_surf, shell, xdg_pre):
            st = c.snapshot()
            assert_clean("ext-pre-surf", st["kbd_focused"] == 0,
                         f"{c.name} gained kbd focus BEFORE lock surface existed: {st}")
            assert_clean("ext-pre-surf", st["keys"] == 0,
                         f"{c.name} received keys BEFORE lock surface existed: {st}")
            assert_clean("ext-pre-surf", st["ptr_btns"] == 0,
                         f"{c.name} received pointer button BEFORE lock surface existed: {st}")

        # Record baselines after pre-lock focus phase
        pre_enters = {c.name: c.snapshot()["kbd_enters"] for c in (normal, launcher_pre, launcher_pre_surf, shell, xdg_pre)}
        pre_ptr_enters = {c.name: c.snapshot()["ptr_enters"] for c in (normal, launcher_pre, launcher_pre_surf, shell, xdg_pre)}

        # Now map ext-session-lock surface
        locker.send("map_lock_surf")
        assert_clean("ext-locked", locker.wait_line("LOCK_SURF_MAPPED"), "lock surface failed to map")
        assert_clean("ext-locked", locker.wait_for_kbd(1), "lock surface did not gain kbd focus")

        # Launch ANOTHER launcher while locked, commit shell flyout, map XDG, try focus IPC
        launcher_during = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-during")
        clients.append(launcher_during)
        assert_clean("ext-locked", launcher_during.wait_line("READY"), "launcher-during failed")
        pre_enters["launcher-during"] = 0
        pre_ptr_enters["launcher-during"] = 0

        shell.send("commit")
        launcher_pre.send("commit")
        launcher_during.send("commit")
        xdg_during = ClientProc([str(cli_bin), "xdg", "xdg-during"], cenv, "xdg-during")
        clients.append(xdg_during)
        assert_clean("ext-locked", xdg_during.wait_line("READY"), "xdg-during failed")
        pre_enters["xdg-during"] = 0
        pre_ptr_enters["xdg-during"] = 0
        send_fifo(fifo, "focus xdg-during")
        send_fifo(fifo, "focus normal-app")
        time.sleep(0.15)

        # Inject typed key (KEY_A=30) -> MUST reach ONLY the lock client!
        send_fifo(fifo, "inject_key 30 1")
        send_fifo(fifo, "inject_key 30 0")
        send_fifo(fifo, "warp 300 100")
        send_fifo(fifo, "click_ssd")
        time.sleep(0.15)

        assert_clean("ext-locked", locker.wait_for_key(1, 2.0),
                     f"lock client did not receive injected key: {locker.snapshot()}")
        for c in (normal, launcher_pre, launcher_pre_surf, launcher_during, shell, xdg_pre, xdg_during):
            st = c.snapshot()
            assert_clean("ext-locked", st["kbd_focused"] == 0,
                         f"{c.name} stole keyboard focus while locked: {st}")
            assert_clean("ext-locked", st["kbd_enters"] == pre_enters[c.name],
                         f"{c.name} received kbd_enter while locked: before={pre_enters[c.name]} after={st}")
            assert_clean("ext-locked", st["keys"] == 0,
                         f"{c.name} received typed key while locked: {st}")
            assert_clean("ext-locked", st["ptr_enters"] == pre_ptr_enters[c.name],
                         f"{c.name} received ptr_enter while locked: before={pre_ptr_enters[c.name]} after={st}")
            assert_clean("ext-locked", st["ptr_btns"] == 0,
                         f"{c.name} received ptr_btn while locked: {st}")

        # Kill lock client without unlocking -> dead-lock gap MUST remain fail-closed!
        locker.proc.kill()
        locker.proc.wait(timeout=3)
        time.sleep(0.2)

        launcher_dead = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-dead")
        clients.append(launcher_dead)
        assert_clean("ext-dead", launcher_dead.wait_line("READY"), "launcher-dead failed")
        shell.send("commit")
        send_fifo(fifo, "focus xdg-during")
        send_fifo(fifo, "warp 300 100")
        send_fifo(fifo, "click_ssd")
        send_fifo(fifo, "inject_key 30 1")
        send_fifo(fifo, "inject_key 30 0")
        time.sleep(0.15)

        for c in (normal, launcher_pre, launcher_pre_surf, launcher_during, launcher_dead, shell, xdg_pre, xdg_during):
            st = c.snapshot()
            assert_clean("ext-dead", st["kbd_focused"] == 0,
                         f"{c.name} gained focus after lock client died: {st}")
            assert_clean("ext-dead", st["keys"] == 0,
                         f"{c.name} received key after lock client died: {st}")
            assert_clean("ext-dead", st["ptr_btns"] == 0,
                         f"{c.name} received ptr_btn after lock client died: {st}")
    finally:
        for c in clients:
            c.stop()
        rc = stop_comp(comp, log_f)
        reap_pid_file(stub_pids)
        assert_clean("ext", rc == 0, f"compositor exited with rc={rc}:\n{log_path.read_text()[-1500:]}")
    print("PASS: Phase 1 (ext-session-lock-v1)")


def test_fallback_lock(tmp: Path, iso_comp: Path, launcher_bin: Path, cli_bin: Path):
    print("--- Phase 2: fallback layer-shell lock ---")
    rt = tmp / "rt2"
    home = tmp / "home2"
    cfg = tmp / "cfg2"
    for d in (rt, home, cfg):
        d.mkdir(mode=0o700, exist_ok=True)
    log_path = tmp / "comp2.log"
    ev_path = tmp / "fb_lock_events.txt"
    stub_pids = tmp / "fb_spawned_locks.pid"
    fake_lock = iso_comp.parent / "tinexus-lock"
    fake_lock.write_text(f"#!/bin/sh\necho $$ >> '{stub_pids}'\nexec '{cli_bin}' fallback-lock '{ev_path}'\n", encoding="utf-8")
    fake_lock.chmod(0o755)

    comp, log_f, fifo, cenv = start_comp(iso_comp, rt, home, cfg, log_path)
    clients = []
    try:
        normal = ClientProc([str(cli_bin), "xdg", "normal-fb", "popup"], cenv, "normal-fb")
        clients.append(normal)
        assert_clean("fb", normal.wait_line("READY"), "normal-fb failed")

        launcher_pre = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-fb-pre")
        clients.append(launcher_pre)
        assert_clean("fb", launcher_pre.wait_line("READY"), "launcher-fb-pre failed")
        assert_clean("fb", launcher_pre.wait_for_kbd(1), "launcher-fb-pre should have focus before lock")

        shell = ClientProc([str(cli_bin), "layer", "tinexus-shell", "2", "300", "top"], cenv, "shell-fb")
        clients.append(shell)
        assert_clean("fb", shell.wait_line("READY"), "shell-fb failed")

        # Trigger fallback lock via FIFO
        send_fifo(fifo, "lock")
        assert_clean("fb", launcher_pre.wait_for_kbd(0, 3.0),
                     "launcher-fb-pre kept keyboard focus after fallback lock started")

        # Wait for fake tinexus-lock to map and receive focus
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline:
            if read_kv_file(ev_path)["kbd_focused"] == 1:
                break
            time.sleep(0.05)
        assert_clean("fb", read_kv_file(ev_path)["kbd_focused"] == 1,
                     f"fallback lock never received kbd focus: {read_kv_file(ev_path)}")

        pre_enters = {c.name: c.snapshot()["kbd_enters"] for c in (normal, launcher_pre, shell)}
        pre_ptr_enters = {c.name: c.snapshot()["ptr_enters"] for c in (normal, launcher_pre, shell)}

        launcher_during = ClientProc([str(launcher_bin), "layer", "launcher", "1", "300", "overlay"], cenv, "launcher-fb-during")
        clients.append(launcher_during)
        assert_clean("fb", launcher_during.wait_line("READY"), "launcher-fb-during failed")
        pre_enters["launcher-fb-during"] = 0
        pre_ptr_enters["launcher-fb-during"] = 0

        shell.send("commit")
        launcher_pre.send("commit")
        launcher_during.send("commit")
        xdg_during = ClientProc([str(cli_bin), "xdg", "xdg-fb-during"], cenv, "xdg-fb-during")
        clients.append(xdg_during)
        assert_clean("fb", xdg_during.wait_line("READY"), "xdg-fb-during failed")
        pre_enters["xdg-fb-during"] = 0
        pre_ptr_enters["xdg-fb-during"] = 0
        send_fifo(fifo, "focus xdg-fb-during")
        send_fifo(fifo, "focus normal-fb")
        time.sleep(0.15)

        send_fifo(fifo, "inject_key 30 1")
        send_fifo(fifo, "inject_key 30 0")
        send_fifo(fifo, "warp 300 100")
        send_fifo(fifo, "click_ssd")
        time.sleep(0.2)

        assert_clean("fb", read_kv_file(ev_path)["keys"] >= 1,
                     f"fallback lock did not receive injected key: {read_kv_file(ev_path)}")
        for c in (normal, launcher_pre, launcher_during, shell, xdg_during):
            st = c.snapshot()
            assert_clean("fb", st["kbd_focused"] == 0,
                         f"{c.name} stole keyboard focus during fallback lock: {st}")
            assert_clean("fb", st["kbd_enters"] == pre_enters[c.name],
                         f"{c.name} received kbd_enter during fallback lock: before={pre_enters[c.name]} after={st}")
            assert_clean("fb", st["keys"] == 0,
                         f"{c.name} received typed key during fallback lock: {st}")
            assert_clean("fb", st["ptr_enters"] == pre_ptr_enters[c.name],
                         f"{c.name} received ptr_enter during fallback lock: before={pre_ptr_enters[c.name]} after={st}")
            assert_clean("fb", st["ptr_btns"] == 0,
                         f"{c.name} received ptr_btn during fallback lock: {st}")
    finally:
        for c in clients:
            c.stop()
        rc = stop_comp(comp, log_f)
        reap_pid_file(stub_pids)
        assert_clean("fb", rc == 0, f"compositor exited with rc={rc}:\n{log_path.read_text()[-1500:]}")
    print("PASS: Phase 2 (fallback layer-shell lock)")


def main() -> int:
    comp_bin = Path(sys.argv[1]) if len(sys.argv) >= 2 else Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.exists():
        print(f"SKIP: compositor binary not found: {comp_bin}")
        return 77
    if not shutil.which("wayland-scanner") or not shutil.which("gcc"):
        print("SKIP: wayland-scanner or gcc missing")
        return 77
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR", Path(__file__).resolve().parents[2] / "protocols"))
    tmp = Path(tempfile.mkdtemp(prefix="tinexus-lfi-"))
    try:
        iso_dir = tmp / "bin"
        iso_dir.mkdir(mode=0o700)
        iso_comp = iso_dir / comp_bin.name
        shutil.copy2(comp_bin, iso_comp)
        cli_bin = tmp / "client"
        build_client(tmp, proto_dir, cli_bin)
        # Copy client as sibling tinexus-launcher so KI-002 trust passes and we
        # strictly verify lock enforcement itself (not KI-002 downgrade).
        launcher_bin = iso_dir / "tinexus-launcher"
        shutil.copy2(cli_bin, launcher_bin)

        test_ext_session_lock(tmp, iso_comp, launcher_bin, cli_bin)
        test_fallback_lock(tmp, iso_comp, launcher_bin, cli_bin)
        print("PASS: test_comp_lock_focus_input")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
