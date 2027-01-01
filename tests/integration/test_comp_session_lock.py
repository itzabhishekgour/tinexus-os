#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp safety-net test for session lock (fail-closed):
  1. Rogue layer-shell surface with namespace "lock" / "tinexus-lock" does NOT
     lock out a normal xdg_toplevel client (normal client keeps/receives focus).
  2. Real ext-session-lock-v1 lock emits 'locked', gives keyboard focus to the
     lock surface, and revokes keyboard focus from the normal client.
  3. While locked, foreign_toplevel activate request from normal client does NOT
     steal keyboard focus.
  4. A competing second ext_session_lock_manager_v1.lock() request is rejected
     with the 'finished' event.
  5. ext_session_lock_v1.unlock_and_destroy() returns keyboard focus directly
     to the normal client (without foreign_toplevel activate).
  6. Killing the lock client (SIGKILL) without unlock_and_destroy keeps the
     session fail-closed: normal client does NOT regain keyboard focus.
  7. After SIGKILL, starting a new ext-session-lock-v1 client acquires the lock,
     keeps the normal client blocked, and unlock_and_destroy() recovers and
     returns keyboard focus to the normal client.
  8. With --missing-lock-bin: copies tinexus-comp into an empty temp dir with
     no tinexus-lock beside it, sends 'lock' via comp-cmd.fifo, asserts
     fail-closed focus blocking and checks the resolved-path log message.
     Skipped (exit 77) when /usr/bin/tinexus-lock exists on the host because
     resolve_lock_binary_path() always falls back to it.
