#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless two-output end-to-end display layout test.

Covers:
  saved Single profile -> plug -> Extend -> Revert -> Extend ->
  drag secondary monitor left of primary -> Mirror -> External only -> unplug.

After every step, verifies exact output positions/enablement AND that every
window is inside an enabled output and assigned to the expected one.
Zero hardcoded connector names or vendor strings.
"""

import os
import shutil
import signal
import socket
import stat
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
MSG_DISPLAY_REVERT_CHANGES = 0x0090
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

static struct wl_compositor *g_comp = NULL;
static struct wl_shm *g_shm = NULL;
static struct xdg_wm_base *g_wm = NULL;
static bool g_cfg = false;

static struct wl_buffer *make_buf(int w, int h, uint32_t color) {
    size_t sz = (size_t)w * (size_t)h * 4;
    char name[64];
    snprintf(name, sizeof(name), "/tx-e2e-%d-%p", getpid(), (void *)&name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return NULL;
    shm_unlink(name);
    if (ftruncate(fd, (off_t)sz) < 0) { close(fd); return NULL; }
    uint32_t *px = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { close(fd); return NULL; }
    for (int i = 0; i < w * h; ++i) px[i] = color;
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

int main(int argc, char **argv) {
    const char *app_id = argc > 1 ? argv[1] : "e2e-win";
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!g_comp || !g_shm || !g_wm) return 3;
    xdg_wm_base_add_listener(g_wm, &wm_l, NULL);
    struct wl_surface *s = wl_compositor_create_surface(g_comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(g_wm, s);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *xt = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(xt, &xt_l, NULL);
    xdg_toplevel_set_app_id(xt, app_id);
    xdg_toplevel_set_title(xt, app_id);
    wl_surface_commit(s);
    for (int i = 0; i < 20 && !g_cfg; ++i) wl_display_roundtrip(dpy);
    if (!g_cfg) return 4;
    struct wl_buffer *b = make_buf(400, 300, 0xFF336699);
    if (!b) return 5;
    xdg_surface_set_window_geometry(xs, 0, 0, 400, 300);
    wl_surface_attach(s, b, 0, 0);
    wl_surface_damage(s, 0, 0, 400, 300);
    wl_surface_commit(s);
    wl_display_flush(dpy);
    while (wl_display_dispatch(dpy) >= 0) {}
    return 0;
}
"""


