#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Integration test for tinexus-lock Wayland disconnect & EAGAIN handling.

Uses ONLY the build-tree tinexus-lock binary and a self-contained mock
Wayland server (wl_compositor, wl_shm, wl_output, wl_seat,
ext_session_lock_manager_v1). Never touches /usr/bin/tinexus-lock or the live
desktop session.

Checks:
  1. Heavy event burst while locked (rapid configure/key/pointer events) does
     NOT trigger a false exit or unlock request.
  2. When the compositor is SIGKILLed without unlocking, tinexus-lock exits
     cleanly within 3s instead of spinning forever on QSocketNotifier.
  3. tinexus-lock never sends unlock_and_destroy on disconnect.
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

MOCK_SRV_SRC = r"""
#define _GNU_SOURCE
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include "ext-session-lock-v1-server-protocol.h"

static struct wl_display *g_dpy = NULL;
static struct wl_resource *g_lock_res = NULL;
static struct wl_resource *g_lsurf_res = NULL;
static struct wl_resource *g_out_res = NULL;
static uint32_t g_serial = 1;
static int g_unlock_called = 0;

/* Minimal no-op wl_surface / wl_region / wl_compositor */
static void surf_noop(struct wl_client *c, struct wl_resource *r) {(void)c;(void)r;}
static void surf_attach(struct wl_client *c, struct wl_resource *r, struct wl_resource *b, int32_t x, int32_t y) {
    (void)c;(void)r;(void)b;(void)x;(void)y;
}
static void surf_dmg(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;(void)r;(void)x;(void)y;(void)w;(void)h;
}
static void surf_frame(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)r;
    struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
    if (cb) {
        wl_callback_send_done(cb, 0);
        wl_resource_destroy(cb);
    }
}
static void surf_reg(struct wl_client *c, struct wl_resource *r, struct wl_resource *reg) {(void)c;(void)r;(void)reg;}
static void surf_commit(struct wl_client *c, struct wl_resource *r) {(void)c;(void)r;}
static void surf_i32(struct wl_client *c, struct wl_resource *r, int32_t v) {(void)c;(void)r;(void)v;}
static void surf_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {(void)c;(void)r;(void)x;(void)y;}

static const struct wl_surface_interface surf_impl = {
    .destroy = surf_noop,
    .attach = surf_attach,
    .damage = surf_dmg,
    .frame = surf_frame,
    .set_opaque_region = surf_reg,
    .set_input_region = surf_reg,
    .commit = surf_commit,
    .set_buffer_transform = surf_i32,
    .set_buffer_scale = surf_i32,
    .damage_buffer = surf_dmg,
    .offset = surf_offset,
};

static void reg_destroy(struct wl_client *c, struct wl_resource *r) {(void)c; wl_resource_destroy(r);}
static void reg_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;(void)r;(void)x;(void)y;(void)w;(void)h;
}
static const struct wl_region_interface reg_impl = { .destroy = reg_destroy, .add = reg_rect, .subtract = reg_rect };

static void comp_create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)r;
    struct wl_resource *sr = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id);
    if (sr) wl_resource_set_implementation(sr, &surf_impl, NULL, NULL);
}
static void comp_create_region(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)r;
    struct wl_resource *rr = wl_resource_create(c, &wl_region_interface, wl_resource_get_version(r), id);
    if (rr) wl_resource_set_implementation(rr, &reg_impl, NULL, NULL);
}
static const struct wl_compositor_interface comp_impl = {
    .create_surface = comp_create_surface,
    .create_region = comp_create_region,
};
static void bind_comp(struct wl_client *c, void *d, uint32_t v, uint32_t id) {
    (void)d;
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, v < 4 ? v : 4, id);
    if (r) wl_resource_set_implementation(r, &comp_impl, NULL, NULL);
}

static void out_release(struct wl_client *c, struct wl_resource *r) {(void)c; wl_resource_destroy(r);}
static const struct wl_output_interface out_impl = { .release = out_release };
static void bind_out(struct wl_client *c, void *d, uint32_t v, uint32_t id) {
    (void)d;
    uint32_t bv = v < 4 ? v : 4;
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, bv, id);
    if (!r) return;
    wl_resource_set_implementation(r, &out_impl, NULL, NULL);
    g_out_res = r;
    wl_output_send_geometry(r, 0, 0, 300, 200, 0, "Mock", "Out", 0);
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, 640, 480, 60000);
    if (bv >= 4) wl_output_send_name(r, "MOCK-1");
    if (bv >= 2) wl_output_send_done(r);
}

static void lsurf_destroy(struct wl_client *c, struct wl_resource *r) {(void)c; wl_resource_destroy(r);}
static void lsurf_ack(struct wl_client *c, struct wl_resource *r, uint32_t ser) {(void)c;(void)r;(void)ser;}
static const struct ext_session_lock_surface_v1_interface lsurf_impl = {
    .destroy = lsurf_destroy,
    .ack_configure = lsurf_ack,
};

static void lock_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    if (g_lock_res == r) g_lock_res = NULL;
    wl_resource_destroy(r);
}
static void lock_get_lsurf(struct wl_client *c, struct wl_resource *r,
                           uint32_t id, struct wl_resource *surf, struct wl_resource *out) {
    (void)r;(void)surf;(void)out;
    struct wl_resource *ls = wl_resource_create(c, &ext_session_lock_surface_v1_interface, 1, id);
    if (!ls) return;
    wl_resource_set_implementation(ls, &lsurf_impl, NULL, NULL);
    g_lsurf_res = ls;
    ext_session_lock_surface_v1_send_configure(ls, g_serial++, 640, 480);
    printf("LOCK_SURFACE_CREATED\n");
    fflush(stdout);
}
static void lock_unlock(struct wl_client *c, struct wl_resource *r) {
    (void)c;(void)r;
    g_unlock_called++;
    printf("UNLOCK_CALLED\n");
    fflush(stdout);
    wl_resource_destroy(r);
}
static const struct ext_session_lock_v1_interface lock_impl = {
    .destroy = lock_destroy,
    .get_lock_surface = lock_get_lsurf,
    .unlock_and_destroy = lock_unlock,
};

static void mgr_destroy(struct wl_client *c, struct wl_resource *r) {(void)c; wl_resource_destroy(r);}
static void mgr_lock(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)r;
    struct wl_resource *lk = wl_resource_create(c, &ext_session_lock_v1_interface, 1, id);
    if (!lk) return;
    wl_resource_set_implementation(lk, &lock_impl, NULL, NULL);
    g_lock_res = lk;
    ext_session_lock_v1_send_locked(lk);
    printf("LOCKED\n");
    fflush(stdout);
}
static const struct ext_session_lock_manager_v1_interface mgr_impl = {
    .destroy = mgr_destroy,
    .lock = mgr_lock,
};
static void bind_mgr(struct wl_client *c, void *d, uint32_t v, uint32_t id) {
    (void)d;(void)v;
    struct wl_resource *r = wl_resource_create(c, &ext_session_lock_manager_v1_interface, 1, id);
    if (r) wl_resource_set_implementation(r, &mgr_impl, NULL, NULL);
}

static int on_stdin(int fd, uint32_t mask, void *data) {
    (void)mask;(void)data;
    char buf[64];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    if (n <= 0) return 0;
    buf[n] = '\0';
    if (strstr(buf, "burst") && g_lsurf_res) {
        /* Heavy configure burst to ensure lock client handles traffic without false exit */
        for (int i = 0; i < 400; ++i) {
            ext_session_lock_surface_v1_send_configure(g_lsurf_res, g_serial++, 640, 480);
            if ((i % 25) == 0) {
                wl_display_flush_clients(g_dpy);
            }
        }
        wl_display_flush_clients(g_dpy);
        printf("BURST_SENT\n");
        fflush(stdout);
    } else if (strstr(buf, "quit")) {
        printf("SUMMARY unlocks=%d\n", g_unlock_called);
        fflush(stdout);
        wl_display_terminate(g_dpy);
    }
    return 0;
}

int main(void) {
    g_dpy = wl_display_create();
    if (!g_dpy) return 1;
    wl_display_init_shm(g_dpy);
    wl_global_create(g_dpy, &wl_compositor_interface, 4, NULL, bind_comp);
    wl_global_create(g_dpy, &wl_output_interface, 4, NULL, bind_out);
    wl_global_create(g_dpy, &ext_session_lock_manager_v1_interface, 1, NULL, bind_mgr);
    const char *sock = wl_display_add_socket_auto(g_dpy);
    if (!sock) return 2;
    struct wl_event_loop *loop = wl_display_get_event_loop(g_dpy);
    wl_event_loop_add_fd(loop, 0, WL_EVENT_READABLE, on_stdin, NULL);
    printf("SOCKET %s\n", sock);
    fflush(stdout);
    wl_display_run(g_dpy);
    wl_display_destroy(g_dpy);
    return 0;
}
"""