"""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

CLIENT_SRC = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "ext-session-lock-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

struct client_state {
    struct wl_display *dpy;
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_keyboard *kbd;
    struct wl_output *out;
    struct xdg_wm_base *wm;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct ext_session_lock_manager_v1 *lock_mgr;
    struct zwlr_foreign_toplevel_manager_v1 *ftm;
    struct zwlr_foreign_toplevel_handle_v1 *fh[8];
    char fh_app[8][64];
    int fh_n;
    bool kbd_focused;
    struct wl_surface *focused_surf;
    bool lock_locked;
    bool lock_finished;
    bool lock_surf_cfg;
    uint32_t lock_surf_serial;
    uint32_t lock_surf_w;
    uint32_t lock_surf_h;
    bool layer_cfg;
    uint32_t layer_serial;
    bool xdg_cfg;
    uint32_t xdg_serial;
    struct ext_session_lock_surface_v1 *lock_surf;
    struct zwlr_layer_surface_v1 *layer_surf;
};

static int make_shm_fd(size_t sz) {
    char name[64];
    snprintf(name, sizeof(name), "/tx-lock-test-%d-%p", getpid(), (void *)&name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return -1;
    shm_unlink(name);
    if (ftruncate(fd, (off_t)sz) < 0) { close(fd); return -1; }
    return fd;
}

static struct wl_buffer *make_buf(struct wl_shm *shm, int w, int h, uint32_t argb) {
    int stride = w * 4;
    size_t sz = (size_t)stride * (size_t)h;
    int fd = make_shm_fd(sz);
    if (fd < 0) return NULL;
    uint32_t *px = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { close(fd); return NULL; }
    for (int i = 0; i < w * h; ++i) px[i] = argb;
    munmap(px, sz);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)sz);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buf;
}

static void kbd_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int fd, uint32_t sz) {
    (void)d;(void)k;(void)fmt;(void)sz; if (fd >= 0) close(fd);
}
static void kbd_enter(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *s, struct wl_array *keys) {
    struct client_state *st = d; (void)k;(void)ser;(void)keys;
    st->kbd_focused = true; st->focused_surf = s;
}
static void kbd_leave(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *s) {
    struct client_state *st = d; (void)k;(void)ser;(void)s;
    st->kbd_focused = false; st->focused_surf = NULL;
}
static void kbd_key(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t s) {(void)d;(void)k;(void)ser;(void)t;(void)key;(void)s;}
static void kbd_mods(void *d, struct wl_keyboard *k, uint32_t ser, uint32_t dp, uint32_t lt, uint32_t lk, uint32_t g) {(void)d;(void)k;(void)ser;(void)dp;(void)lt;(void)lk;(void)g;}
static void kbd_rep(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) {(void)d;(void)k;(void)r;(void)dl;}
static const struct wl_keyboard_listener kbd_l = { kbd_keymap, kbd_enter, kbd_leave, kbd_key, kbd_mods, kbd_rep };

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    struct client_state *st = d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !st->kbd) {
        st->kbd = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(st->kbd, &kbd_l, st);
    }
}
static void seat_name(void *d, struct wl_seat *seat, const char *n) {(void)d;(void)seat;(void)n;}
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void fh_title(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {(void)d;(void)h;(void)t;}
static void fh_app(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *a) {
    struct client_state *st = d;
    for (int i = 0; i < st->fh_n; ++i) {
        if (st->fh[i] == h) snprintf(st->fh_app[i], sizeof(st->fh_app[i]), "%s", a ? a : "");
    }
}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_st(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *a) {(void)d;(void)h;(void)a;}
static void fh_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = {
    fh_title, fh_app, fh_oe, fh_ol, fh_st, fh_done, fh_closed, fh_parent
};
static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct client_state *st = d; (void)m;
    if (st->fh_n < 8) {
        st->fh[st->fh_n] = h;
        st->fh_app[st->fh_n][0] = 0;
        zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, st);
        st->fh_n++;
    }
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void reg_global(void *d, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
    struct client_state *st = d;
    if (!strcmp(iface, "wl_compositor")) st->comp = wl_registry_bind(reg, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, "wl_shm")) st->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, "wl_output") && !st->out) st->out = wl_registry_bind(reg, name, &wl_output_interface, ver < 2 ? ver : 2);
    else if (!strcmp(iface, "wl_seat")) {
        st->seat = wl_registry_bind(reg, name, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(st->seat, &seat_l, st);
    } else if (!strcmp(iface, "xdg_wm_base")) st->wm = wl_registry_bind(reg, name, &xdg_wm_base_interface, ver < 2 ? ver : 2);
    else if (!strcmp(iface, "zwlr_layer_shell_v1")) st->layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, "ext_session_lock_manager_v1")) st->lock_mgr = wl_registry_bind(reg, name, &ext_session_lock_manager_v1_interface, 1);
    else if (!strcmp(iface, "zwlr_foreign_toplevel_manager_v1")) {
        st->ftm = wl_registry_bind(reg, name, &zwlr_foreign_toplevel_manager_v1_interface, ver < 3 ? ver : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(st->ftm, &ftm_l, st);
    }
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xdg_cfg(void *d, struct xdg_surface *s, uint32_t ser) {
    struct client_state *st = d; st->xdg_cfg = true; st->xdg_serial = ser; xdg_surface_ack_configure(s, ser);
}
static const struct xdg_surface_listener xs_l = { xdg_cfg };
static void top_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) {(void)d;(void)t;(void)w;(void)h;(void)a;}
static void top_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t;}
static const struct xdg_toplevel_listener xt_l = { top_cfg, top_close };
static void layer_cfg(void *d, struct zwlr_layer_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    struct client_state *st = d; (void)w;(void)h; st->layer_cfg = true; st->layer_serial = ser; zwlr_layer_surface_v1_ack_configure(ls, ser);
}
static void layer_closed(void *d, struct zwlr_layer_surface_v1 *ls) {(void)d;(void)ls;}
static const struct zwlr_layer_surface_v1_listener ls_l = { layer_cfg, layer_closed };
static void lock_locked(void *d, struct ext_session_lock_v1 *l) { ((struct client_state *)d)->lock_locked = true; (void)l; }
static void lock_finished(void *d, struct ext_session_lock_v1 *l) { ((struct client_state *)d)->lock_finished = true; (void)l; }
static const struct ext_session_lock_v1_listener lock_l = { lock_locked, lock_finished };
static void lock_surf_cfg(void *d, struct ext_session_lock_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    struct client_state *st = d;
    st->lock_surf_cfg = true; st->lock_surf_serial = ser;
    st->lock_surf_w = w; st->lock_surf_h = h;
    ext_session_lock_surface_v1_ack_configure(ls, ser);
}
static const struct ext_session_lock_surface_v1_listener lsurf_l = { lock_surf_cfg };

static bool connect_all(struct client_state *st) {
    memset(st, 0, sizeof(*st));
    st->dpy = wl_display_connect(NULL);
    if (!st->dpy) return false;
    struct wl_registry *reg = wl_display_get_registry(st->dpy);
    wl_registry_add_listener(reg, &reg_l, st);
    wl_display_roundtrip(st->dpy);
    wl_display_roundtrip(st->dpy);
    if (st->wm) xdg_wm_base_add_listener(st->wm, &wm_l, st);
    return st->comp && st->shm && st->seat && st->out && st->wm && st->layer_shell && st->lock_mgr && st->ftm;
}

static void pump_ms(struct client_state *st, int ms) {
    for (int i = 0; i < ms; i += 20) {
        wl_display_roundtrip(st->dpy);
        usleep(20000);
    }
}

static void map_normal(struct client_state *st, const char *app_id) {
    struct wl_surface *s = wl_compositor_create_surface(st->comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(st->wm, s);
    struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
    xdg_surface_add_listener(xs, &xs_l, st);
    xdg_toplevel_add_listener(xt, &xt_l, st);
    xdg_toplevel_set_app_id(xt, app_id);
    xdg_toplevel_set_title(xt, app_id);
    wl_surface_commit(s);
    for (int i = 0; i < 40 && !st->xdg_cfg; ++i) { wl_display_roundtrip(st->dpy); usleep(10000); }
    struct wl_buffer *b = make_buf(st->shm, 200, 140, 0xff2266aa);
    wl_surface_attach(s, b, 0, 0);
    wl_surface_commit(s);
    pump_ms(st, 120);
}

static void activate_app(struct client_state *st, const char *app_id) {
    for (int i = st->fh_n - 1; i >= 0; --i) {
        if (!strcmp(st->fh_app[i], app_id)) {
            zwlr_foreign_toplevel_handle_v1_activate(st->fh[i], st->seat);
            break;
        }
    }
    pump_ms(st, 120);
}

static int run_lock_holder(bool allow_unlock) {
    struct client_state st;
    if (!connect_all(&st)) return 2;
    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(st.lock_mgr);
    ext_session_lock_v1_add_listener(lock, &lock_l, &st);
    struct wl_surface *ls = wl_compositor_create_surface(st.comp);
    st.lock_surf = ext_session_lock_v1_get_lock_surface(lock, ls, st.out);
    ext_session_lock_surface_v1_add_listener(st.lock_surf, &lsurf_l, &st);
    for (int i = 0; i < 80 && !st.lock_surf_cfg; ++i) { wl_display_roundtrip(st.dpy); usleep(10000); }
    if (!st.lock_surf_cfg) { fprintf(stderr, "lock surface never configured\n"); return 3; }
    int bw = st.lock_surf_w > 0 ? (int)st.lock_surf_w : 1280;
    int bh = st.lock_surf_h > 0 ? (int)st.lock_surf_h : 720;
    struct wl_buffer *b = make_buf(st.shm, bw, bh, 0xff111111);
    wl_surface_attach(ls, b, 0, 0);
    wl_surface_commit(ls);
    for (int i = 0; i < 80 && !(st.lock_locked && st.kbd_focused); ++i) { wl_display_roundtrip(st.dpy); usleep(10000); }
    if (!st.lock_locked) { fprintf(stderr, "lock never emitted locked event\n"); return 4; }
    if (!st.kbd_focused) { fprintf(stderr, "lock surface never received keyboard focus\n"); return 5; }
    puts("LOCK_ACTIVE");
    fflush(stdout);
    if (!allow_unlock) {
        /* Wait until SIGKILLed by parent */
        for (;;) { wl_display_roundtrip(st.dpy); usleep(25000); }
    }
    int wl_fd = wl_display_get_fd(st.dpy);
    char line[64];
    for (;;) {
        wl_display_flush(st.dpy);
        struct pollfd fds[2] = {
            { .fd = STDIN_FILENO, .events = POLLIN },
            { .fd = wl_fd, .events = POLLIN },
        };
        int pr = poll(fds, 2, 100);
        if (pr < 0) break;
        if (fds[1].revents & POLLIN) {
            if (wl_display_dispatch(st.dpy) < 0) break;
        }
        if (fds[0].revents & (POLLIN | POLLHUP)) {
            if (!fgets(line, sizeof(line), stdin)) break;
            if (strncmp(line, "UNLOCK", 6) == 0) {
                ext_session_lock_v1_unlock_and_destroy(lock);
                wl_display_roundtrip(st.dpy);
                ext_session_lock_surface_v1_destroy(st.lock_surf);
                wl_surface_destroy(ls);
                wl_display_roundtrip(st.dpy);
                puts("LOCK_UNLOCKED");
                fflush(stdout);
                return 0;
            }
        }
    }
    return 7;
}

static int run_competing_lock(void) {
    struct client_state st;
    if (!connect_all(&st)) return 2;
    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(st.lock_mgr);
    ext_session_lock_v1_add_listener(lock, &lock_l, &st);
    for (int i = 0; i < 60 && !st.lock_finished && !st.lock_locked; ++i) { wl_display_roundtrip(st.dpy); usleep(10000); }
    if (st.lock_locked || !st.lock_finished) {
        fprintf(stderr, "competing lock not rejected (locked=%d finished=%d)\n", st.lock_locked, st.lock_finished);
        return 6;
    }
    return 0;
}

static int run_rogue_layer(const char *ns) {
    struct client_state st;
    if (!connect_all(&st)) return 2;
    struct wl_surface *s = wl_compositor_create_surface(st.comp);
    st.layer_surf = zwlr_layer_shell_v1_get_layer_surface(st.layer_shell, s, st.out, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ns);
    zwlr_layer_surface_v1_set_size(st.layer_surf, 320, 240);
    zwlr_layer_surface_v1_set_keyboard_interactivity(st.layer_surf, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(st.layer_surf, &ls_l, &st);
    wl_surface_commit(s);
    for (int i = 0; i < 40 && !st.layer_cfg; ++i) { wl_display_roundtrip(st.dpy); usleep(10000); }
    struct wl_buffer *b = make_buf(st.shm, 320, 240, 0xffff0000);
    wl_surface_attach(s, b, 0, 0);
    wl_surface_commit(s);
    pump_ms(&st, 150);
    return 0;
}

static int run_normal_daemon(void) {
    struct client_state st;
    if (!connect_all(&st)) return 2;
    map_normal(&st, "normal.test.app");
    if (!st.kbd_focused) { fprintf(stderr, "normal client failed to get initial focus\n"); return 3; }
    puts("NORMAL_FOCUSED");
    fflush(stdout);
    char line[64];
    while (fgets(line, sizeof(line), stdin)) {
        if (strncmp(line, "CHECK_FOCUS", 11) == 0) {
            pump_ms(&st, 140);
            printf("FOCUS=%d\n", st.kbd_focused ? 1 : 0);
            fflush(stdout);
        } else if (strncmp(line, "TRY_ACTIVATE", 12) == 0) {
            activate_app(&st, "normal.test.app");
            printf("FOCUS=%d\n", st.kbd_focused ? 1 : 0);
            fflush(stdout);
        } else if (strncmp(line, "QUIT", 4) == 0) {
            break;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    if (!strcmp(argv[1], "normal")) return run_normal_daemon();
    if (!strcmp(argv[1], "lock")) return run_lock_holder(false);
    if (!strcmp(argv[1], "lock_unlock")) return run_lock_holder(true);
    if (!strcmp(argv[1], "compete")) return run_competing_lock();
    if (!strcmp(argv[1], "rogue") && argc >= 3) return run_rogue_layer(argv[2]);
    return 1;
}
"""


