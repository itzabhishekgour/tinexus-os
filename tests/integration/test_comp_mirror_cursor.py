#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless integration test for Mirror mode cursor position and lock balance.

Uses two different aspect ratios (1280x720 16:9 primary mirrored to 800x600 4:3
secondary -> letterbox box {x=0, y=75, w=800, h=450}) and a bright yellow
32x32 custom client cursor (hotspot 0,0) on a dark-blue background:
  1. Warps pointer to (640, 360) -> on 800x600 mirror, expects EXACTLY ONE
     yellow cursor at (400, 300), NOT at raw (640, 360).
  2. Warps pointer to (1100, 100) (outside raw 800x600!) -> expects EXACTLY
     ONE yellow cursor at (687, 137) inside letterbox y=[75, 525].
  3. Locks session via ext-session-lock-v1 -> expects cursor still visible
     EXACTLY ONCE at (687, 137) on mirrored lock screen.
  4. Checks wlr_output->software_cursor_locks == 1 on both outputs while
     mirroring, then toggles Mirror <-> Extend 5 times and verifies both
     outputs end with software_cursor_locks == 0.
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
MSG_DISPLAY_LAYOUT_APPLY = 0x008D
K_MAX_DISPLAY_LAYOUT_OUTPUTS = 8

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
#include "ext-session-lock-v1-client-protocol.h"

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct wl_seat *g_seat = NULL;
static struct wl_pointer *g_ptr = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct ext_session_lock_manager_v1 *g_lock_mgr = NULL;
static struct wl_output *g_outs[4];
static int g_n_outs = 0;

static struct wl_surface *g_cursor_surf = NULL;
static struct wl_buffer *g_cursor_buf = NULL;
static bool g_cfg = false;

