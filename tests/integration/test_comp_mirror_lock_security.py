#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless integration test for Mirror mode + session lock fail-closed security.

Verifies that a mirrored output NEVER exposes unlocked desktop/window pixels:
  1. Unlocked Mirror mode displays pixels from the primary output (red window).
  2. When locked via ext-session-lock-v1 (lock client paints green), the mirrored
     output contains ZERO red window pixels (no leak from last_backdrop_buffer).
  3. When the lock client is SIGKILLed without unlocking, the mirrored output
     remains fail-closed with ZERO red window pixels.
  4. When the mirrored output is unplugged and replugged while still locked, it
     still contains ZERO red window pixels.
"""

import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TINEXUS_IPC_MAGIC = 0x544E5853
TINEXUS_IPC_VERSION_1 = 0x0100
MSG_DISPLAY_SET_PROJECTION = 0x0083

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
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static struct ext_session_lock_manager_v1 *g_lock_mgr = NULL;
static struct wl_output *g_outs[4];
static int g_n_outs = 0;

static bool g_cfg = false;
static uint32_t g_cfg_w = 0, g_cfg_h = 0;
static bool g_locked = false;

static struct wl_buffer *make_buf(int w, int h, uint32_t argb) {
    size_t sz = (size_t)w * (size_t)h * 4;
    char name[64];
    snprintf(name, sizeof(name), "/tx-mlock-%d-%p", getpid(), (void *)&name);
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

static void reg_global(void *d, struct wl_registry *r, uint32_t n, const char *i, uint32_t v) {
    (void)d;
    if (!strcmp(i, "wl_compositor")) g_comp = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "wl_shm")) g_shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
    else if (!strcmp(i, "zwlr_layer_shell_v1")) g_ls = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, v < 4 ? v : 4);
    else if (!strcmp(i, "ext_session_lock_manager_v1")) g_lock_mgr = wl_registry_bind(r, n, &ext_session_lock_manager_v1_interface, 1);
    else if (!strcmp(i, "wl_output") && g_n_outs < 4) g_outs[g_n_outs++] = wl_registry_bind(r, n, &wl_output_interface, v < 3 ? v : 3);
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
static void ls_cfg(void *d, struct zwlr_layer_surface_v1 *s, uint32_t ser, uint32_t w, uint32_t h) {(void)d; g_cfg = true; g_cfg_w = w; g_cfg_h = h; zwlr_layer_surface_v1_ack_configure(s, ser);}
static void ls_closed(void *d, struct zwlr_layer_surface_v1 *s) {(void)d;(void)s;}
static const struct zwlr_layer_surface_v1_listener ls_l = { ls_cfg, ls_closed };
static void lock_locked(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; g_locked = true; fprintf(stderr, "LOCKED\n"); fflush(stderr);}
static void lock_finished(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; fprintf(stderr, "FINISHED\n"); fflush(stderr); exit(5);}
static const struct ext_session_lock_v1_listener lock_l = { lock_locked, lock_finished };
struct lsurf_ctx { struct wl_surface *s; bool done; };
static void lsurf_cfg(void *d, struct ext_session_lock_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    struct lsurf_ctx *c = (struct lsurf_ctx *)d;
    ext_session_lock_surface_v1_ack_configure(ls, ser);
    int bw = w > 0 ? (int)w : 800;
    int bh = h > 0 ? (int)h : 600;
    struct wl_buffer *b = make_buf(bw, bh, 0xFF20C040);
    wl_surface_attach(c->s, b, 0, 0);
    wl_surface_damage(c->s, 0, 0, bw, bh);
    wl_surface_commit(c->s);
    c->done = true;
}
static const struct ext_session_lock_surface_v1_listener lsurf_l = { lsurf_cfg };

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "win";
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm) return 3;

    if (!strcmp(mode, "win")) {
        if (!g_wm) return 3;
        xdg_wm_base_add_listener(g_wm, &wm_l, NULL);
        struct wl_surface *s = wl_compositor_create_surface(g_comp);
        struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, s);
        xdg_surface_add_listener(xs, &xs_l, NULL);
        struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
        xdg_toplevel_add_listener(xt, &xt_l, NULL);
        xdg_toplevel_set_app_id(xt, "mirror-red-win");
        xdg_toplevel_set_fullscreen(xt, NULL);
        wl_surface_commit(s);
        for (int i = 0; i < 30 && !g_cfg; ++i) wl_display_roundtrip(dpy);
        struct wl_buffer *b = make_buf(1280, 720, 0xFFE02020);
        wl_surface_attach(s, b, 0, 0);
        wl_surface_damage(s, 0, 0, 1280, 720);
        wl_surface_commit(s);
        wl_display_flush(dpy);
        fprintf(stderr, "WIN_READY\n"); fflush(stderr);
        while (wl_display_dispatch(dpy) >= 0) {}
    } else if (!strcmp(mode, "overlay")) {
        if (!g_ls) return 3;
        struct wl_surface *s = wl_compositor_create_surface(g_comp);
        struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(
            g_ls, s, g_n_outs > 0 ? g_outs[0] : NULL,
            ZWLR_LAYER_SHELL_V1_LAYER_TOP, "tinexus-test-overlay");
        zwlr_layer_surface_v1_set_size(ls, 0, 80);
        zwlr_layer_surface_v1_set_anchor(ls,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_add_listener(ls, &ls_l, NULL);
        wl_surface_commit(s);
        for (int i = 0; i < 30 && !g_cfg; ++i) wl_display_roundtrip(dpy);
        int bw = g_cfg_w > 0 ? (int)g_cfg_w : 1280;
        int bh = g_cfg_h > 0 ? (int)g_cfg_h : 80;
        struct wl_buffer *b = make_buf(bw, bh, 0xFF00E0E0);
        wl_surface_attach(s, b, 0, 0);
        wl_surface_damage(s, 0, 0, bw, bh);
        wl_surface_commit(s);
        wl_display_flush(dpy);
        fprintf(stderr, "OVERLAY_READY\n"); fflush(stderr);
        while (wl_display_dispatch(dpy) >= 0) {}
    } else if (!strcmp(mode, "lock")) {
        if (!g_lock_mgr || g_n_outs == 0) return 3;
        struct ext_session_lock_v1 *lk = ext_session_lock_manager_v1_lock(g_lock_mgr);
        ext_session_lock_v1_add_listener(lk, &lock_l, NULL);
        struct lsurf_ctx ctxs[4];
        memset(ctxs, 0, sizeof(ctxs));
        for (int i = 0; i < g_n_outs; ++i) {
            ctxs[i].s = wl_compositor_create_surface(g_comp);
            struct ext_session_lock_surface_v1 *ls =
                ext_session_lock_v1_get_lock_surface(lk, ctxs[i].s, g_outs[i]);
            ext_session_lock_surface_v1_add_listener(ls, &lsurf_l, &ctxs[i]);
        }
        wl_display_flush(dpy);
        while (wl_display_dispatch(dpy) >= 0) {}
    }
    return 0;
}
"""


