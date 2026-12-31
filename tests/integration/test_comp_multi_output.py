#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp safety-net test for multi-output wiring:
  1. Launches headless tinexus-comp with WLR_HEADLESS_OUTPUTS=2.
  2. Verifies client receives 2 distinct wl_output globals with valid geometry,
     mode (width/height > 0), and done events.
  3. Verifies zwlr_output_manager_v1 global is advertised.
  4. Anchors a zwlr_layer_surface_v1 on EACH output and verifies both configure.
  5. Maps an xdg_toplevel, toggles fullscreen via comp-cmd.fifo, confirms output_enter
     and clean SIGTERM shutdown (exit code 0).
  Note: runtime output disable/enable and hot-unplug require wlr-output-management
  XML (not available locally) or real DRM hardware; tracked in manual checklist.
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
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

struct out_info {
    struct wl_output *o;
    uint32_t name;
    int32_t x, y, w, h;
    bool got_geom, got_mode, got_done;
};

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_ftm = NULL;
static bool g_has_out_mgr = false;
static struct out_info g_outs[4];
static int g_out_n = 0;
static int g_layer_cfg_n = 0;
static bool g_xdg_cfg = false;
static int g_output_enters = 0;

static int make_shm_fd(size_t sz) {
    char name[64];
    snprintf(name, sizeof(name), "/tx-out-test-%d-%p", getpid(), (void *)&name);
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

static void o_geom(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                   int32_t sub, const char *make, const char *model, int32_t tr) {
    struct out_info *oi = d; (void)o;(void)pw;(void)ph;(void)sub;(void)make;(void)model;(void)tr;
    oi->x = x; oi->y = y; oi->got_geom = true;
}
static void o_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t ref) {
    struct out_info *oi = d; (void)o;(void)flags;(void)ref;
    oi->w = w; oi->h = h; oi->got_mode = true;
}
static void o_done(void *d, struct wl_output *o) { ((struct out_info *)d)->got_done = true; (void)o; }
static void o_scale(void *d, struct wl_output *o, int32_t s) {(void)d;(void)o;(void)s;}
static const struct wl_output_listener out_l = { o_geom, o_mode, o_done, o_scale };

static void fh_t(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *t) {(void)d;(void)h;(void)t;}
static void fh_a(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *a) {(void)d;(void)h;(void)a;}
static void fh_oe(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o; g_output_enters++;}
static void fh_ol(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {(void)d;(void)h;(void)o;}
static void fh_s(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *a) {(void)d;(void)h;(void)a;}
static void fh_d(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_c(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {(void)d;(void)h;}
static void fh_p(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *p) {(void)d;(void)h;(void)p;}
static const struct zwlr_foreign_toplevel_handle_v1_listener fh_l = { fh_t, fh_a, fh_oe, fh_ol, fh_s, fh_d, fh_c, fh_p };
static void ftm_top(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)d;(void)m; zwlr_foreign_toplevel_handle_v1_add_listener(h, &fh_l, NULL);
}
static void ftm_fin(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {(void)d;(void)m;}
static const struct zwlr_foreign_toplevel_manager_v1_listener ftm_l = { ftm_top, ftm_fin };

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "zwlr_layer_shell_v1")) g_ls = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "zwlr_output_manager_v1")) g_has_out_mgr = true;
    else if (!strcmp(i, "zwlr_foreign_toplevel_manager_v1")) {
        g_ftm = wl_registry_bind(r, n, &zwlr_foreign_toplevel_manager_v1_interface, v < 3 ? v : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(g_ftm, &ftm_l, NULL);
    } else if (!strcmp(i, "wl_output") && g_out_n < 4) {
        struct out_info *oi = &g_outs[g_out_n++];
        memset(oi, 0, sizeof(*oi));
        oi->name = n;
        oi->o = wl_registry_bind(r, n, &wl_output_interface, v < 2 ? v : 2);
        wl_output_add_listener(oi->o, &out_l, oi);
    }
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) {(void)d;(void)r;(void)n;}
static const struct wl_registry_listener reg_l = { reg_global, reg_rem };
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) {(void)d; xdg_wm_base_pong(wm, s);}
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_cfg(void *d, struct xdg_surface *s, uint32_t ser) {(void)d; g_xdg_cfg = true; xdg_surface_ack_configure(s, ser);}
static const struct xdg_surface_listener xs_l = { xs_cfg };
static void xt_cfg(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *a) {(void)d;(void)t;(void)w;(void)h;(void)a;}
static void xt_close(void *d, struct xdg_toplevel *t) {(void)d;(void)t;}
static const struct xdg_toplevel_listener xt_l = { xt_cfg, xt_close };
static void ls_cfg(void *d, struct zwlr_layer_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    (void)d;(void)w;(void)h; g_layer_cfg_n++; zwlr_layer_surface_v1_ack_configure(ls, ser);
}
static void ls_closed(void *d, struct zwlr_layer_surface_v1 *ls) {(void)d;(void)ls;}
static const struct zwlr_layer_surface_v1_listener ls_l = { ls_cfg, ls_closed };

