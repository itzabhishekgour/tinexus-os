#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp safety-net test for focus transitions & popup unconstrain:
  1. Map two xdg_toplevel windows A and B; verify keyboard focus moves A -> B -> A
     via zwlr_foreign_toplevel_handle_v1.activate.
  2. Create an xdg_popup anchored past the bottom-right edge of the output; assert
     compositor sends xdg_popup.configure with constrained coordinates inside the
     output bounds (so popup is never placed off-screen).
  3. Destroy parent window A and verify compositor stays alive and exits 0 on SIGTERM.
"""

import os
import shutil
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
#include <sys/mman.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct wl_keyboard *g_kbd = NULL;
static struct wl_output *g_out = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_ftm = NULL;

static struct zwlr_foreign_toplevel_handle_v1 *g_fh[8];
static char g_fh_app[8][64];
static int g_fh_n = 0;

static int32_t g_out_w = 0, g_out_h = 0;
static struct wl_surface *g_focused = NULL;
static bool g_cfg_a = false, g_cfg_b = false, g_pop_xs_cfg = false, g_pop_cfg = false;
static int32_t g_pop_x = 0, g_pop_y = 0, g_pop_w = 0, g_pop_h = 0;

static int make_shm_fd(size_t sz) {
    char name[64];
    snprintf(name, sizeof(name), "/tx-fp-test-%d-%p", getpid(), (void *)&name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return -1;
    shm_unlink(name);
    if (ftruncate(fd, (off_t)sz) < 0) { close(fd); return -1; }
    return fd;
}
static struct wl_buffer *make_buf(int w, int h, uint32_t c) {
    int stride = w * 4; size_t sz = (size_t)stride * (size_t)h;
    int fd = make_shm_fd(sz); if (fd < 0) return NULL;
    uint32_t *px = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { close(fd); return NULL; }
    for (int i = 0; i < w * h; ++i) px[i] = c;
    munmap(px, sz);
    struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)sz);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool); close(fd);
    return buf;
}

static void kbd_km(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t sz) {(void)d;(void)k;(void)f;(void)sz; if (fd >= 0) close(fd);}
static void kbd_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *a) {(void)d;(void)k;(void)s;(void)a; g_focused = sf;}
static void kbd_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) {(void)d;(void)k;(void)s; if (g_focused == sf) g_focused = NULL;}
static void kbd_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t, uint32_t key, uint32_t st) {(void)d;(void)k;(void)s;(void)t;(void)key;(void)st;}
static void kbd_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t dp, uint32_t lt, uint32_t lk, uint32_t g) {(void)d;(void)k;(void)s;(void)dp;(void)lt;(void)lk;(void)g;}
static void kbd_rep(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) {(void)d;(void)k;(void)r;(void)dl;}
static const struct wl_keyboard_listener kbd_l = { kbd_km, kbd_enter, kbd_leave, kbd_key, kbd_mods, kbd_rep };
static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g_kbd) {
        g_kbd = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(g_kbd, &kbd_l, NULL);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) {(void)d;(void)s;(void)n;}
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void o_geom(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub, const char *mk, const char *md, int32_t tr) {(void)d;(void)o;(void)x;(void)y;(void)pw;(void)ph;(void)sub;(void)mk;(void)md;(void)tr;}
static void o_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {(void)d;(void)o;(void)f;(void)r; g_out_w = w; g_out_h = h;}
static void o_done(void *d, struct wl_output *o) {(void)d;(void)o;}
static void o_scale(void *d, struct wl_output *o, int32_t s) {(void)d;(void)o;(void)s;}
static const struct wl_output_listener out_l = { o_geom, o_mode, o_done, o_scale };

static void fh_t(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {(void)d;(void)h;(void)t;}
static void fh_a(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *a) {
    (void)d;
    for (int i = 0; i < g_fh_n; ++i) if (g_fh[i] == h) snprintf(g_fh_app[i], sizeof(g_fh_app[i]), "%s", a ? a : "");
}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_s(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *a) {(void)d;(void)h;(void)a;}
static void fh_d(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_c(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_p(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = { fh_t, fh_a, fh_oe, fh_ol, fh_s, fh_d, fh_c, fh_p };
static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)d;(void)m;
    if (g_fh_n < 8) {
        g_fh[g_fh_n] = h; g_fh_app[g_fh_n][0] = 0;
        zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, NULL);
        g_fh_n++;
    }
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "wl_output") && !g_out) {
        g_out = wl_registry_bind(r, n, &wl_output_interface, v < 2 ? v : 2);
        wl_output_add_listener(g_out, &out_l, NULL);
    } else if (!strcmp(i, "wl_seat")) {
        g_seat = wl_registry_bind(r, n, &wl_seat_interface, v < 5 ? v : 5);
        wl_seat_add_listener(g_seat, &seat_l, NULL);
    } else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "zwlr_foreign_toplevel_manager_v1")) {
        g_ftm = wl_registry_bind(r, n, &zwlr_foreign_toplevel_manager_v1_interface, v < 3 ? v : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(g_ftm, &ftm_l, NULL);
    }
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_cfg(void *d, struct xdg_surface *s, uint32_t ser) { *(bool *)d = true; xdg_surface_ack_configure(s, ser); }
static const struct xdg_surface_listener xs_l = { xs_cfg };
static void xt_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) {(void)d;(void)t;(void)w;(void)h;(void)a;}
static void xt_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t;}
static const struct xdg_toplevel_listener xt_l = { xt_cfg, xt_close };
static void pop_cfg(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)d;(void)p; g_pop_cfg = true; g_pop_x = x; g_pop_y = y; g_pop_w = w; g_pop_h = h;
}
static void pop_done(void *d, struct xdg_popup *p) {(void)d;(void)p;}
static const struct xdg_popup_listener pop_l = { pop_cfg, pop_done };

static struct zwlr_foreign_toplevel_handle_v1 *find_fh(const char *app) {
    for (int i = g_fh_n - 1; i >= 0; --i) if (!strcmp(g_fh_app[i], app)) return g_fh[i];
    return NULL;
}

static bool wait_focus(struct wl_display *dpy, struct wl_surface *target) {
    for (int i = 0; i < 60; ++i) {
        wl_display_roundtrip(dpy);
        if (g_focused == target) return true;
        usleep(15000);
    }
    return false;
}

int main(void) {
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm || !g_seat || !g_out || !g_wm || !g_ftm || g_out_w <= 0 || g_out_h <= 0) return 3;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    /* Window A */
    struct wl_surface *sa = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xsa = xdg_wm_base_get_xdg_surface(g_wm, sa);
    struct xdg_toplevel *xta = xdg_surface_get_toplevel(xsa);
    xdg_surface_add_listener(xsa, &xs_l, &g_cfg_a);
    xdg_toplevel_add_listener(xta, &xt_l, NULL);
    xdg_toplevel_set_app_id(xta, "focus.win.a");
    wl_surface_commit(sa);
    for (int i = 0; i < 40 && !g_cfg_a; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(sa, make_buf(320, 220, 0xff224488), 0, 0);
    wl_surface_commit(sa);
    if (!wait_focus(dpy, sa)) { fprintf(stderr, "window A did not get focus\n"); return 4; }

    /* Window B */
    struct wl_surface *sb = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xsb = xdg_wm_base_get_xdg_surface(g_wm, sb);
    struct xdg_toplevel *xtb = xdg_surface_get_toplevel(xsb);
    xdg_surface_add_listener(xsb, &xs_l, &g_cfg_b);
    xdg_toplevel_add_listener(xtb, &xt_l, NULL);
    xdg_toplevel_set_app_id(xtb, "focus.win.b");
    wl_surface_commit(sb);
    for (int i = 0; i < 40 && !g_cfg_b; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(sb, make_buf(320, 220, 0xff884422), 0, 0);
    wl_surface_commit(sb);
    if (!wait_focus(dpy, sb)) { fprintf(stderr, "window B did not steal focus on map\n"); return 5; }

    /* Focus transition B -> A via foreign_toplevel activate */
    struct zwlr_foreign_toplevel_handle_v1 *fha = find_fh("focus.win.a");
    if (!fha) { fprintf(stderr, "foreign handle for A missing\n"); return 6; }
    zwlr_foreign_toplevel_handle_v1_activate(fha, g_seat);
    if (!wait_focus(dpy, sa)) { fprintf(stderr, "focus did not return to A\n"); return 7; }

    /* Popup anchored far beyond the bottom-right output edge (must be constrained back) */
    struct xdg_positioner *pos = xdg_wm_base_create_positioner(g_wm);
    xdg_positioner_set_size(pos, 240, 180);
    xdg_positioner_set_anchor_rect(pos, g_out_w + 400, g_out_h + 400, 20, 20);
    xdg_positioner_set_constraint_adjustment(
        pos, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
    struct wl_surface *sp = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xsp = xdg_wm_base_get_xdg_surface(g_wm, sp);
    struct xdg_popup *pop = xdg_surface_get_popup(xsp, xsa, pos);
    xdg_surface_add_listener(xsp, &xs_l, &g_pop_xs_cfg);
    xdg_popup_add_listener(pop, &pop_l, NULL);
    wl_surface_commit(sp);
    for (int i = 0; i < 40 && !(g_pop_cfg && g_pop_xs_cfg); ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    if (!g_pop_cfg) { fprintf(stderr, "popup never configured\n"); return 8; }
    if (g_pop_x >= g_out_w || g_pop_y >= g_out_h) {
        fprintf(stderr, "popup was NOT constrained (x=%d y=%d out=%dx%d)\n", g_pop_x, g_pop_y, g_out_w, g_out_h);
        return 9;
    }

    wl_surface_attach(sp, make_buf(240, 180, 0xff228844), 0, 0);
    wl_surface_commit(sp);
    wl_display_roundtrip(dpy);

    /* Destroy popup and parent A cleanly; focus should return to B */
    xdg_popup_destroy(pop);
    xdg_surface_destroy(xsp);
    wl_surface_destroy(sp);
    xdg_toplevel_destroy(xta);
    xdg_surface_destroy(xsa);
    wl_surface_destroy(sa);
    if (!wait_focus(dpy, sb)) { fprintf(stderr, "focus did not fall back to B after A destroyed\n"); return 10; }

    printf("FOCUS_POPUPS_OK pop=(%d,%d,%dx%d) out=%dx%d\n", g_pop_x, g_pop_y, g_pop_w, g_pop_h, g_out_w, g_out_h);
    return 0;
}
"""