def start_comp(comp_bin: Path, tmp: Path, extra_env: dict[str, str] | None = None):
    for sub in ("home", "cfg", "data", "state"):
        (tmp / sub).mkdir(exist_ok=True)
    env = {
        "PATH": "/usr/bin:/bin",
        "HOME": str(tmp / "home"),
        "XDG_CONFIG_HOME": str(tmp / "cfg"),
        "XDG_DATA_HOME": str(tmp / "data"),
        "XDG_STATE_HOME": str(tmp / "state"),
        "XDG_RUNTIME_DIR": str(tmp),
        "WLR_BACKENDS": "headless",
        "WLR_RENDERER": "pixman",
        "WLR_LIBINPUT_NO_DEVICES": "1",
        "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-such-system-bus'}",
        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-such-session-bus'}",
    }
    if extra_env:
        env.update(extra_env)
    log = tmp / "comp.log"
    lf = log.open("w", encoding="utf-8")
    comp = subprocess.Popen([str(comp_bin)], env=env, stdout=lf, stderr=subprocess.STDOUT)
    sock = tmp / "wayland-0"
    for _ in range(80):
        if sock.exists():
            break
        time.sleep(0.05)
    assert sock.exists(), f"tinexus-comp failed to start:\n{log.read_text(encoding='utf-8', errors='replace')}"
    return comp, lf, log, {**env, "WAYLAND_DISPLAY": "wayland-0"}


