#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Headless integration test: Extend outputs must never overlap.

Verifies the compositor itself enforces non-overlapping Extend placement across:
  1. Saved overlapping profile in displays.toml loaded on hotplug (x=-1197).
  2. Drag/apply IPC (MSG_DISPLAY_LAYOUT_APPLY) with left overlap (x=-1197)
     and right overlap (x=1500).
  3. Resolution change on an adjacent display that would create overlap
     (1366x768 at -1366 resized to 1600x900 -> snaps to -1600).
  4. Mirror mode (projection_mode=1) still keeps both outputs at (0, 0).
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


def send_ipc_frame(sock: socket.socket, msg_type: int, payload: bytes, seq: int):
    import test_comp_display_layout_e2e as e2e
    e2e.send_ipc_frame(sock, msg_type, payload, seq)


def build_layout_entry_like_e2e(conn: str, x: int, y: int, w: int, h: int, mhz: int = 60000,
                                enabled: bool = True, primary: bool = False) -> bytes:
    import test_comp_display_layout_e2e as e2e
    return e2e.pack_layout_entry(conn, x, y, w, h, mhz, enabled, primary)


def pack_layout_apply(mode: int, require_confirm: bool, entries: list[bytes]) -> bytes:
    import test_comp_display_layout_e2e as e2e
    return e2e.pack_layout_apply(mode, require_confirm, entries)


def pack_projection(mode: int, preferred: str = "") -> bytes:
    import test_comp_display_layout_e2e as e2e
    return e2e.pack_projection(mode, preferred)


def boxes_overlap(a: dict, b: dict) -> bool:
    return (
        a["x"] < b["x"] + b["w"] and a["x"] + a["w"] > b["x"] and
        a["y"] < b["y"] + b["h"] and a["y"] + a["h"] > b["y"]
    )


def send_fifo(fifo_path: Path, cmd: str):
    fd = os.open(str(fifo_path), os.O_WRONLY | os.O_NONBLOCK)
    try:
        os.write(fd, (cmd + "\n").encode("utf-8"))
    finally:
        os.close(fd)


def dump_state(fifo_path: Path, dump_path: Path):
    if not fifo_path.exists():
        raise TimeoutError(f"fifo not ready: {fifo_path}")
    if dump_path.exists():
        dump_path.unlink()
    send_fifo(fifo_path, f"dump_layout {dump_path}")
    deadline = time.monotonic() + 3.0
    while time.monotonic() < deadline and not dump_path.exists():
        time.sleep(0.02)
    if not dump_path.exists():
        raise TimeoutError(f"layout dump not written: {dump_path}")
    outs = {}
    proj = 0
    for line in dump_path.read_text(encoding="utf-8").splitlines():
        parts = line.split("|")
        if parts[0] == "projection":
            proj = int(parts[1])
        elif parts[0] == "out":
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
    return outs, proj


def wait_for(fifo_path: Path, dump_path: Path, pred, label: str, timeout: float = 5.0):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        try:
            outs, proj = dump_state(fifo_path, dump_path)
            last = (outs, proj)
            if pred(outs, proj):
                return outs, proj
        except TimeoutError:
            pass
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {label}; last={last}")