def pack_header(msg_type: int, payload_len: int, seq: int = 1) -> bytes:
    return struct.pack("<IHHHII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, msg_type, 0, seq, payload_len) + b"\x00" * 0


def send_ipc_frame(sock: socket.socket, msg_type: int, payload: bytes, seq: int) -> None:
    hdr = struct.pack("<IHHHIII", TINEXUS_IPC_MAGIC, TINEXUS_IPC_VERSION_1, msg_type, 0, seq, len(payload), 0)
    sock.sendall(hdr + payload)


def pack_projection(mode: int, preferred_external: str = "") -> bytes:
    ext_b = preferred_external.encode("utf-8")[:63].ljust(64, b"\x00")
    return struct.pack("<B3s64s", mode, b"\x00\x00\x00", ext_b)


def pack_layout_entry(conn: str, x: int, y: int, w: int, h: int, mhz: int, enabled: bool, primary: bool) -> bytes:
    conn_b = conn.encode("utf-8")[:31].ljust(32, b"\x00")
    mir_b = b"\x00" * 32
    return struct.pack(
        "<32s32siiiiifBBBB",
        conn_b, mir_b, x, y, w, h, mhz, 1.0,
        1 if enabled else 0, 1 if primary else 0, 0, 0
    )


def pack_layout_apply(mode: int, require_confirm: bool, entries: list[bytes]) -> bytes:
    padded = list(entries) + [b"\x00" * 92] * (K_MAX_DISPLAY_LAYOUT_OUTPUTS - len(entries))
    return struct.pack("<BBBB", mode, len(entries), 1 if require_confirm else 0, 0) + b"".join(padded)


def wait_fifo_ready(fifo_path: Path, timeout: float = 5.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            if stat.S_ISFIFO(fifo_path.stat().st_mode):
                return
        except FileNotFoundError:
            pass
        time.sleep(0.05)
    raise AssertionError(f"FIFO not ready at {fifo_path}")


def send_fifo(fifo_path: Path, cmd: str) -> None:
    wait_fifo_ready(fifo_path)
    with open(fifo_path, "wb", buffering=0) as f:
        f.write((cmd + "\n").encode("utf-8"))


def dump_state(fifo_path: Path, dump_path: Path, prev_mtime: float = 0.0) -> tuple[dict, dict, float]:
    if dump_path.exists():
        dump_path.unlink()
    send_fifo(fifo_path, f"dump_layout {dump_path}")
    deadline = time.monotonic() + 3.0
    while time.monotonic() < deadline:
        if dump_path.exists():
            txt = dump_path.read_text()
            if txt:
                outs = {}
                wins = {}
                for line in txt.splitlines():
                    parts = line.split("|")
                    if parts[0] == "out" and len(parts) >= 10:
                        outs[parts[1]] = {
                            "enabled": int(parts[2]),
                            "in_layout": int(parts[3]),
                            "auto_cfg": int(parts[4]),
                            "x": int(parts[5]),
                            "y": int(parts[6]),
                            "w": int(parts[7]),
                            "h": int(parts[8]),
                            "primary": int(parts[9]),
                        }
                    elif parts[0] == "win" and len(parts) >= 10:
                        wins[parts[1]] = {
                            "x": int(parts[2]),
                            "y": int(parts[3]),
                            "w": int(parts[4]),
                            "h": int(parts[5]),
                            "out": parts[6],
                            "state": parts[7],
                            "saved_x": int(parts[8]),
                            "saved_y": int(parts[9]),
                        }
                return outs, wins, time.monotonic()
        time.sleep(0.03)
    raise AssertionError("dump_layout timed out")


def wait_for(fifo_path: Path, dump_path: Path, pred, desc: str, timeout: float = 4.0):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        outs, wins, _ = dump_state(fifo_path, dump_path)
        last = (outs, wins)
        if pred(outs, wins):
            print(f"[e2e] ok: {desc}", flush=True)
            return outs, wins
        time.sleep(0.08)
    raise AssertionError(f"Timeout waiting for {desc}; last state={last}")


def assert_win_inside(win_name: str, win: dict, out_name: str, out: dict, step: str) -> None:
    cx = win["x"] + max(1, win["w"]) // 2
    cy = win["y"] + max(1, win["h"]) // 2
    assert out["enabled"] == 1 and out["in_layout"] == 1, f"{step}: expected {out_name} enabled & in layout, got {out}"
    assert out["x"] <= cx < out["x"] + out["w"] and out["y"] <= cy < out["y"] + out["h"], (
        f"{step}: window {win_name} center ({cx},{cy}) outside output {out_name} box "
        f"({out['x']},{out['y']} {out['w']}x{out['h']}); win={win}"
    )
    assert win["out"] == out_name, f"{step}: window {win_name} assigned to '{win['out']}', expected '{out_name}'"


def main() -> int:
    comp_bin = os.environ.get("TINEXUS_COMP_BIN")
    ipcd_bin = os.environ.get("TINEXUS_IPCD_BIN")
    if not comp_bin or not os.path.isfile(comp_bin):
        print("SKIP: TINEXUS_COMP_BIN not found", file=sys.stderr)
        return 77
    if not ipcd_bin or not os.path.isfile(ipcd_bin):
        print("SKIP: TINEXUS_IPCD_BIN not found", file=sys.stderr)
        return 77

    comp_dir = Path(comp_bin).resolve().parent.parent
    proto_dir = comp_dir / "protocols"
    if not (proto_dir / "xdg-shell-client-protocol.h").is_file():
        print(f"SKIP: xdg-shell client header missing in {proto_dir}", file=sys.stderr)
        return 77
    if not shutil.which("gcc"):
        print("SKIP: gcc not available", file=sys.stderr)
        return 77

    with tempfile.TemporaryDirectory(prefix="tx-layout-e2e-") as tmp:
        tmp_path = Path(tmp)
        home_dir = tmp_path / "home"
        cfg_dir = home_dir / ".config" / "tinexus"
        run_dir = tmp_path / "run"
        tx_run = run_dir / "tinexus"
        cfg_dir.mkdir(parents=True)
        tx_run.mkdir(parents=True)

        client_c = tmp_path / "client.c"
        client_bin = tmp_path / "client"
        client_c.write_text(CLIENT_SRC)
        subprocess.check_call([
            shutil.which("gcc"), "-O2", str(client_c),
            str(proto_dir / "xdg-shell-protocol.c"),
            f"-I{proto_dir}",
            "-lwayland-client", "-lrt", "-o", str(client_bin),
        ])

        base_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": str(home_dir),
            "XDG_CONFIG_HOME": str(home_dir / ".config"),
            "XDG_RUNTIME_DIR": str(run_dir),
            "DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent/tinexus-test-session",
            "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent/tinexus-test-sysbus",
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1",
            "TINEXUS_NO_XWAYLAND": "1",
        }
        fifo_path = tx_run / "comp-cmd.fifo"
        dump_path = tmp_path / "layout.dump"
        outputs_file = tx_run / "outputs"

        # Step 0: Probe exact headless connector names for output 1 and dynamically added output 2.
        probe = subprocess.Popen([comp_bin], env=base_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            outs1, _ = wait_for(fifo_path, dump_path, lambda o, w: len(o) == 1, "probe output 1")
            prim_name = next(iter(outs1.keys()))
            send_fifo(fifo_path, "hotplug_add 1366 768")
            outs, _ = wait_for(fifo_path, dump_path, lambda o, w: len(o) == 2, "probe output 2")
            sec_name = next(k for k in outs.keys() if k != prim_name)
            prim_w, prim_h = outs[prim_name]["w"], outs[prim_name]["h"]
            sec_w, sec_h = 1366, 768
        finally:
            probe.terminate()
            probe.wait(timeout=5)
        if outputs_file.exists():
            outputs_file.unlink()
        if fifo_path.exists():
            fifo_path.unlink()

        # Seed saved Single profile: prim enabled at (0,0), sec disabled.
        prof_key = "|".join(sorted([f"conn:{prim_name}", f"conn:{sec_name}"]))
        (cfg_dir / "displays.toml").write_text(
            f'version = 1\n\n'
            f'[[profile]]\n'
            f'key = "{prof_key}"\n'
            f'projection_mode = 2\n\n'
            f'[[profile.output]]\n'
            f'id = "conn:{prim_name}"\n'
            f'connector = "{prim_name}"\n'
            f'enabled = true\n'
            f'primary = true\n'
            f'x = 0\n'
            f'y = 0\n'
            f'width = {prim_w}\n'
            f'height = {prim_h}\n'
            f'refresh_mhz = 60000\n'
            f'scale = 1\n'
            f'transform = 0\n'
            f'vrr = false\n'
            f'mirror_of = ""\n\n'
            f'[[profile.output]]\n'
            f'id = "conn:{sec_name}"\n'
            f'connector = "{sec_name}"\n'
            f'enabled = false\n'
            f'primary = false\n'
            f'x = {prim_w}\n'
            f'y = 0\n'
            f'width = {sec_w}\n'
            f'height = {sec_h}\n'
            f'refresh_mhz = 60000\n'
            f'scale = 1\n'
            f'transform = 0\n'
            f'vrr = false\n'
            f'mirror_of = ""\n'
        )

        procs = []
        ipc_sock = None
        try:
            print(f"[e2e] probed prim={prim_name}({prim_w}x{prim_h}) sec={sec_name}({sec_w}x{sec_h})", flush=True)
            ipcd = subprocess.Popen([ipcd_bin], env=base_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            procs.append(ipcd)
            sock_path = tx_run / "ipc.sock"
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and not sock_path.exists():
                time.sleep(0.05)
            assert sock_path.exists(), "tinexus-ipcd did not create ipc.sock"

            comp_log_path = tmp_path / "comp.log"
            comp_log = open(comp_log_path, "w")
            comp = subprocess.Popen([comp_bin], env=base_env, stdout=comp_log, stderr=subprocess.STDOUT)
            procs.append(comp)
            wait_for(fifo_path, dump_path, lambda o, w: prim_name in o and o[prim_name]["enabled"] == 1, "initial primary output")

            # Discover live Wayland socket created inside tx_run or run_dir.
            wl_sock = None
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and not wl_sock:
                for p in sorted(run_dir.glob("wayland-*")):
                    if not p.name.endswith(".lock"):
                        wl_sock = p.name
                        break
                time.sleep(0.05)
            assert wl_sock, "compositor did not create wayland socket"

            client_env = dict(base_env)
            client_env["WAYLAND_DISPLAY"] = wl_sock
            c1 = subprocess.Popen([str(client_bin), "win-a"], env=client_env)
            c2 = subprocess.Popen([str(client_bin), "win-b"], env=client_env)
            procs.extend([c1, c2])
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: "win-a" in w and "win-b" in w and w["win-a"]["w"] >= 100 and w["win-b"]["w"] >= 100,
                "initial windows",
            )
            # Let open animation settle before checking/moving window positions.
            time.sleep(0.5)
            outs, wins, _ = dump_state(fifo_path, dump_path)
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "initial")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "initial")

            ipc_sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            ipc_sock.connect(str(sock_path))
            seq = 1

            # Step 1: Plug secondary output with saved Single profile active.
            send_fifo(fifo_path, f"hotplug_add {sec_w} {sec_h}")
            time.sleep(0.1)
            outs, wins = wait_for(fifo_path, dump_path, lambda o, w: sec_name in o, "plug secondary")
            assert outs[prim_name]["enabled"] == 1 and outs[prim_name]["x"] == 0 and outs[prim_name]["y"] == 0, outs
            assert outs[sec_name]["enabled"] == 0, f"secondary should stay disabled per saved Single profile: {outs}"
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "after plug")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "after plug")

            # Verify telemetry for disabled secondary is NOT 0x0.
            sec_tel = [l for l in outputs_file.read_text().splitlines() if l.startswith(f"output|{sec_name}|")]
            assert sec_tel and sec_tel[0].split("|")[2] == f"{sec_w}x{sec_h}", f"bad disabled telemetry: {sec_tel}"

            # Step 2: Extend (with require_confirm=1 so revert snapshot is saved).
            extend_pld = pack_layout_apply(0, True, [
                pack_layout_entry(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                pack_layout_entry(sec_name, prim_w, 0, sec_w, sec_h, 60000, True, False),
            ])
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, extend_pld, seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["enabled"] == 1 and o[prim_name]["x"] == 0 and o[sec_name]["x"] == prim_w,
                "Extend #1",
            )
            assert outs[prim_name]["auto_cfg"] == 0, f"primary must be manually pinned after Extend: {outs}"
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Extend #1")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Extend #1")

            # Step 3: Revert back to saved Single profile.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_REVERT_CHANGES, b"", seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["enabled"] == 0 and o[prim_name]["enabled"] == 1,
                "Revert to Single",
            )
            assert outs[prim_name]["x"] == 0 and outs[prim_name]["y"] == 0, outs
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Revert")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Revert")

            # Step 4: Extend again, then move win-b onto secondary.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                pack_layout_entry(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                pack_layout_entry(sec_name, prim_w, 0, sec_w, sec_h, 60000, True, False),
            ]), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["enabled"] == 1 and o[sec_name]["x"] == prim_w,
                "Extend #2",
            )
            win_a_before = (wins["win-a"]["x"], wins["win-a"]["y"])
            send_fifo(fifo_path, f"move_win win-b {prim_w + 40} 60")
            time.sleep(0.1)
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: w["win-b"]["x"] == prim_w + 40 and w["win-b"]["out"] == sec_name,
                "move win-b to secondary",
            )
            assert_win_inside("win-b", wins["win-b"], sec_name, outs[sec_name], "before drag left")

            # Step 5: Drag secondary monitor to the LEFT of primary (sec at (-sec_w, 0), prim at (0, 0)).
            drag_left_pld = pack_layout_apply(0, False, [
                pack_layout_entry(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                pack_layout_entry(sec_name, -sec_w, 0, sec_w, sec_h, 60000, True, False),
            ])
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, drag_left_pld, seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["x"] == -sec_w and o[prim_name]["x"] == 0,
                "drag secondary left",
            )
            assert (wins["win-a"]["x"], wins["win-a"]["y"]) == win_a_before, (
                f"win-a unexpectedly moved on primary: {win_a_before} -> {wins['win-a']}"
            )
            assert wins["win-b"]["x"] == -sec_w + 40 and wins["win-b"]["y"] == 60, (
                f"win-b did not shift by secondary offset (-{prim_w + sec_w}): {wins['win-b']}"
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "drag left")
            assert_win_inside("win-b", wins["win-b"], sec_name, outs[sec_name], "drag left")

            # Step 6: Mirror -> both outputs at (0,0), all windows rehomed onto primary.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(1), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[prim_name]["x"] == 0 and o[sec_name]["x"] == 0 and o[sec_name]["enabled"] == 1,
                "Mirror",
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Mirror")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Mirror")

            # Step 7: External only -> secondary enabled at (0,0), primary disabled, all windows on secondary.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(2, sec_name), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["enabled"] == 1 and o[sec_name]["x"] == 0 and o[prim_name]["enabled"] == 0,
                "External only",
            )
            assert_win_inside("win-a", wins["win-a"], sec_name, outs[sec_name], "External only")
            assert_win_inside("win-b", wins["win-b"], sec_name, outs[sec_name], "External only")

            # Step 7b: Only-internal -> primary enabled at (0,0), secondary disabled, all windows on primary.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(2, prim_name), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[prim_name]["enabled"] == 1 and o[prim_name]["x"] == 0 and o[sec_name]["enabled"] == 0,
                "Only internal",
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Only internal")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Only internal")

            # Step 7c: Back to Extend -> both enabled and non-overlapping.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(0), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[prim_name]["enabled"] == 1 and o[sec_name]["enabled"] == 1 and o[prim_name]["x"] != o[sec_name]["x"],
                "Back to Extend",
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Back to Extend")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Back to Extend")

            # Step 7d: Back to Mirror -> both enabled at (0,0).
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(1), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[prim_name]["enabled"] == 1 and o[sec_name]["enabled"] == 1 and o[prim_name]["x"] == 0 and o[sec_name]["x"] == 0,
                "Back to Mirror",
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "Back to Mirror")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "Back to Mirror")

            # Step 7e: External only again before unplug -> verifies recovery from Only-external unplug.
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(2, sec_name), seq); seq += 1
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: o[sec_name]["enabled"] == 1 and o[sec_name]["x"] == 0 and o[prim_name]["enabled"] == 0,
                "External only #2",
            )
            assert_win_inside("win-a", wins["win-a"], sec_name, outs[sec_name], "External only #2")
            assert_win_inside("win-b", wins["win-b"], sec_name, outs[sec_name], "External only #2")

            # Step 8: Unplug secondary -> primary re-enabled at (0,0), all windows rehomed onto primary.
            send_fifo(fifo_path, f"hotplug_remove {sec_name}")
            time.sleep(0.1)
            outs, wins = wait_for(
                fifo_path, dump_path,
                lambda o, w: sec_name not in o and prim_name in o and o[prim_name]["enabled"] == 1 and o[prim_name]["x"] == 0,
                "Unplug secondary",
            )
            assert_win_inside("win-a", wins["win-a"], prim_name, outs[prim_name], "after unplug")
            assert_win_inside("win-b", wins["win-b"], prim_name, outs[prim_name], "after unplug")

            print("PASS: integration_test_comp_display_layout_e2e")
            return 0
        finally:
            if ipc_sock:
                ipc_sock.close()
            comp_rc = None
            for p in reversed(procs):
                if p.poll() is None:
                    p.terminate()
                    try:
                        rc = p.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        rc = p.wait()
                    if p is procs[1]:
                        comp_rc = rc
            assert comp_rc in (None, 0), f"tinexus-comp exited with {comp_rc}"


if __name__ == "__main__":
    raise SystemExit(main())