int main(void) {
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm || !g_wm || !g_ls || !g_ftm) {
        fprintf(stderr, "missing core globals\n");
        return 3;
    }
    if (!g_has_out_mgr) {
        fprintf(stderr, "zwlr_output_manager_v1 global missing\n");
        return 4;
    }
    if (g_out_n < 2) {
        fprintf(stderr, "expected 2 wl_outputs, got %d\n", g_out_n);
        return 5;
    }
    for (int i = 0; i < 2; ++i) {
        if (!g_outs[i].got_geom || !g_outs[i].got_mode || !g_outs[i].got_done || g_outs[i].w <= 0 || g_outs[i].h <= 0) {
            fprintf(stderr, "output %d incomplete (geom=%d mode=%d done=%d %dx%d)\n",
                    i, g_outs[i].got_geom, g_outs[i].got_mode, g_outs[i].got_done, g_outs[i].w, g_outs[i].h);
            return 6;
        }
    }
    if (g_outs[0].name == g_outs[1].name) {
        fprintf(stderr, "duplicate wl_output global name %u\n", g_outs[0].name);
        return 7;
    }
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    /* Pin a layer surface on each output */
    for (int i = 0; i < 2; ++i) {
        struct wl_surface *ls = wl_compositor_create_surface(g_comp);
        struct zwlr_layer_surface_v1 *lss = zwlr_layer_shell_v1_get_layer_surface(g_ls, ls, g_outs[i].o, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "multi-out-bar");
        zwlr_layer_surface_v1_set_size(lss, 0, 28);
        zwlr_layer_surface_v1_set_anchor(lss, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_add_listener(lss, &ls_l, NULL);
        wl_surface_commit(ls);
    }
    for (int i = 0; i < 50 && g_layer_cfg_n < 2; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    if (g_layer_cfg_n < 2) {
        fprintf(stderr, "expected 2 layer configures across outputs, got %d\n", g_layer_cfg_n);
        return 8;
    }

    /* Map toplevel and verify output_enter */
    struct wl_surface *s = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, s);
    struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    xdg_toplevel_add_listener(xt, &xt_l, NULL);
    xdg_toplevel_set_app_id(xt, "multi.out.app");
    wl_surface_commit(s);
    for (int i = 0; i < 40 && !g_xdg_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(s, make_buf(320, 240, 0xff227755), 0, 0);
    wl_surface_commit(s);
    for (int i = 0; i < 40 && g_output_enters < 1; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    if (g_output_enters < 1) {
        fprintf(stderr, "toplevel never received foreign_toplevel output_enter\n");
        return 9;
    }
    puts("MULTI_OUT_OK");
    fflush(stdout);
    for (;;) { wl_display_roundtrip(dpy); usleep(25000); }
}
"""


def main() -> int:
    comp_bin = Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.is_file():
        print(f"SKIP: TINEXUS_COMP_BIN not found: {comp_bin}")
        return 77
    cc = shutil.which("gcc")
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR") or (comp_bin.parent.parent / "protocols"))
    if not cc or not (proto_dir / "wlr-layer-shell-unstable-v1-protocol.c").exists():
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
                str(proto_dir / "wlr-layer-shell-unstable-v1-protocol.c"),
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
            "WLR_HEADLESS_OUTPUTS": "2",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-such-system-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-such-session-bus'}",
        }
        log = tmp / "comp.log"
        client = None
        with log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(comp_bin)], env=comp_env, stdout=lf, stderr=subprocess.STDOUT)
            try:
                sock = tmp / "wayland-0"
                for _ in range(80):
                    if sock.exists():
                        break
                    time.sleep(0.05)
                assert sock.exists(), f"tinexus-comp failed to start:\n{log.read_text(errors='replace')}"
                client = subprocess.Popen(
                    [str(client_bin)],
                    env={**comp_env, "WAYLAND_DISPLAY": "wayland-0"},
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                )
                line = client.stdout.readline().strip()
                assert line == "MULTI_OUT_OK", f"expected MULTI_OUT_OK, got {line!r} err={client.stderr.read()}"
                fifo = tmp / "tinexus" / "comp-cmd.fifo"
                if fifo.exists():
                    with fifo.open("w", encoding="utf-8") as ff:
                        ff.write("fullscreen\n")
                    time.sleep(0.15)
            finally:
                if client:
                    client.kill()
                    client.wait(timeout=2)
                comp.terminate()
                try:
                    rc = comp.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    comp.kill()
                    rc = comp.wait(timeout=2)
        assert rc == 0, f"tinexus-comp exited {rc}:\n{log.read_text(errors='replace')[-2000:]}"
        comp_log_text = log.read_text(encoding="utf-8", errors="replace")
        assert "2560x720" in comp_log_text, f"expected side-by-side 2560x720 layout in comp log:\n{comp_log_text[-2000:]}"

    print("PASS: multi-output bring-up, layout, layer pinning, and teardown passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