def stop_comp(comp, lf):
    comp.terminate()
    try:
        rc = comp.wait(timeout=4)
    except subprocess.TimeoutExpired:
        comp.kill()
        rc = comp.wait(timeout=2)
    lf.close()
    return rc


def run_missing_lock_bin(comp_bin: Path, client_bin: Path, root: Path) -> int:
    d2 = root / "run_missing_bin"
    d2.mkdir(mode=0o700)
    isolated_bin_dir = d2 / "isolated_bin"
    isolated_bin_dir.mkdir(mode=0o700)
    copied_comp = isolated_bin_dir / "tinexus-comp"
    shutil.copy2(comp_bin, copied_comp)
    copied_comp.chmod(0o755)
    assert not (isolated_bin_dir / "tinexus-lock").exists()
    extra_env: dict[str, str] = {}
    lib_dir = comp_bin.parent.parent / "lib"
    if lib_dir.is_dir():
        extra_env["LD_LIBRARY_PATH"] = str(lib_dir)
    comp2, lf2, log2, cenv2 = start_comp(copied_comp, d2, extra_env)
    normal2 = None
    try:
        normal2 = subprocess.Popen(
            [str(client_bin), "normal"], env=cenv2,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )
        line = normal2.stdout.readline().strip()
        assert line == "NORMAL_FOCUSED", f"missing-bin expected NORMAL_FOCUSED, got {line!r}"
        fifo = d2 / "tinexus" / "comp-cmd.fifo"
        assert fifo.exists(), "comp-cmd.fifo missing"
        with fifo.open("w", encoding="utf-8") as ff:
            ff.write("lock\n")
        time.sleep(0.25)
        normal2.stdin.write("TRY_ACTIVATE\n")
        normal2.stdin.flush()
        f = normal2.stdout.readline().strip()
        assert f == "FOCUS=0", f"FIFO lock without lock binary did not fail closed: {f}"
        normal2.stdin.write("QUIT\n")
        normal2.stdin.flush()
        normal2.wait(timeout=3)
        normal2 = None
    finally:
        if normal2:
            normal2.kill()
            normal2.wait(timeout=2)
        rc2 = stop_comp(comp2, lf2)
        assert rc2 == 0, f"missing-bin compositor exited {rc2}:\n{log2.read_text(errors='replace')[-2000:]}"
    comp2_log = log2.read_text(encoding="utf-8", errors="replace")
    expected_msg = "[LockCtl] Defaulting lock client binary path to '/usr/bin/tinexus-lock'"
    assert expected_msg in comp2_log, f"missing resolved-path warning in log:\n{comp2_log[-2000:]}"
    print("PASS: missing lock binary fails closed and logs default path")
    return 0


