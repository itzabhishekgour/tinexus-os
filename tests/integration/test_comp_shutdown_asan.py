#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Isolated headless tinexus-comp safety-net test for shutdown ordering under ASan/UBSan:
  Maps simultaneously:
    - native xdg_toplevel parent
    - xdg_popup anchored to parent
    - xdg_wm_dialog_v1 modal child
    - zwlr_layer_surface_v1 overlay surface
    - a second xdg_toplevel closed right before SIGTERM to overlap fade/diffusion teardown
  Sends SIGTERM, requires clean exit code 0, and fails on any AddressSanitizer,
  LeakSanitizer (when enabled), or UndefinedBehaviorSanitizer report.
"""

import os
import re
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
#include "xdg-dialog-v1-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_output *g_out = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct xdg_wm_dialog_v1 *g_dlg = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static bool g_p_cfg = false, g_c_cfg = false, g_pop_cfg = false, g_layer_cfg = false, g_x_cfg = false;

static int make_shm_fd(size_t sz) {
    char name[64];
    snprintf(name, sizeof(name), "/tx-sd-test-%d-%p", getpid(), (void *)&name);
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

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "wl_output") && !g_out) g_out = wl_registry_bind(r, n, &wl_output_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "xdg_wm_dialog_v1")) g_dlg = wl_registry_bind(r, n, &xdg_wm_dialog_v1_interface, 1);
    else if (!strcmp(i, "zwlr_layer_shell_v1")) g_ls = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, v < 4 ? v : 4);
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
static void pop_cfg(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w, int32_t h) {(void)d;(void)p;(void)x;(void)y;(void)w;(void)h;}
static void pop_done(void *d, struct xdg_popup *p) {(void)d;(void)p;}
static const struct xdg_popup_listener pop_l = { pop_cfg, pop_done };
static void ls_cfg(void *d, struct zwlr_layer_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    (void)w;(void)h; *(bool *)d = true; zwlr_layer_surface_v1_ack_configure(ls, ser);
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
    if (!g_comp || !g_shm || !g_out || !g_wm || !g_dlg || !g_ls) return 3;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);

    /* 1. Parent toplevel */
    struct wl_surface *ps = wl_compositor_create_surface(g_comp);
    struct xdg_surface *pxs = xdg_wm_base_get_xdg_surface(g_wm, ps);
    struct xdg_toplevel *pt = xdg_surface_get_toplevel(pxs);
    xdg_surface_add_listener(pxs, &xs_l, &g_p_cfg);
    xdg_toplevel_add_listener(pt, &xt_l, NULL);
    xdg_toplevel_set_app_id(pt, "shutdown.parent");
    wl_surface_commit(ps);
    for (int i = 0; i < 40 && !g_p_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(ps, make_buf(300, 220, 0xff224466), 0, 0);
    wl_surface_commit(ps);

    /* 2. Modal dialog child */
    struct wl_surface *cs = wl_compositor_create_surface(g_comp);
    struct xdg_surface *cxs = xdg_wm_base_get_xdg_surface(g_wm, cs);
    struct xdg_toplevel *ct = xdg_surface_get_toplevel(cxs);
    xdg_surface_add_listener(cxs, &xs_l, &g_c_cfg);
    xdg_toplevel_add_listener(ct, &xt_l, NULL);
    xdg_toplevel_set_app_id(ct, "shutdown.modal");
    xdg_toplevel_set_parent(ct, pt);
    struct xdg_dialog_v1 *cd = xdg_wm_dialog_v1_get_xdg_dialog(g_dlg, ct);
    xdg_dialog_v1_set_modal(cd);
    wl_surface_commit(cs);
    for (int i = 0; i < 40 && !g_c_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(cs, make_buf(180, 120, 0xff663322), 0, 0);
    wl_surface_commit(cs);

    /* 3. Popup attached to parent */
    struct xdg_positioner *pos = xdg_wm_base_create_positioner(g_wm);
    xdg_positioner_set_size(pos, 120, 80);
    xdg_positioner_set_anchor_rect(pos, 10, 10, 40, 24);
    struct wl_surface *pops = wl_compositor_create_surface(g_comp);
    struct xdg_surface *popxs = xdg_wm_base_get_xdg_surface(g_wm, pops);
    struct xdg_popup *pop = xdg_surface_get_popup(popxs, pxs, pos);
    xdg_surface_add_listener(popxs, &xs_l, &g_pop_cfg);
    xdg_popup_add_listener(pop, &pop_l, NULL);
    wl_surface_commit(pops);
    for (int i = 0; i < 40 && !g_pop_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(pops, make_buf(120, 80, 0xff336633), 0, 0);
    wl_surface_commit(pops);

    /* 4. Layer surface */
    struct wl_surface *ls = wl_compositor_create_surface(g_comp);
    struct zwlr_layer_surface_v1 *lss = zwlr_layer_shell_v1_get_layer_surface(g_ls, ls, g_out, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "shutdown-panel");
    zwlr_layer_surface_v1_set_size(lss, 200, 32);
    zwlr_layer_surface_v1_set_anchor(lss, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
    zwlr_layer_surface_v1_add_listener(lss, &ls_l, &g_layer_cfg);
    wl_surface_commit(ls);
    for (int i = 0; i < 40 && !g_layer_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(ls, make_buf(200, 32, 0xff444444), 0, 0);
    wl_surface_commit(ls);

    /* 5. Transient window destroyed just before compositor SIGTERM */
    struct wl_surface *xs = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xxs = xdg_wm_base_get_xdg_surface(g_wm, xs);
    struct xdg_toplevel *xt = xdg_surface_get_toplevel(xxs);
    xdg_surface_add_listener(xxs, &xs_l, &g_x_cfg);
    xdg_toplevel_add_listener(xt, &xt_l, NULL);
    xdg_toplevel_set_app_id(xt, "shutdown.closing");
    wl_surface_commit(xs);
    for (int i = 0; i < 40 && !g_x_cfg; ++i) { wl_display_roundtrip(dpy); usleep(10000); }
    wl_surface_attach(xs, make_buf(160, 120, 0xff888822), 0, 0);
    wl_surface_commit(xs);
    wl_display_roundtrip(dpy);

    puts("ALL_MAPPED");
    fflush(stdout);
    usleep(50000);
    xdg_toplevel_destroy(xt);
    xdg_surface_destroy(xxs);
    wl_surface_destroy(xs);
    wl_display_flush(dpy);
    puts("CLOSING_SENT");
    fflush(stdout);

    for (;;) { wl_display_roundtrip(dpy); usleep(25000); }
}
"""

