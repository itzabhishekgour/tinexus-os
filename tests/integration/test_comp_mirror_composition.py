#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless integration test for Mirror composition & duplicate overlay suppression.

Verifies:
  1. Unlocked Mirror mode shows the primary output's FULL composed frame
     (both the normal window AND TOP layer overlay — cyan bar + red window).
  2. A layer surface assigned to the secondary (mirrored) output (magenta)
     is SUPPRESSED during Mirror and does NOT overlap the primary output.
  3. Switching back to Extend restores the secondary output's layer surface
     (magenta is visible again on the secondary output).
  4. Different output resolutions (1280x720 mirrored to 800x600) preserve
     aspect ratio with letterbox bars (black top/bottom strips).
"""

import os
import shutil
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
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

struct out_info {
    struct wl_output *obj;
    int32_t w, h;
    char name[64];
};

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct xdg_wm_base *g_wm = NULL;
static struct zwlr_layer_shell_v1 *g_ls = NULL;
static struct out_info g_outs[4];
static int g_n_outs = 0;

static bool g_cfg = false;
static uint32_t g_cfg_w = 0, g_cfg_h = 0;

static void out_geom(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub, const char *mk, const char *md, int32_t tr) {(void)d;(void)o;(void)x;(void)y;(void)pw;(void)ph;(void)sub;(void)mk;(void)md;(void)tr;}
static void out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {
    (void)o;(void)r;
    struct out_info *oi = (struct out_info *)d;
    if (f & WL_OUTPUT_MODE_CURRENT) { oi->w = w; oi->h = h; }
}
static void out_done(void *d, struct wl_output *o) {(void)d;(void)o;}
static void out_scale(void *d, struct wl_output *o, int32_t s) {(void)d;(void)o;(void)s;}
static void out_name(void *d, struct wl_output *o, const char *n) {
    (void)o;
    struct out_info *oi = (struct out_info *)d;
    snprintf(oi->name, sizeof(oi->name), "%s", n ? n : "");
}
static void out_desc(void *d, struct wl_output *o, const char *desc) {(void)d;(void)o;(void)desc;}
static const struct wl_output_listener out_l = { out_geom, out_mode, out_done, out_scale, out_name, out_desc };

static struct wl_buffer *make_buf(int w, int h, uint32_t argb) {
    size_t sz = (size_t)w * (size_t)h * 4;
    char name[64];
    snprintf(name, sizeof(name), "/tx-mcmp-%d-%p", getpid(), (void *)&name);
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
    else if (!strcmp(i, "wl_output") && g_n_outs < 4) {
        struct out_info *oi = &g_outs[g_n_outs++];
        memset(oi, 0, sizeof(*oi));
        oi->obj = wl_registry_bind(r, n, &wl_output_interface, v < 4 ? v : 4);
        wl_output_add_listener(oi->obj, &out_l, oi);
    }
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

static struct wl_output *find_out(const char *target) {
    for (int i = 0; i < g_n_outs; ++i) {
        if (!strcmp(g_outs[i].name, target)) return g_outs[i].obj;
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "win";
    const char *target_out = argc > 2 ? argv[2] : "";
    uint32_t color = argc > 3 ? (uint32_t)strtoul(argv[3], NULL, 0) : 0xFFE02020;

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
        xdg_toplevel_set_app_id(xt, "mirror-comp-win");
        xdg_toplevel_set_fullscreen(xt, NULL);
        wl_surface_commit(s);
        for (int i = 0; i < 30 && !g_cfg; ++i) wl_display_roundtrip(dpy);
        struct wl_buffer *b = make_buf(1280, 720, color);
        wl_surface_attach(s, b, 0, 0);
        wl_surface_damage(s, 0, 0, 1280, 720);
        wl_surface_commit(s);
        wl_display_flush(dpy);
        fprintf(stderr, "READY\n"); fflush(stderr);
        while (wl_display_dispatch(dpy) >= 0) {}
    } else if (!strcmp(mode, "layer")) {
        if (!g_ls) return 3;
        struct wl_output *o = target_out[0] ? find_out(target_out) : NULL;
        if (target_out[0] && !o) return 4;
        const char *ns = argc > 4 ? argv[4] : "tinexus-test-layer";
        int layer = (argc > 5 && !strcmp(argv[5], "bg")) ? ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND : ZWLR_LAYER_SHELL_V1_LAYER_TOP;
        bool bottom = (argc > 5 && !strcmp(argv[5], "bottom"));
        struct wl_surface *s = wl_compositor_create_surface(g_comp);
        struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(g_ls, s, o, layer, ns);
        if (layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
            zwlr_layer_surface_v1_set_size(ls, 0, 0);
            zwlr_layer_surface_v1_set_anchor(ls,
                ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        } else if (bottom) {
            zwlr_layer_surface_v1_set_size(ls, 0, 120);
            zwlr_layer_surface_v1_set_anchor(ls,
                ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        } else {
            zwlr_layer_surface_v1_set_size(ls, 0, 100);
            zwlr_layer_surface_v1_set_anchor(ls,
                ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        }
        zwlr_layer_surface_v1_add_listener(ls, &ls_l, NULL);
        wl_surface_commit(s);
        for (int i = 0; i < 30 && !g_cfg; ++i) wl_display_roundtrip(dpy);
        int bw = g_cfg_w > 0 ? (int)g_cfg_w : 800;
        int bh = g_cfg_h > 0 ? (int)g_cfg_h : 100;
        struct wl_buffer *b = make_buf(bw, bh, color);
        wl_surface_attach(s, b, 0, 0);
        wl_surface_damage(s, 0, 0, bw, bh);
        wl_surface_commit(s);
        wl_display_flush(dpy);
        fprintf(stderr, "READY\n"); fflush(stderr);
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
    hdr = struct.pack("<IHHHIII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, MSG_DISPLAY_LAYOUT_APPLY, 0, 2, len(payload), 0)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(3.0)
        s.connect(str(sock_path))
        s.sendall(hdr + payload)
        time.sleep(0.2)


def send_projection(sock_path: Path, mode: int):
    ext_b = b"\x00" * 64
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
            outs.append({"name": parts[1], "enabled": parts[2] == "1", "w": int(parts[7]), "h": int(parts[8]), "primary": parts[9] == "1"})
    return outs


def sample_ppm(path: Path):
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
    red = cyan = magenta = black = 0
    top_black = 0
    top_total = 0
    for y in range(0, h, max(1, h // 120)):
        for x in range(0, w, max(1, w // 160)):
            off = (y * w + x) * 3
            if off + 2 >= len(rgb):
                continue
            r, g, b = rgb[off], rgb[off + 1], rgb[off + 2]
            if r > 180 and g < 80 and b < 80:
                red += 1
            elif g > 180 and b > 180 and r < 80:
                cyan += 1
            elif r > 180 and b > 180 and g < 80:
                magenta += 1
            elif r < 15 and g < 15 and b < 15:
                black += 1
            if y < 10:
                top_total += 1
                if r < 15 and g < 15 and b < 15:
                    top_black += 1
    return {"w": w, "h": h, "red": red, "cyan": cyan, "magenta": magenta, "black": black, "top_black": top_black, "top_total": top_total}


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    comp = Path(os.environ.get("TINEXUS_COMP_BIN", repo / "build/debug/bin/tinexus-comp"))
    ipcd = Path(os.environ.get("TINEXUS_IPCD_BIN", repo / "build/debug/bin/tinexus-ipcd"))
    scanner = shutil.which("wayland-scanner")
    if not comp.exists() or not ipcd.exists() or not scanner:
        print("SKIP: missing comp/ipcd/wayland-scanner", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx_mirror_comp_") as tmp:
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
        for pname in ("xdg-shell", "wlr-layer-shell-unstable-v1"):
            xml = repo / f"protocols/{pname}.xml"
            hdr = gen / f"{pname}-client-protocol.h"
            src = gen / f"{pname}-protocol.c"
            subprocess.check_call([scanner, "client-header", str(xml), str(hdr)])
            subprocess.check_call([scanner, "private-code", str(xml), str(src)])
            srcs.append(str(src))

        c_src = tdir / "client.c"
        c_bin = tdir / "client"
        c_src.write_text(CLIENT_SRC, encoding="utf-8")
        subprocess.check_call(["cc", "-O1", "-o", str(c_bin), str(c_src), *srcs, f"-I{gen}", "-lwayland-client", "-lrt"])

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

        procs = []
        with open(tdir / "comp.log", "wb") as logf:
            procs.append(subprocess.Popen([str(ipcd)], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
            ipc_sock = tx_rt / "ipc.sock"
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and not ipc_sock.exists():
                time.sleep(0.05)
            procs.append(subprocess.Popen([str(comp)], env=env, stdout=logf, stderr=subprocess.STDOUT))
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

                # Add a 4:3 secondary output (800x600) so letterbox bars are guaranteed vs 16:9 primary (1280x720)
                send_fifo(fifo, "hotplug_add 800 600")
                time.sleep(0.25)
                lp = tdir / "layout.txt"
                send_fifo(fifo, f"dump_layout {lp}")
                if not wait_file(lp):
                    raise RuntimeError("dump_layout timed out")
                outs = parse_layout(lp)
                prim = next((o["name"] for o in outs if o["primary"]), outs[0]["name"])
                sec = next((o["name"] for o in outs if o["name"] != prim), None)
                if not sec:
                    raise RuntimeError(f"expected 2 outputs, got {outs}")
                print(f"[INFO] outs={outs} prim={prim} sec={sec}")

                # Red fullscreen window + cyan TOP overlay on primary + magenta BOTTOM overlay on secondary
                wp = subprocess.Popen([str(c_bin), "win", "", "0xFFE02020"], env=env, stderr=subprocess.PIPE, text=True)
                op = subprocess.Popen([str(c_bin), "layer", prim, "0xFF00E0E0", "tinexus-test-prim-bar", "top"], env=env, stderr=subprocess.PIPE, text=True)
                sp = subprocess.Popen([str(c_bin), "layer", sec, "0xFFFF00FF", "tinexus-test-sec-bar", "bottom"], env=env, stderr=subprocess.PIPE, text=True)
                procs.extend([wp, op, sp])
                for p in (wp, op, sp):
                    assert p.stderr.readline().strip() == "READY"
                time.sleep(0.25)

                # Switch to Mirror mode (1) with 4:3 secondary (800x600) mirroring 16:9 primary (1280x720)
                send_mirror_layout(ipc_sock, prim, 1280, 720, sec, 800, 600)
                time.sleep(0.35)

                prim_m = tdir / "prim_mirror.ppm"
                sec_m = tdir / "sec_mirror.ppm"
                send_fifo(fifo, f"dump_output_frame {prim} {prim_m}")
                if not wait_file(prim_m):
                    comp_log = (tdir / "comp.log").read_text(encoding="utf-8", errors="replace")
                    raise RuntimeError(f"prim_mirror.ppm timed out! comp.log tail:\n{comp_log[-2500:]}")
                time.sleep(0.2)
                send_fifo(fifo, f"dump_output_frame {sec} {sec_m}")
                if not wait_file(sec_m):
                    comp_log = (tdir / "comp.log").read_text(encoding="utf-8", errors="replace")
                    raise RuntimeError(f"sec_mirror.ppm timed out! comp.log tail:\n{comp_log[-2500:]}")
                sp_m = sample_ppm(prim_m)
                ss_m = sample_ppm(sec_m)
                print(f"[INFO] Mirror primary:   {sp_m}")
                print(f"[INFO] Mirror secondary: {ss_m}")

                if sp_m["magenta"] > 0:
                    raise AssertionError(f"Mirror primary overlapped by secondary magenta layer! {sp_m}")
                if ss_m["red"] == 0 or ss_m["cyan"] == 0:
                    raise AssertionError(f"Mirror secondary missing composed frame (red window + cyan overlay)! {ss_m}")
                if ss_m["magenta"] > 0:
                    raise AssertionError(f"Mirror secondary showed its own duplicate magenta layer! {ss_m}")
                if ss_m["top_black"] == 0:
                    raise AssertionError(f"Mirror secondary (800x600 vs 1280x720) missing aspect-ratio letterbox bars! {ss_m}")

                # Switch back to Extend (0): secondary magenta overlay MUST return!
                send_projection(ipc_sock, 0)
                time.sleep(0.35)
                sec_e = tdir / "sec_extend.ppm"
                send_fifo(fifo, f"dump_output_frame {sec} {sec_e}")
                wait_file(sec_e)
                ss_e = sample_ppm(sec_e)
                print(f"[INFO] Extend secondary: {ss_e}")
                if ss_e["magenta"] == 0:
                    raise AssertionError(f"Leaving Mirror did NOT restore secondary magenta layer! {ss_e}")

                print("PASS: integration_test_comp_mirror_composition")
                return 0
            finally:
                comp_rc = None
                for p in reversed(procs):
                    if p.poll() is None:
                        p.terminate()
                for p in reversed(procs):
                    try:
                        rc = p.wait(timeout=3.0)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        rc = p.wait(timeout=2.0)
                    if p is procs[1]:
                        comp_rc = rc
                if comp_rc is not None and comp_rc != 0:
                    raise AssertionError(f"tinexus-comp exited with {comp_rc}")


if __name__ == "__main__":
    raise SystemExit(main())