def main() -> int:
    missing_bin_only = "--missing-lock-bin" in sys.argv[1:]
    comp_bin = Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.is_file():
        print(f"SKIP: TINEXUS_COMP_BIN not found: {comp_bin}")
        return 77
    if missing_bin_only and Path("/usr/bin/tinexus-lock").exists():
        print("SKIP: /usr/bin/tinexus-lock exists on host; resolve_lock_binary_path() falls back to it")
        return 77
    scanner = shutil.which("wayland-scanner")
    cc = shutil.which("gcc")
    if not scanner or not cc:
        print("SKIP: wayland-scanner or gcc missing")
        return 77
    lock_xml = Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR") or (comp_bin.parent.parent / "protocols"))
    if not lock_xml.exists() or not (proto_dir / "wlr-layer-shell-unstable-v1-protocol.c").exists():
        print("SKIP: required protocol files missing")
        return 77

    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        os.chmod(root, 0o700)
        gen = root / "gen"
        gen.mkdir()
        subprocess.run([scanner, "client-header", str(lock_xml), str(gen / "ext-session-lock-v1-client-protocol.h")], check=True)
        subprocess.run([scanner, "private-code", str(lock_xml), str(gen / "ext-session-lock-v1-protocol.c")], check=True)
        cfile = root / "client.c"
        cfile.write_text(CLIENT_SRC, encoding="utf-8")
        client_bin = root / "client"
        wl_flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "wayland-client"], text=True).split()
        subprocess.run(
            [
                cc, "-O2", str(cfile),
                str(proto_dir / "xdg-shell-protocol.c"),
                str(proto_dir / "wlr-layer-shell-unstable-v1-protocol.c"),
                str(proto_dir / "wlr-foreign-toplevel-management-unstable-v1-protocol.c"),
                str(gen / "ext-session-lock-v1-protocol.c"),
                f"-I{proto_dir}", f"-I{gen}",
                *wl_flags, "-lrt", "-o", str(client_bin),
            ],
            check=True,
        )

        if missing_bin_only:
            return run_missing_lock_bin(comp_bin, client_bin, root)

        # Scenario A: ext-session-lock-v1 + rogue layer-shell + competing lock + unlock + SIGKILL fail-closed + recovery
        # Stage comp beside a harmless stub tinexus-lock so KI-006 respawn after SIGKILL
        # NEVER runs /usr/bin/tinexus-lock or build/debug/bin/tinexus-lock.
        d1 = root / "run1"
        d1.mkdir(mode=0o700)
        iso_bin1 = root / "iso1"
        iso_bin1.mkdir(mode=0o700)
        iso_comp1 = iso_bin1 / comp_bin.name
        shutil.copy2(comp_bin, iso_comp1)
        stub_pids1 = root / "spawned_locks1.pid"
        stub_lock1 = iso_bin1 / "tinexus-lock"
        stub_lock1.write_text(f"#!/bin/sh\necho $$ >> '{stub_pids1}'\nexec sleep 15\n", encoding="utf-8")
        stub_lock1.chmod(0o755)
        extra_env1: dict[str, str] = {}
        lib_dir1 = comp_bin.parent.parent / "lib"
        if lib_dir1.is_dir():
            extra_env1["LD_LIBRARY_PATH"] = str(lib_dir1)
        comp, lf, log, cenv = start_comp(iso_comp1, d1, extra_env1)
        normal = lock_proc = None
        try:
            normal = subprocess.Popen(
                [str(client_bin), "normal"], env=cenv,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            line = normal.stdout.readline().strip()
            assert line == "NORMAL_FOCUSED", f"expected NORMAL_FOCUSED, got {line!r} err={normal.stderr.read()}"

            # 1. Rogue layer-shell surfaces claiming lock namespace must NOT lock out normal client
            for ns in ("lock", "tinexus-lock"):
                r = subprocess.run([str(client_bin), "rogue", ns], env=cenv, capture_output=True, text=True, timeout=10)
                assert r.returncode == 0, f"rogue {ns} failed: {r.stderr}"
                normal.stdin.write("TRY_ACTIVATE\n")
                normal.stdin.flush()
                f = normal.stdout.readline().strip()
                assert f == "FOCUS=1", f"rogue layer-shell '{ns}' locked out normal client: {f}"

            # 2. Real ext-session-lock-v1 takes exclusive focus
            lock_proc = subprocess.Popen(
                [str(client_bin), "lock_unlock"], env=cenv,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            lmsg = lock_proc.stdout.readline().strip()
            assert lmsg == "LOCK_ACTIVE", f"expected LOCK_ACTIVE, got {lmsg!r} err={lock_proc.stderr.read()}"

            # Normal client must have lost focus and must NOT regain it via foreign_toplevel activate
            normal.stdin.write("TRY_ACTIVATE\n")
            normal.stdin.flush()
            f = normal.stdout.readline().strip()
            assert f == "FOCUS=0", f"normal client stole focus while locked: {f}"

            # 3. Competing second lock must be rejected with finished
            cr = subprocess.run([str(client_bin), "compete"], env=cenv, capture_output=True, text=True, timeout=10)
            assert cr.returncode == 0, f"competing lock was not rejected: {cr.stderr}"

            # 4. unlock_and_destroy returns focus directly to the normal client
            lock_proc.stdin.write("UNLOCK\n")
            lock_proc.stdin.flush()
            umsg = lock_proc.stdout.readline().strip()
            assert umsg == "LOCK_UNLOCKED", f"expected LOCK_UNLOCKED, got {umsg!r} err={lock_proc.stderr.read()}"
            assert lock_proc.wait(timeout=3) == 0, "lock_unlock client did not exit 0"
            lock_proc = None
            normal.stdin.write("CHECK_FOCUS\n")
            normal.stdin.flush()
            f = normal.stdout.readline().strip()
            assert f == "FOCUS=1", f"unlock_and_destroy did not return focus to normal client: {f}"

            # 5. SIGKILL lock client without unlocking -> fail-closed: normal client still blocked!
            lock_proc = subprocess.Popen(
                [str(client_bin), "lock"], env=cenv,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            lmsg = lock_proc.stdout.readline().strip()
            assert lmsg == "LOCK_ACTIVE", f"expected second LOCK_ACTIVE, got {lmsg!r} err={lock_proc.stderr.read()}"
            os.kill(lock_proc.pid, signal.SIGKILL)
            lock_proc.wait(timeout=3)
            lock_proc = None
            time.sleep(0.05)
            normal.stdin.write("TRY_ACTIVATE\n")
            normal.stdin.flush()
            f = normal.stdout.readline().strip()
            assert f == "FOCUS=0", f"fail-closed violated after lock client SIGKILL: {f}"

            # 6. Recovery after SIGKILL: new lock client acquires lock and unlock_and_destroy restores focus
            lock_proc = subprocess.Popen(
                [str(client_bin), "lock_unlock"], env=cenv,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            lmsg = lock_proc.stdout.readline().strip()
            assert lmsg == "LOCK_ACTIVE", f"recovery lock client failed to lock after SIGKILL: {lmsg!r} err={lock_proc.stderr.read()}"
            normal.stdin.write("TRY_ACTIVATE\n")
            normal.stdin.flush()
            f = normal.stdout.readline().strip()
            assert f == "FOCUS=0", f"normal client stole focus during recovery lock: {f}"
            lock_proc.stdin.write("UNLOCK\n")
            lock_proc.stdin.flush()
            umsg = lock_proc.stdout.readline().strip()
            assert umsg == "LOCK_UNLOCKED", f"recovery unlock failed: {umsg!r} err={lock_proc.stderr.read()}"
            assert lock_proc.wait(timeout=3) == 0, "recovery lock_unlock client did not exit 0"
            lock_proc = None
            normal.stdin.write("CHECK_FOCUS\n")
            normal.stdin.flush()
            f = normal.stdout.readline().strip()
            assert f == "FOCUS=1", f"recovery unlock_and_destroy did not return focus to normal client: {f}"

            normal.stdin.write("QUIT\n")
            normal.stdin.flush()
            normal.wait(timeout=3)
            normal = None
        finally:
            if lock_proc:
                lock_proc.kill()
                lock_proc.wait(timeout=2)
            if normal:
                normal.kill()
                normal.wait(timeout=2)
            rc = stop_comp(comp, lf)
            if stub_pids1.exists():
                leaked = []
                for line in stub_pids1.read_text(encoding="utf-8", errors="replace").splitlines():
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
                assert not leaked, f"Leaked respawned lock processes: {leaked}"
            assert rc == 0, f"run1 compositor exited {rc}:\n{log.read_text(errors='replace')[-2000:]}"

    print("PASS: session lock fail-closed, unlock, and SIGKILL recovery checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