SANITIZER_RE = re.compile(
    r"ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:|UndefinedBehaviorSanitizer|SUMMARY: (Address|Leak|UndefinedBehavior)Sanitizer"
)


def main() -> int:
    comp_bin = Path(os.environ.get("TINEXUS_COMP_ASAN_BIN") or os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.is_file():
        print(f"SKIP: compositor binary not found: {comp_bin}")
        return 77
    scanner = shutil.which("wayland-scanner")
    cc = shutil.which("gcc")
    dlg_xml = Path("/usr/share/wayland-protocols/staging/xdg-dialog/xdg-dialog-v1.xml")
    proto_dir = Path(os.environ.get("TINEXUS_PROTO_DIR") or (comp_bin.parent.parent / "protocols"))
    if not scanner or not cc or not dlg_xml.exists() or not (proto_dir / "wlr-layer-shell-unstable-v1-protocol.c").exists():
        print("SKIP: required protocol files missing")
        return 77

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        os.chmod(tmp, 0o700)
        for sub in ("home", "cfg", "data", "state", "gen"):
            (tmp / sub).mkdir()
        gen = tmp / "gen"
        subprocess.run([scanner, "client-header", str(dlg_xml), str(gen / "xdg-dialog-v1-client-protocol.h")], check=True)
        subprocess.run([scanner, "private-code", str(dlg_xml), str(gen / "xdg-dialog-v1-protocol.c")], check=True)
        cfile = tmp / "client.c"
        cfile.write_text(CLIENT_SRC, encoding="utf-8")
        client_bin = tmp / "client"
        wl_flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "wayland-client"], text=True).split()
        subprocess.run(
            [
                cc, "-O2", str(cfile),
                str(proto_dir / "xdg-shell-protocol.c"),
                str(proto_dir / "wlr-layer-shell-unstable-v1-protocol.c"),
                str(gen / "xdg-dialog-v1-protocol.c"),
                f"-I{proto_dir}", f"-I{gen}",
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
            "ASAN_OPTIONS": os.environ.get("ASAN_OPTIONS", "detect_leaks=0:halt_on_error=1:abort_on_error=1"),
            "UBSAN_OPTIONS": os.environ.get("UBSAN_OPTIONS", "print_stacktrace=1:halt_on_error=1"),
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
                l1 = client.stdout.readline().strip()
                assert l1 == "ALL_MAPPED", f"expected ALL_MAPPED, got {l1!r} err={client.stderr.read()}"
                l2 = client.stdout.readline().strip()
                assert l2 == "CLOSING_SENT", f"expected CLOSING_SENT, got {l2!r}"
                # Trigger SIGTERM right during active teardown/diffusion window
                comp.terminate()
                try:
                    rc = comp.wait(timeout=6)
                except subprocess.TimeoutExpired:
                    comp.kill()
                    comp.wait(timeout=2)
                    raise AssertionError(f"tinexus-comp hung on SIGTERM:\n{log.read_text(errors='replace')[-2500:]}")
            finally:
                if client:
                    client.kill()
                    client.wait(timeout=2)

        text = log.read_text(encoding="utf-8", errors="replace")
        match = SANITIZER_RE.search(text)
        if match:
            print(text[-4000:], file=sys.stderr)
            raise AssertionError(f"sanitizer error during shutdown: {match.group(0)}")
        assert rc == 0, f"tinexus-comp exited with {rc}:\n{text[-2500:]}"

    print(f"PASS: clean shutdown with active surfaces (bin={comp_bin.name})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