def main() -> int:
    comp_bin = Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.is_file():
        print(f"SKIP: TINEXUS_COMP_BIN not found: {comp_bin}")
        return 77
    cc = shutil.which("gcc")
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR") or (comp_bin.parent.parent / "protocols"))
    if not cc or not (proto_dir / "wlr-foreign-toplevel-management-unstable-v1-protocol.c").exists():
        print("SKIP: gcc or protocol files missing")
        return 77

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        os.chmod(tmp, 0o700)
        for sub in ("home", "cfg", "data", "state"):
            (tmp / sub).mkdir()
        cfile = tmp / "client.c"
        cfile.write_text(CLIENT_SRC, encoding="utf-8")
        client_bin = tmp / "client"
        wl_flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "wayland-client"], text=True).split()
        subprocess.run(
            [
                cc, "-O2", str(cfile),
                str(proto_dir / "xdg-shell-protocol.c"),
                str(proto_dir / "wlr-foreign-toplevel-management-unstable-v1-protocol.c"),
                f"-I{proto_dir}",
                *wl_flags, "-lrt", "-o", str(client_bin),
            ],
            check=True,
        )

        comp_env = {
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
        log = tmp / "comp.log"
        with log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(comp_bin)], env=comp_env, stdout=lf, stderr=subprocess.STDOUT)
            try:
                sock = tmp / "wayland-0"
                for _ in range(80):
                    if sock.exists():
                        break
                    time.sleep(0.05)
                assert sock.exists(), f"tinexus-comp failed to start:\n{log.read_text(errors='replace')}"
                res = subprocess.run(
                    [str(client_bin)],
                    env={**comp_env, "WAYLAND_DISPLAY": "wayland-0"},
                    capture_output=True, text=True, timeout=20,
                )
                print(res.stdout, end="")
                if res.returncode != 0:
                    print(res.stderr, file=sys.stderr)
                    print(log.read_text(errors="replace")[-2000:], file=sys.stderr)
                    return res.returncode
            finally:
                comp.terminate()
                try:
                    rc = comp.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    comp.kill()
                    rc = comp.wait(timeout=2)
        assert rc == 0, f"tinexus-comp exited {rc}:\n{log.read_text(errors='replace')[-2000:]}"

    print("PASS: focus transitions and popup unconstrain safety-net checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
