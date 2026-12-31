#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp safety-net test for xdg_toplevel window state lifecycle:
  1. set_maximized -> maximized=1; unset_maximized -> maximized=0
  2. set_fullscreen -> fullscreen=1; unset_fullscreen -> fullscreen=0
  3. set_minimized -> minimized=1; foreign_toplevel.activate -> minimized=0 & activated=1
  4. foreign_toplevel.close -> closed=1
  5. Clean SIGTERM exit (0)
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
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_ftm = NULL;
static struct zwlr_foreign_toplevel_handle_v1 *g_fh = NULL;

static bool g_xdg_cfg = false;
static bool g_fh_max = false, g_fh_fs = false, g_fh_min = false, g_fh_act = false, g_fh_closed = false;
static bool g_got_close = false;

static int make_shm_fd(size_t sz) {
    char name[64];
    snprintf(name, sizeof(name), "/tx-ws-test-%d-%p", getpid(), (void *)&name);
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

static void fh_t(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {(void)d;(void)h;(void)t;}
static void fh_a(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *a) {(void)d;(void)h;(void)a;}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *st) {
    (void)d;(void)h;
    g_fh_max = g_fh_fs = g_fh_min = g_fh_act = false;
    uint32_t *x;
    wl_array_for_each(x, st) {
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED) g_fh_max = true;
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_FULLSCREEN) g_fh_fs = true;
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED) g_fh_min = true;
        if (*x == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED) g_fh_act = true;
    }
}
static void fh_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h; g_fh_closed = true;}
static void fh_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = { fh_t, fh_a, fh_oe, fh_ol, fh_state, fh_done, fh_closed, fh_parent };
static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)d;(void)m; g_fh = h; zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, NULL);
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "wl_seat")) g_seat = wl_registry_bind(r, n, &wl_seat_interface, 1);
    else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "zwlr_foreign_toplevel_manager_v1")) {
        g_ftm = wl_registry_bind(r, n, &zwlr_foreign_toplevel_manager_v1_interface, v < 3 ? v : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(g_ftm, &ftm_l, NULL);
    }
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_cfg(void *d, struct xdg_surface *s, uint32_t ser) {(void)d; g_xdg_cfg = true; xdg_surface_ack_configure(s, ser);}
static const struct xdg_surface_listener xs_l = { xs_cfg };
static void xt_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) {(void)d;(void)t;(void)w;(void)h;(void)a;}
static void xt_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t; g_got_close = true;}
static const struct xdg_toplevel_listener xt_l = { xt_cfg, xt_close };

static bool wait_cond(struct wl_display *dpy, bool *flag, bool expected) {
    for (int i = 0; i < 60; ++i) {
        wl_display_roundtrip(dpy);
        if (*flag == expected) return true;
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
    if (!g_comp || !g_shm || !g_seat || !g_wm || !g_ftm) return 3;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    struct wl_surface *s = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, s);
    struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    xdg_toplevel_add_listener(xt, &xt_l, NULL);
    xdg_toplevel_set_app_id(xt, "state.test.app");
    wl_surface_commit(s);
    if (!wait_cond(dpy, &g_xdg_cfg, true)) { fprintf(stderr, "no xdg configure\n"); return 4; }
    wl_surface_attach(s, make_buf(320, 220, 0xff335577), 0, 0);
    wl_surface_commit(s);
    for (int i = 0; i < 40 && !g_fh; ++i) { wl_display_roundtrip(dpy); usleep(15000); }
    if (!g_fh) { fprintf(stderr, "no foreign_toplevel handle\n"); return 5; }

    /* Maximize / Unmaximize */
    xdg_toplevel_set_maximized(xt);
    if (!wait_cond(dpy, &g_fh_max, true)) { fprintf(stderr, "maximize failed\n"); return 6; }
    xdg_toplevel_unset_maximized(xt);
    if (!wait_cond(dpy, &g_fh_max, false)) { fprintf(stderr, "unmaximize failed\n"); return 7; }

    /* Fullscreen / Unfullscreen */
    xdg_toplevel_set_fullscreen(xt, NULL);
    if (!wait_cond(dpy, &g_fh_fs, true)) { fprintf(stderr, "fullscreen failed\n"); return 8; }
    xdg_toplevel_unset_fullscreen(xt);
    if (!wait_cond(dpy, &g_fh_fs, false)) { fprintf(stderr, "unfullscreen failed\n"); return 9; }

    /* Minimize / Restore via foreign_toplevel activate */
    xdg_toplevel_set_minimized(xt);
    if (!wait_cond(dpy, &g_fh_min, true)) { fprintf(stderr, "minimize failed\n"); return 10; }
    zwlr_foreign_toplevel_handle_v1_activate(g_fh, g_seat);
    if (!wait_cond(dpy, &g_fh_min, false)) { fprintf(stderr, "restore from minimize failed\n"); return 11; }
    if (!wait_cond(dpy, &g_fh_act, true)) { fprintf(stderr, "reactivate failed\n"); return 12; }

    /* Close: foreign_toplevel.close asks client to close via xdg_toplevel.close */
    zwlr_foreign_toplevel_handle_v1_close(g_fh);
    if (!wait_cond(dpy, &g_got_close, true)) { fprintf(stderr, "xdg_toplevel.close never arrived\n"); return 13; }
    xdg_toplevel_destroy(xt);
    xdg_surface_destroy(xs);
    wl_surface_destroy(s);
    if (!wait_cond(dpy, &g_fh_closed, true)) { fprintf(stderr, "foreign_toplevel.closed never arrived\n"); return 14; }

    puts("STATE_LIFECYCLE_OK");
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

    print("PASS: window state lifecycle safety-net checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