def send_projection(sock_path: Path, mode: int, preferred_external: str = ""):
    ext_b = preferred_external.encode("utf-8")[:63].ljust(64, b"\x00")
    payload = struct.pack("<B3s64s", mode, b"\x00\x00\x00", ext_b)
    hdr = struct.pack("<IHHHIII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, MSG_DISPLAY_SET_PROJECTION, 0, 1, len(payload), 0)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(3.0)
        s.connect(str(sock_path))
        s.sendall(hdr + payload)
        time.sleep(0.15)


def send_fifo(fifo_path: Path, cmd: str):
    with open(fifo_path, "wb", buffering=0) as f:
        f.write((cmd + "\n").encode("utf-8"))


def wait_file(path: Path, timeout: float = 4.0) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 0:
            return True
        time.sleep(0.05)
    return False


def parse_layout(path: Path):
    outs = []
    for ln in path.read_text(encoding="utf-8", errors="replace").splitlines():
        parts = ln.split("|")
        if parts[0] == "out":
            outs.append({
                "name": parts[1],
                "enabled": parts[2] == "1",
                "w": int(parts[7]),
                "h": int(parts[8]),
                "primary": parts[9] == "1",
            })
    return outs


def count_colors_ppm(path: Path):
    data = path.read_bytes()
    idx = 0
    tokens = []
    while len(tokens) < 4:
        while idx < len(data) and data[idx:idx + 1].isspace():
            idx += 1
        start = idx
        while idx < len(data) and not data[idx:idx + 1].isspace():
            idx += 1
        tokens.append(data[start:idx].decode("ascii"))
    # skip single whitespace after maxval
    if idx < len(data) and data[idx:idx + 1].isspace():
        idx += 1
    w, h = int(tokens[1]), int(tokens[2])
    rgb = data[idx:]
    red = green = cyan = black = 0
    step = max(1, (w * h) // 40000)
    total = 0
    for px_i in range(0, w * h, step):
        off = px_i * 3
        if off + 2 >= len(rgb):
            break
        r, g, b = rgb[off], rgb[off + 1], rgb[off + 2]
        total += 1
        if r > 180 and g < 80 and b < 80:
            red += 1
        elif g > 150 and r < 80 and b < 100:
            green += 1
        elif g > 180 and b > 180 and r < 80:
            cyan += 1
        elif r < 15 and g < 15 and b < 15:
            black += 1
    return {"w": w, "h": h, "total": total, "red": red, "green": green, "cyan": cyan, "black": black}


def find_bins_and_protos(repo: Path):
    comp = Path(os.environ.get("TINEXUS_COMP_BIN", repo / "build/debug/bin/tinexus-comp"))
    if not comp.exists():
        comp = repo / "build/debug/src/comp/tinexus-comp"
    ipcd = Path(os.environ.get("TINEXUS_IPCD_BIN", repo / "build/debug/bin/tinexus-ipcd"))
    if not ipcd.exists():
        ipcd = repo / "build/debug/src/ipcd/tinexus-ipcd"
    proto_dir = comp.parent.parent / "protocols"
    if not (proto_dir / "xdg-shell-client-protocol.h").exists():
        proto_dir = repo / "build/debug/protocols"
    return comp, ipcd, proto_dir


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    comp, ipcd, proto_dir = find_bins_and_protos(repo)
    if not comp.exists() or not ipcd.exists():
        print(f"SKIP: comp/ipcd binary not found ({comp}, {ipcd})", file=sys.stderr)
        return 77
    scanner = shutil.which("wayland-scanner")
    ext_lock_xml = Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    if not scanner or not ext_lock_xml.exists():
        print("SKIP: wayland-scanner or ext-session-lock-v1.xml not found", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx_mirror_lock_") as tmp:
        tdir = Path(tmp)
        home = tdir / "home"
        rt = tdir / "rt"
        tx_rt = rt / "tinexus"
        home.mkdir()
        tx_rt.mkdir(parents=True, mode=0o700)
        os.chmod(rt, 0o700)

        gen_dir = tdir / "gen"
        gen_dir.mkdir()
        proto_sources = []
        xml_map = {
            "xdg-shell": repo / "protocols/xdg-shell.xml",
            "wlr-layer-shell-unstable-v1": repo / "protocols/wlr-layer-shell-unstable-v1.xml",
            "ext-session-lock-v1": ext_lock_xml,
        }
        for pname, xml_path in xml_map.items():
            hdr = gen_dir / f"{pname}-client-protocol.h"
            src = gen_dir / f"{pname}-protocol.c"
            subprocess.check_call([scanner, "client-header", str(xml_path), str(hdr)])
            subprocess.check_call([scanner, "private-code", str(xml_path), str(src)])
            proto_sources.append(str(src))

        c_src = tdir / "client.c"
        c_bin = tdir / "client"
        c_src.write_text(CLIENT_SRC, encoding="utf-8")
        cc = subprocess.run([
            "cc", "-O1", "-o", str(c_bin), str(c_src),
            *proto_sources,
            f"-I{gen_dir}", "-lwayland-client", "-lrt",
        ], capture_output=True, text=True)
        if cc.returncode != 0:
            print(f"SKIP: failed to compile test client: {cc.stderr}", file=sys.stderr)
            return 77

        # Isolate tinexus-comp beside a harmless stub tinexus-lock so KI-006 respawn
        # NEVER runs /usr/bin/tinexus-lock or build/debug/bin/tinexus-lock.
        iso_bin = tdir / "bin"
        iso_bin.mkdir(mode=0o700)
        iso_comp = iso_bin / comp.name
        shutil.copy2(comp, iso_comp)
        stub_pids = tdir / "spawned_locks.pid"
        stub_lock = iso_bin / "tinexus-lock"
        stub_lock.write_text(f"#!/bin/sh\necho $$ >> '{stub_pids}'\nexec sleep 15\n", encoding="utf-8")
        stub_lock.chmod(0o755)

        env = os.environ.copy()
        env.update({
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(home / ".config"),
            "XDG_DATA_HOME": str(home / ".local/share"),
            "XDG_STATE_HOME": str(home / ".local/state"),
            "XDG_RUNTIME_DIR": str(rt),
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tdir}/no-dbus",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tdir}/no-session-dbus",
            "WLR_BACKENDS": "headless",
            "WLR_HEADLESS_OUTPUTS": "2",
            "WLR_RENDERER": "pixman",
            "TINEXUS_NO_XWAYLAND": "1",
        })
        ipcd_env = dict(env, LD_LIBRARY_PATH=str(ipcd.parent.parent / "lib"))
        comp_env = dict(env, LD_LIBRARY_PATH=str(comp.parent.parent / "lib"))

        log_path = tdir / "comp.log"
        procs = []
        with open(log_path, "wb") as logf:
            ipcd_proc = subprocess.Popen([str(ipcd)], env=ipcd_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            procs.append(ipcd_proc)
            ipc_sock = tx_rt / "ipc.sock"
            if not wait_file(ipc_sock, timeout=4.0):
                deadline = time.monotonic() + 4.0
                while time.monotonic() < deadline and not ipc_sock.exists():
                    time.sleep(0.05)
            if not ipc_sock.exists():
                raise RuntimeError("tinexus-ipcd did not create ipc.sock")

            comp_proc = subprocess.Popen([str(iso_comp)], env=comp_env, stdout=logf, stderr=subprocess.STDOUT)
            procs.append(comp_proc)
            try:
                sock_name = None
                fifo = tx_rt / "comp-cmd.fifo"
                deadline = time.monotonic() + 8.0
                while time.monotonic() < deadline:
                    ws = sorted(p.name for p in rt.glob("wayland-*") if not p.name.endswith(".lock"))
                    if ws and fifo.exists():
                        sock_name = ws[0]
                        break
                    time.sleep(0.05)
                if not sock_name:
                    raise RuntimeError("compositor failed to start sockets")
                env["WAYLAND_DISPLAY"] = sock_name
                time.sleep(0.2)

                layout_p = tdir / "layout.txt"
                send_fifo(fifo, f"dump_layout {layout_p}")
                if not wait_file(layout_p):
                    raise RuntimeError("dump_layout timed out")
                outs = parse_layout(layout_p)
                if len(outs) < 2:
                    raise RuntimeError(f"expected 2 outputs, got {outs}")
                prim = next((o["name"] for o in outs if o["primary"]), outs[0]["name"])
                sec = next((o["name"] for o in outs if o["name"] != prim), outs[1]["name"])
                print(f"[INFO] prim={prim} sec={sec}")

                win_p = subprocess.Popen([str(c_bin), "win"], env=env, stderr=subprocess.PIPE, text=True)
                procs.append(win_p)
                ov_p = subprocess.Popen([str(c_bin), "overlay"], env=env, stderr=subprocess.PIPE, text=True)
                procs.append(ov_p)
                assert win_p.stderr.readline().strip() == "WIN_READY", "win not ready"
                assert ov_p.stderr.readline().strip() == "OVERLAY_READY", "overlay not ready"

                # Enter Mirror mode (projection=1)
                send_projection(ipc_sock, 1)
                time.sleep(0.35)

                # Capture unlocked mirror frame after pumping primary first
                prim_u = tdir / "prim_unlocked.ppm"
                sec_u = tdir / "sec_unlocked.ppm"
                send_fifo(fifo, f"dump_output_frame {prim} {prim_u}")
                wait_file(prim_u)
                time.sleep(0.2)
                send_fifo(fifo, f"dump_output_frame {sec} {sec_u}")
                if not wait_file(sec_u):
                    raise RuntimeError("unlocked mirror frame dump timed out")
                cu = count_colors_ppm(sec_u)
                print(f"[INFO] unlocked mirror: {cu}")
                if cu["red"] == 0:
                    raise AssertionError(f"expected red window pixels on unlocked mirror, got {cu}")

                # 1. Lock session via ext-session-lock-v1
                lock_p = subprocess.Popen([str(c_bin), "lock"], env=env, stderr=subprocess.PIPE, text=True)
                procs.append(lock_p)
                line = lock_p.stderr.readline().strip()
                if line != "LOCKED":
                    raise RuntimeError(f"lock client failed: {line!r}")
                time.sleep(0.35)

                prim_l = tdir / "prim_locked.ppm"
                sec_l = tdir / "sec_locked.ppm"
                send_fifo(fifo, f"dump_output_frame {prim} {prim_l}")
                wait_file(prim_l)
                time.sleep(0.2)
                send_fifo(fifo, f"dump_output_frame {sec} {sec_l}")
                if not wait_file(sec_l):
                    raise RuntimeError("locked mirror frame dump timed out")
                cl = count_colors_ppm(sec_l)
                print(f"[INFO] locked mirror: {cl}")
                if cl["red"] > 0:
                    raise AssertionError(f"SECURITY LEAK: mirrored output exposed {cl['red']} red window samples while locked! {cl}")

                # 2. Kill lock client without unlocking (fail-closed)
                lock_p.send_signal(signal.SIGKILL)
                lock_p.wait(timeout=3.0)
                time.sleep(0.35)
                sec_k = tdir / "sec_killed.ppm"
                send_fifo(fifo, f"dump_output_frame {sec} {sec_k}")
                if not wait_file(sec_k):
                    raise RuntimeError("post-kill mirror frame dump timed out")
                ck = count_colors_ppm(sec_k)
                print(f"[INFO] post-kill locked mirror: {ck}")
                if ck["red"] > 0:
                    raise AssertionError(f"SECURITY LEAK: mirrored output exposed {ck['red']} red window samples after lock client SIGKILL! {ck}")

                # 3. Unplug & replug secondary while still locked
                send_fifo(fifo, f"hotplug_remove {sec}")
                time.sleep(0.25)
                send_fifo(fifo, "hotplug_add 800 600")
                time.sleep(0.35)
                layout2 = tdir / "layout2.txt"
                send_fifo(fifo, f"dump_layout {layout2}")
                wait_file(layout2)
                outs2 = parse_layout(layout2)
                sec2 = next((o["name"] for o in outs2 if o["name"] != prim), None)
                if sec2:
                    send_projection(ipc_sock, 1)
                    time.sleep(0.35)
                    sec_r = tdir / "sec_replug.ppm"
                    send_fifo(fifo, f"dump_output_frame {sec2} {sec_r}")
                    if not wait_file(sec_r):
                        raise RuntimeError("replug locked mirror frame dump timed out")
                    cr = count_colors_ppm(sec_r)
                    print(f"[INFO] replug locked mirror ({sec2}): {cr}")
                    if cr["red"] > 0:
                        raise AssertionError(f"SECURITY LEAK: replugged mirrored output exposed {cr['red']} red window samples while locked! {cr}")

                print("PASS: integration_test_comp_mirror_lock_security")
                return 0
            finally:
                comp_rc = None
                if comp_proc.poll() is None:
                    comp_proc.terminate()
                    try:
                        comp_rc = comp_proc.wait(timeout=3.0)
                    except subprocess.TimeoutExpired:
                        comp_proc.kill()
                        comp_rc = comp_proc.wait(timeout=2.0)
                else:
                    comp_rc = comp_proc.returncode
                for p in reversed(procs):
                    if p.poll() is None:
                        p.terminate()
                for p in reversed(procs):
                    try:
                        p.wait(timeout=3.0)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        p.wait(timeout=2.0)
                if stub_pids.exists():
                    leaked = []
                    for line in stub_pids.read_text(encoding="utf-8", errors="replace").splitlines():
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
                if comp_rc is not None and comp_rc != 0:
                    raise AssertionError(f"tinexus-comp exited with {comp_rc} while mirroring+locked:\n{log_path.read_text(errors='replace')[-2500:]}")


if __name__ == "__main__":
    raise SystemExit(main())