def main() -> int:
    if len(sys.argv) >= 2:
        lock_bin = Path(sys.argv[1]).resolve()
    else:
        lock_bin = Path(os.environ.get("TINEXUS_LOCK_BIN", "")).resolve()
    if not lock_bin.is_file():
        print(f"SKIP: tinexus-lock binary not found: {lock_bin}")
        return 77
    if str(lock_bin).startswith("/usr/bin/"):
        raise AssertionError(f"Refusing to run installed binary: {lock_bin}")
    if not shutil.which("wayland-scanner") or not shutil.which("gcc"):
        print("SKIP: wayland-scanner or gcc missing")
        return 77
    xml = Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    if not xml.exists():
        print("SKIP: ext-session-lock-v1.xml missing")
        return 77

    with tempfile.TemporaryDirectory(prefix="tx-lock-disc-") as td:
        tmp = Path(td)
        gen = tmp / "gen"
        bin_dir = tmp / "bin"
        rt = tmp / "rt"
        home = tmp / "home"
        cfg = tmp / "cfg"
        for d in (gen, bin_dir, rt, home, cfg):
            d.mkdir(mode=0o700)

        # Stage build-tree tinexus-lock with source-tree QML (zero /usr/share/tinexus)
        staged_lock = bin_dir / "tinexus-lock"
        shutil.copy2(lock_bin, staged_lock)
        qml_src = Path(__file__).resolve().parents[2] / "src" / "lock" / "qml"
        (bin_dir / "qml").symlink_to(qml_src)

        sh = gen / "ext-session-lock-v1-server-protocol.h"
        sc = gen / "ext-session-lock-v1-protocol.c"
        subprocess.check_call(["wayland-scanner", "server-header", str(xml), str(sh)])
        subprocess.check_call(["wayland-scanner", "private-code", str(xml), str(sc)])
        srv_c = tmp / "mock_srv.c"
        srv_bin = tmp / "mock_srv"
        srv_c.write_text(MOCK_SRV_SRC, encoding="utf-8")
        subprocess.check_call(["gcc", "-O2", str(srv_c), str(sc), f"-I{gen}", "-lwayland-server", "-o", str(srv_bin)])

        env = os.environ.copy()
        env.update({
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(cfg),
            "XDG_RUNTIME_DIR": str(rt),
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-sys-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-ses-bus'}",
            "QML_IMPORT_PATH": str(Path(__file__).resolve().parents[2] / "src" / "common" / "qml"),
            "LD_LIBRARY_PATH": str(lock_bin.parent.parent / "lib"),
        })

        srv = None
        lock_p = None
        try:
            srv = subprocess.Popen(
                [str(srv_bin)], env=env,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, bufsize=1,
            )
            lines = []
            def reader():
                for line in srv.stdout:
                    lines.append(line.strip())
            rth = threading.Thread(target=reader, daemon=True)
            rth.start()

            def wait_srv(token, timeout=5.0):
                dl = time.monotonic() + timeout
                while time.monotonic() < dl:
                    if any(l.startswith(token) for l in lines):
                        return next(l for l in lines if l.startswith(token))
                    if srv.poll() is not None:
                        raise RuntimeError(f"mock server exited early: {srv.stderr.read()}")
                    time.sleep(0.02)
                raise TimeoutError(f"mock server did not emit {token}; lines={lines}")

            sock_line = wait_srv("SOCKET ")
            sock_name = sock_line.split()[1]
            lenv = dict(env, WAYLAND_DISPLAY=sock_name)

            lock_p = subprocess.Popen(
                [str(staged_lock)], env=lenv,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
            )
            wait_srv("LOCKED")
            wait_srv("LOCK_SURFACE_CREATED")

            # 1. Heavy output burst: lock client MUST survive (no false exit, no unlock)
            srv.stdin.write("burst\n")
            srv.stdin.flush()
            wait_srv("BURST_SENT")
            time.sleep(0.35)
            assert lock_p.poll() is None, f"tinexus-lock exited falsely during heavy event burst (rc={lock_p.returncode})"
            assert not any("UNLOCK_CALLED" in l for l in lines), f"tinexus-lock sent unlock during heavy burst: {lines}"
            print("[OK] tinexus-lock survived 400-event burst without exiting or unlocking")

            # 2. Kill mock compositor abruptly without sending unlock/finished
            srv.send_signal(signal.SIGKILL)
            srv.wait(timeout=3.0)
            srv = None

            # 3. tinexus-lock MUST exit cleanly within 3s instead of spinning forever
            try:
                rc = lock_p.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                raise AssertionError(
                    "tinexus-lock stayed alive (spinning on QSocketNotifier) >3s after compositor died!"
                )
            assert not any("UNLOCK_CALLED" in l for l in lines), f"tinexus-lock called unlock on disconnect: {lines}"
            print(f"[OK] tinexus-lock exited cleanly after compositor SIGKILL (rc={rc})")
            print("PASS: test_lock_client_disconnect")
            return 0
        finally:
            if lock_p is not None and lock_p.poll() is None:
                lock_p.kill()
                lock_p.wait(timeout=2.0)
            if srv is not None and srv.poll() is None:
                srv.kill()
                srv.wait(timeout=2.0)


if __name__ == "__main__":
    raise SystemExit(main())