static struct wl_buffer *make_buf(int w, int h, uint32_t argb) {
    size_t sz = (size_t)w * (size_t)h * 4;
    char name[64];
    snprintf(name, sizeof(name), "/tx-mcur-%d-%p", getpid(), (void *)&name);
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

static void ptr_enter(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)s; (void)x; (void)y;
    if (g_cursor_surf && g_cursor_buf) {
        fprintf(stderr, "PTR_ENTER\n"); fflush(stderr);
        wl_surface_attach(g_cursor_surf, g_cursor_buf, 0, 0);
        wl_surface_damage(g_cursor_surf, 0, 0, 32, 32);
        wl_surface_commit(g_cursor_surf);
        wl_pointer_set_cursor(p, ser, g_cursor_surf, 0, 0);
    }
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t ser, struct wl_surface *s) {(void)d;(void)p;(void)ser;(void)s;}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {(void)d;(void)p;(void)t;(void)x;(void)y;}
static void ptr_btn(void *d, struct wl_pointer *p, uint32_t ser, uint32_t t, uint32_t b, uint32_t st) {(void)d;(void)p;(void)ser;(void)t;(void)b;(void)st;}
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {(void)d;(void)p;(void)t;(void)a;(void)v;}
static void ptr_frame(void *d, struct wl_pointer *p) {(void)d;(void)p;}
static void ptr_axis_src(void *d, struct wl_pointer *p, uint32_t src) {(void)d;(void)p;(void)src;}
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {(void)d;(void)p;(void)t;(void)a;}
static void ptr_axis_disc(void *d, struct wl_pointer *p, uint32_t a, int32_t d2) {(void)d;(void)p;(void)a;(void)d2;}
static const struct wl_pointer_listener ptr_l = {
    ptr_enter, ptr_leave, ptr_motion, ptr_btn, ptr_axis,
    ptr_frame, ptr_axis_src, ptr_axis_stop, ptr_axis_disc,
};

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    (void)d;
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
    else if (!strcmp(i, "wl_seat")) { g_seat = wl_registry_bind(r, n, &wl_seat_interface, v < 5 ? v : 5); wl_seat_add_listener(g_seat, &seat_l, NULL); }
    else if (!strcmp(i, "xdg_wm_base")) g_wm = wl_registry_bind(r, n, &xdg_wm_base_interface, v < 2 ? v : 2);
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
static void lock_locked(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; fprintf(stderr, "LOCKED\n"); fflush(stderr);}
static void lock_finished(void *d, struct ext_session_lock_v1 *lk) {(void)d;(void)lk; exit(5);}
static const struct ext_session_lock_v1_listener lock_l = { lock_locked, lock_finished };
struct lsurf_ctx { struct wl_surface *s; };
static void lsurf_cfg(void *d, struct ext_session_lock_surface_v1 *ls, uint32_t ser, uint32_t w, uint32_t h) {
    struct lsurf_ctx *c = (struct lsurf_ctx *)d;
    ext_session_lock_surface_v1_ack_configure(ls, ser);
    int bw = w > 0 ? (int)w : 800;
    int bh = h > 0 ? (int)h : 600;
    struct wl_buffer *b = make_buf(bw, bh, 0xFF182838);
    wl_surface_attach(c->s, b, 0, 0);
    wl_surface_damage(c->s, 0, 0, bw, bh);
    wl_surface_commit(c->s);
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

    g_cursor_surf = wl_compositor_create_surface(g_comp);
    g_cursor_buf = make_buf(32, 32, 0xFFFFFF00);

    if (!strcmp(mode, "win")) {
        if (!g_wm) return 3;
        xdg_wm_base_add_listener(g_wm, &wm_l, NULL);
        struct wl_surface *s = wl_compositor_create_surface(g_comp);
        struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, s);
        xdg_surface_add_listener(xs, &xs_l, NULL);
        struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
        xdg_toplevel_add_listener(xt, &xt_l, NULL);
        xdg_toplevel_set_app_id(xt, "mirror-cursor-win");
        xdg_toplevel_set_fullscreen(xt, NULL);
        wl_surface_commit(s);
        for (int i = 0; i < 30 && !g_cfg; ++i) wl_display_roundtrip(dpy);
        struct wl_buffer *b = make_buf(1280, 720, 0xFF102040);
        wl_surface_attach(s, b, 0, 0);
        wl_surface_damage(s, 0, 0, 1280, 720);
        wl_surface_commit(s);
        wl_display_flush(dpy);
        fprintf(stderr, "READY\n"); fflush(stderr);
        while (wl_display_dispatch(dpy) >= 0) {}
    } else if (!strcmp(mode, "lock")) {
        if (!g_lock_mgr || g_n_outs == 0) return 3;
        struct ext_session_lock_v1 *lk = ext_session_lock_manager_v1_lock(g_lock_mgr);
        ext_session_lock_v1_add_listener(lk, &lock_l, NULL);
        struct lsurf_ctx ctxs[4];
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


def send_mirror_layout(sock_path: Path, prim: str, pw: int, ph: int, sec: str, sw: int, sh: int):
    def entry(conn: str, mirror_of: str, w: int, h: int, primary: bool) -> bytes:
        cb = conn.encode("utf-8")[:31].ljust(32, b"\x00")
        mb = mirror_of.encode("utf-8")[:31].ljust(32, b"\x00")
        return struct.pack("<32s32siiiiifBBBB", cb, mb, 0, 0, w, h, 60000, 1.0, 1, 1 if primary else 0, 0, 0)
    entries = [entry(prim, "", pw, ph, True), entry(sec, prim, sw, sh, False)]
    padded = entries + [b"\x00" * 92] * (K_MAX_DISPLAY_LAYOUT_OUTPUTS - len(entries))
    payload = struct.pack("<BBBB", 1, len(entries), 0, 0) + b"".join(padded)
    hdr = struct.pack("<IHHHIII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, MSG_DISPLAY_LAYOUT_APPLY, 0, 1, len(payload), 0)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(3.0)
        s.connect(str(sock_path))
        s.sendall(hdr + payload)
        time.sleep(0.2)


def send_projection(sock_path: Path, mode: int):
    payload = struct.pack("<B3s64s", mode, b"\x00\x00\x00", b"\x00" * 64)
    hdr = struct.pack("<IHHHIII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, MSG_DISPLAY_SET_PROJECTION, 0, 2, len(payload), 0)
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
    outs = {}
    for ln in path.read_text(encoding="utf-8", errors="replace").splitlines():
        p = ln.split("|")
        if p[0] == "out":
            outs[p[1]] = {
                "enabled": int(p[2]),
                "w": int(p[7]),
                "h": int(p[8]),
                "primary": int(p[9]),
                "sw_locks": int(p[10]) if len(p) > 10 else -1,
            }
    return outs


def find_yellow_clusters(path: Path):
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
    if idx < len(data) and data[idx:idx + 1].isspace():
        idx += 1
    w, h = int(tokens[1]), int(tokens[2])
    rgb = data[idx:]
    # Sample on a 2px grid and find 4-connected yellow components
    gw, gh = (w + 1) // 2, (h + 1) // 2
    seen = bytearray(gw * gh)
    clusters = []
    for gy in range(gh):
        y = gy * 2
        row_off = y * w * 3
        for gx in range(gw):
            gi = gy * gw + gx
            if seen[gi]:
                continue
            off = row_off + gx * 2 * 3
            if off + 2 >= len(rgb):
                continue
            r, g, b = rgb[off], rgb[off + 1], rgb[off + 2]
            if not (r > 200 and g > 200 and b < 80):
                continue
            stack = [(gx, gy)]
            seen[gi] = 1
            minx = maxx = gx * 2
            miny = maxy = gy * 2
            cnt = 0
            while stack:
                cx, cy = stack.pop()
                cnt += 1
                px, py = cx * 2, cy * 2
                if px < minx: minx = px
                if px > maxx: maxx = px
                if py < miny: miny = py
                if py > maxy: maxy = py
                for nx, ny in ((cx - 1, cy), (cx + 1, cy), (cx, cy - 1), (cx, cy + 1)):
                    if 0 <= nx < gw and 0 <= ny < gh:
                        ni = ny * gw + nx
                        if not seen[ni]:
                            noff = (ny * 2 * w + nx * 2) * 3
                            if noff + 2 < len(rgb) and rgb[noff] > 200 and rgb[noff + 1] > 200 and rgb[noff + 2] < 80:
                                seen[ni] = 1
                                stack.append((nx, ny))
            if cnt >= 4:
                clusters.append((minx, miny, maxx, maxy, cnt))
    return w, h, clusters


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    comp = Path(os.environ.get("TINEXUS_COMP_BIN", repo / "build/debug/bin/tinexus-comp"))
    ipcd = Path(os.environ.get("TINEXUS_IPCD_BIN", repo / "build/debug/bin/tinexus-ipcd"))
    scanner = shutil.which("wayland-scanner")
    ext_lock_xml = Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    if not comp.exists() or not ipcd.exists() or not scanner or not ext_lock_xml.exists():
        print("SKIP: missing comp/ipcd/wayland-scanner/ext-session-lock xml", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx_mirror_cur_") as tmp:
        tdir = Path(tmp)
        home = tdir / "home"
        rt = tdir / "rt"
        tx_rt = rt / "tinexus"
        gen = tdir / "gen"
        home.mkdir()
        tx_rt.mkdir(parents=True, mode=0o700)
        os.chmod(rt, 0o700)
        gen.mkdir()

        srcs = []
        for pname, xml in (
            ("xdg-shell", repo / "protocols/xdg-shell.xml"),
            ("ext-session-lock-v1", ext_lock_xml),
        ):
            hdr = gen / f"{pname}-client-protocol.h"
            src = gen / f"{pname}-protocol.c"
            subprocess.check_call([scanner, "client-header", str(xml), str(hdr)])
            subprocess.check_call([scanner, "private-code", str(xml), str(src)])
            srcs.append(str(src))

        c_src = tdir / "client.c"
        c_bin = tdir / "client"
        c_src.write_text(CLIENT_SRC, encoding="utf-8")
        subprocess.check_call(["cc", "-O1", "-o", str(c_bin), str(c_src), *srcs, f"-I{gen}", "-lwayland-client", "-lrt"])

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
            "WLR_HEADLESS_OUTPUTS": "1",
            "WLR_RENDERER": "pixman",
            "TINEXUS_NO_XWAYLAND": "1",
        })
        ipcd_env = dict(env, LD_LIBRARY_PATH=str(ipcd.parent.parent / "lib"))
        comp_env = dict(env, LD_LIBRARY_PATH=str(comp.parent.parent / "lib"))

        procs = []
        with open(tdir / "comp.log", "wb") as logf:
            procs.append(subprocess.Popen([str(ipcd)], env=ipcd_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
            ipc_sock = tx_rt / "ipc.sock"
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and not ipc_sock.exists():
                time.sleep(0.05)
            procs.append(subprocess.Popen([str(iso_comp)], env=comp_env, stdout=logf, stderr=subprocess.STDOUT))
            try:
                fifo = tx_rt / "comp-cmd.fifo"
                deadline = time.monotonic() + 8.0
                sock_name = None
                while time.monotonic() < deadline:
                    ws = sorted(p.name for p in rt.glob("wayland-*") if not p.name.endswith(".lock"))
                    if ws and fifo.exists():
                        sock_name = ws[0]
                        break
                    time.sleep(0.05)
                if not sock_name:
                    raise RuntimeError("compositor failed to start")
                env["WAYLAND_DISPLAY"] = sock_name

                send_fifo(fifo, "hotplug_add 800 600")
                time.sleep(0.25)
                lp = tdir / "layout.txt"
                send_fifo(fifo, f"dump_layout {lp}")
                assert wait_file(lp)
                outs = parse_layout(lp)
                prim = next(k for k, v in outs.items() if v["primary"])
                sec = next(k for k in outs if k != prim)

                wp = subprocess.Popen([str(c_bin), "win"], env=env, stderr=subprocess.PIPE, text=True)
                procs.append(wp)
                assert wp.stderr.readline().strip() == "READY"
                time.sleep(0.25)

                # Mirror 1280x720 (16:9) -> 800x600 (4:3): letterbox box is (0, 75, 800, 450)
                send_mirror_layout(ipc_sock, prim, 1280, 720, sec, 800, 600)
                time.sleep(0.35)

                def check_cursor(tag: str, sx: int, sy: int, exp_x: int, exp_y: int):
                    send_fifo(fifo, f"warp {sx} {sy}")
                    time.sleep(0.2)
                    p_ppm = tdir / f"p_{tag}.ppm"
                    s_ppm = tdir / f"s_{tag}.ppm"
                    send_fifo(fifo, f"dump_output_frame {prim} {p_ppm}")
                    assert wait_file(p_ppm)
                    time.sleep(0.2)
                    send_fifo(fifo, f"dump_output_frame {sec} {s_ppm}")
                    assert wait_file(s_ppm)
                    pw_, ph_, pclusters = find_yellow_clusters(p_ppm)
                    w, h, clusters = find_yellow_clusters(s_ppm)
                    print(f"[INFO] {tag}: PRIM={pw_}x{ph_} pclusters={pclusters} | warp=({sx},{sy}) mirror={w}x{h} expected=({exp_x},{exp_y}) clusters={clusters}")
                    if len(clusters) != 1:
                        raise AssertionError(f"{tag}: expected EXACTLY 1 cursor on mirrored output, got {len(clusters)}: {clusters}")
                    minx, miny, maxx, maxy, _ = clusters[0]
                    if abs(minx - exp_x) > 12 or abs(miny - exp_y) > 12:
                        raise AssertionError(
                            f"{tag}: cursor at ({minx},{miny})..({maxx},{maxy}), expected origin near ({exp_x},{exp_y})!"
                        )
                    if miny < 75 or maxy > 525:
                        raise AssertionError(f"{tag}: cursor ({minx},{miny})..({maxx},{maxy}) fell outside letterbox y=[75,525]!")

                # 1. Center of 1280x720 -> (400, 300), NOT raw (640, 360)
                check_cursor("center", 640, 360, 400, 300)
                # 2. (1100, 100) is outside raw 800x600 -> scaled inside letterbox at (687, 137)
                check_cursor("edge", 1100, 100, 687, 137)

                # Check software_cursor_locks == 1 on both outputs while mirroring
                lp_m = tdir / "layout_m.txt"
                send_fifo(fifo, f"dump_layout {lp_m}")
                assert wait_file(lp_m)
                om = parse_layout(lp_m)
                print(f"[INFO] Mirror sw_locks: {om}")
                if om[prim]["sw_locks"] != 1 or om[sec]["sw_locks"] != 1:
                    raise AssertionError(f"Expected sw_locks==1 on both outputs while mirroring, got {om}")

                # 3. Lock screen in Mirror must still show cursor at exact scaled spot
                lock_p = subprocess.Popen([str(c_bin), "lock"], env=env, stderr=subprocess.PIPE, text=True)
                procs.append(lock_p)
                assert lock_p.stderr.readline().strip() == "LOCKED"
                time.sleep(0.3)
                check_cursor("locked", 1100, 100, 687, 137)
                lock_p.send_signal(signal.SIGKILL)
                lock_p.wait(timeout=3.0)
                time.sleep(0.25)

                # 4. Toggle Mirror <-> Extend 5 times and verify both lock counts return to 0
                for i in range(5):
                    send_projection(ipc_sock, 0)
                    time.sleep(0.15)
                    send_projection(ipc_sock, 1)
                    time.sleep(0.15)
                send_projection(ipc_sock, 0)
                time.sleep(0.25)
                lp_end = tdir / "layout_end.txt"
                send_fifo(fifo, f"dump_layout {lp_end}")
                assert wait_file(lp_end)
                oe = parse_layout(lp_end)
                print(f"[INFO] After 5x toggle -> Extend sw_locks: {oe}")
                if oe[prim]["sw_locks"] != 0 or oe[sec]["sw_locks"] != 0:
                    raise AssertionError(f"Software cursor lock leaked after toggles! {oe}")

                # 5. Re-enter Mirror and leave it active through compositor shutdown
                #    to catch any source/mirror teardown use-after-free.
                send_projection(ipc_sock, 1)
                time.sleep(0.25)

                print("PASS: integration_test_comp_mirror_cursor")
                return 0
            finally:
                comp_rc = None
                # Terminate compositor BEFORE lock client so KI-006 respawn is never triggered during teardown.
                if len(procs) >= 2 and procs[1].poll() is None:
                    procs[1].terminate()
                    try:
                        comp_rc = procs[1].wait(timeout=3.0)
                    except subprocess.TimeoutExpired:
                        procs[1].kill()
                        comp_rc = procs[1].wait(timeout=2.0)
                elif len(procs) >= 2:
                    comp_rc = procs[1].returncode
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
                    raise AssertionError(f"tinexus-comp exited with {comp_rc} while mirroring:\n{(tdir / 'comp.log').read_text(errors='replace')[-2500:]}")


if __name__ == "__main__":
    raise SystemExit(main())