def main() -> int:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    if len(sys.argv) < 3:
        print("usage: test_comp_extend_no_overlap.py <tinexus-comp> <tinexus-ipcd>")
        return 2
    comp_bin, ipcd_bin = sys.argv[1], sys.argv[2]
    if not Path(comp_bin).exists() or not Path(ipcd_bin).exists():
        print("SKIP: missing tinexus-comp or tinexus-ipcd")
        return 77

    with tempfile.TemporaryDirectory(prefix="tinexus-no-overlap-") as tmp:
        tmp_path = Path(tmp)
        home_dir = tmp_path / "home"
        cfg_dir = home_dir / ".config" / "tinexus"
        run_dir = tmp_path / "run"
        tx_run = run_dir / "tinexus"
        cfg_dir.mkdir(parents=True)
        tx_run.mkdir(parents=True)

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

        # Step 0: Probe connector names for primary + hotplugged secondary.
        probe = subprocess.Popen([comp_bin], env=base_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            outs1, _ = wait_for(fifo_path, dump_path, lambda o, p: len(o) == 1, "probe output 1")
            prim_name = next(iter(outs1.keys()))
            send_fifo(fifo_path, "hotplug_add 1366 768")
            outs, _ = wait_for(fifo_path, dump_path, lambda o, p: len(o) == 2, "probe output 2")
            sec_name = next(k for k in outs.keys() if k != prim_name)
        finally:
            probe.terminate()
            probe.wait(timeout=5)
        if fifo_path.exists():
            fifo_path.unlink()

        prim_w, prim_h = 1920, 1080
        sec_w, sec_h = 1366, 768

        # Seed a SAVED OVERLAPPING profile (prim 1920x1080 at 0,0; sec 1366x768 at -1197,0 -> 169px overlap!).
        prof_key = "|".join(sorted([f"conn:{prim_name}", f"conn:{sec_name}"]))
        (cfg_dir / "displays.toml").write_text(
            f'version = 1\n\n'
            f'[[profile]]\n'
            f'key = "{prof_key}"\n'
            f'projection_mode = 0\n\n'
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
            f'enabled = true\n'
            f'primary = false\n'
            f'x = -1197\n'
            f'y = 0\n'
            f'width = {sec_w}\n'
            f'height = {sec_h}\n'
            f'refresh_mhz = 60000\n'
            f'scale = 1\n'
            f'transform = 0\n'
            f'vrr = false\n'
            f'mirror_of = ""\n',
            encoding="utf-8",
        )

        procs = []
        ipc_sock = None
        comp_log_path = tmp_path / "comp.log"
        comp_log = open(comp_log_path, "w", encoding="utf-8")
        try:
            ipcd = subprocess.Popen([ipcd_bin], env=base_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            procs.append(ipcd)
            sock_path = tx_run / "ipc.sock"
            deadline = time.monotonic() + 4.0
            while time.monotonic() < deadline and not sock_path.exists():
                time.sleep(0.05)
            assert sock_path.exists(), "tinexus-ipcd did not create ipc.sock"

            comp = subprocess.Popen([comp_bin], env=base_env, stdout=comp_log, stderr=subprocess.STDOUT)
            procs.append(comp)
            wait_for(fifo_path, dump_path, lambda o, p: prim_name in o, "initial primary")

            ipc_sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            ipc_sock.connect(str(sock_path))
            seq = 1

            # 1. Saved overlapping profile loaded on hotplug MUST snap sec from -1197 to -1366!
            send_fifo(fifo_path, f"hotplug_add {sec_w} {sec_h}")
            outs, _ = wait_for(fifo_path, dump_path, lambda o, p: sec_name in o and o[sec_name]["enabled"] == 1, "hotplug saved profile")
            assert not boxes_overlap(outs[prim_name], outs[sec_name]), f"Saved overlapping profile was NOT snapped: {outs}"
            assert outs[prim_name]["x"] == 0 and outs[prim_name]["y"] == 0, f"Primary shifted unexpectedly: {outs}"
            assert outs[sec_name]["x"] == -sec_w and outs[sec_name]["y"] == 0, f"Expected sec snapped to ({-sec_w}, 0), got: {outs}"
            print(f"[OK] Saved overlapping profile snapped: {outs}")

            # 2. Move right cleanly first, then drag/apply IPC with left overlap x=-1197 -> MUST snap sec to -1366!
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                build_layout_entry_like_e2e(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                build_layout_entry_like_e2e(sec_name, prim_w, 0, sec_w, sec_h, 60000, True, False),
            ]), seq); seq += 1
            wait_for(fifo_path, dump_path, lambda o, p: o[sec_name]["x"] == prim_w and o[sec_name]["y"] == 0, "place right flush")

            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                build_layout_entry_like_e2e(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                build_layout_entry_like_e2e(sec_name, -1197, 0, sec_w, sec_h, 60000, True, False),
            ]), seq); seq += 1
            outs, _ = wait_for(
                fifo_path, dump_path,
                lambda o, p: o[sec_name]["x"] == -sec_w and o[sec_name]["y"] == 0,
                "left overlap (x=-1197) snap",
            )
            assert not boxes_overlap(outs[prim_name], outs[sec_name]), f"Apply left overlap NOT snapped: {outs}"
            print(f"[OK] Left overlap (x=-1197) snapped: {outs}")

            # 3. Drag/apply IPC with right overlap x=1500 MUST snap sec to 1920!
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                build_layout_entry_like_e2e(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                build_layout_entry_like_e2e(sec_name, 1500, 0, sec_w, sec_h, 60000, True, False),
            ]), seq); seq += 1
            outs, _ = wait_for(
                fifo_path, dump_path,
                lambda o, p: o[sec_name]["x"] == prim_w and o[sec_name]["y"] == 0,
                "right overlap snap",
            )
            assert not boxes_overlap(outs[prim_name], outs[sec_name]), f"Apply right overlap NOT snapped: {outs}"
            print(f"[OK] Right overlap (x=1500) snapped: {outs}")

            # 4. Resolution change on left-side secondary that introduces overlap MUST re-snap!
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                build_layout_entry_like_e2e(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                build_layout_entry_like_e2e(sec_name, -sec_w, 0, sec_w, sec_h, 60000, True, False),
            ]), seq); seq += 1
            wait_for(fifo_path, dump_path, lambda o, p: o[sec_name]["x"] == -sec_w, "place left flush")

            # Grow secondary width to 1600 while keeping its x=-1366 -> overlaps prim by 234px!
            send_ipc_frame(ipc_sock, MSG_DISPLAY_LAYOUT_APPLY, pack_layout_apply(0, False, [
                build_layout_entry_like_e2e(prim_name, 0, 0, prim_w, prim_h, 60000, True, True),
                build_layout_entry_like_e2e(sec_name, -sec_w, 0, 1600, 900, 60000, True, False),
            ]), seq); seq += 1
            outs, _ = wait_for(
                fifo_path, dump_path,
                lambda o, p: o[sec_name]["w"] == 1600 and o[sec_name]["x"] == -1600,
                "resize overlap snap",
            )
            assert not boxes_overlap(outs[prim_name], outs[sec_name]), f"Resize overlap NOT snapped: {outs}"
            print(f"[OK] Resize overlap snapped: {outs}")

            # 5. Mirror mode MUST still allow both outputs at (0, 0).
            send_ipc_frame(ipc_sock, MSG_DISPLAY_SET_PROJECTION, pack_projection(1), seq); seq += 1
            outs, proj = wait_for(
                fifo_path, dump_path,
                lambda o, p: p == 1 and o[prim_name]["x"] == 0 and o[sec_name]["x"] == 0,
                "Mirror stays stacked",
            )
            print(f"[OK] Mirror mode kept both at (0,0): {outs}")

            print("PASS: test_comp_extend_no_overlap")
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
            comp_log.close()
            assert comp_rc in (None, 0), f"tinexus-comp exited with {comp_rc}:\n{comp_log_path.read_text()[-1500:]}"


if __name__ == "__main__":
    raise SystemExit(main())
