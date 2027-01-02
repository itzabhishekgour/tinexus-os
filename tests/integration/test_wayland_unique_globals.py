#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Regression test: verify tinexus-comp advertises every singleton Wayland global at most once."""

import collections
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

MULTI_INSTANCE_ALLOWED = {"wl_output"}


def list_globals(wl_sock_path):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(3.0)
    s.connect(wl_sock_path)

    def send_msg(obj_id, opcode, payload=b""):
        size = 8 + len(payload)
        s.sendall(struct.pack("<IHH", obj_id, opcode, size) + payload)

    def recv_exact(n):
        buf = bytearray()
        while len(buf) < n:
            chunk = s.recv(n - len(buf))
            if not chunk:
                return None
            buf.extend(chunk)
        return bytes(buf)

    # wl_display#1.get_registry(new_id=2), wl_display#1.sync(new_id=3)
    send_msg(1, 1, struct.pack("<I", 2))
    send_msg(1, 0, struct.pack("<I", 3))

    globals_found = []
    end = time.monotonic() + 3.0
    while time.monotonic() < end:
        hdr = recv_exact(8)
        if not hdr:
            break
        obj_id, op_and_sz = struct.unpack("<II", hdr)
        opcode = op_and_sz & 0xFFFF
        size = op_and_sz >> 16
        body = recv_exact(size - 8) if size > 8 else b""
        if obj_id == 2 and opcode == 0 and body:
            name = struct.unpack_from("<I", body, 0)[0]
            slen = struct.unpack_from("<I", body, 4)[0]
            iface = body[8 : 8 + slen].rstrip(b"\0").decode("utf-8", "ignore")
            pad = (4 - (slen % 4)) % 4
            ver = struct.unpack_from("<I", body, 8 + slen + pad)[0]
            globals_found.append((name, iface, ver))
        elif obj_id == 3 and opcode == 0:
            break
    s.close()
    return globals_found


def main():
    comp_bin = os.environ.get("TINEXUS_COMP_BIN", "")
    if not comp_bin or not os.path.exists(comp_bin):
        print(f"SKIP/FAIL: TINEXUS_COMP_BIN missing: {comp_bin!r}", file=sys.stderr)
        return 1

    tmp = tempfile.mkdtemp(prefix="tnx-globals-test-")
    rt = os.path.join(tmp, "rt")
    home = os.path.join(tmp, "home")
    os.makedirs(rt, mode=0o700)
    os.makedirs(os.path.join(home, ".config", "tinexus"), exist_ok=True)
    with open(os.path.join(home, ".config", "tinexus", "settings.toml"), "w") as f:
        f.write('resolution = "1280x720"\ndisplay_scale = 1.0\n')

    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": home,
        "LC_ALL": "C.UTF-8",
        "XDG_RUNTIME_DIR": rt,
        "XDG_CONFIG_HOME": os.path.join(home, ".config"),
        "XDG_DATA_HOME": os.path.join(home, ".local", "share"),
        "XDG_STATE_HOME": os.path.join(home, ".local", "state"),
        "XDG_CACHE_HOME": os.path.join(home, ".cache"),
        "WLR_BACKENDS": "headless",
        "WLR_RENDERER": os.environ.get("WLR_RENDERER", "pixman"),
        "WLR_HEADLESS_OUTPUTS": "1",
        "WLR_LIBINPUT_NO_DEVICES": "1",
        "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-such-system-bus')}",
        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-such-session-bus')}",
    }

    comp = subprocess.Popen([comp_bin], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        wl = None
        for _ in range(50):
            for n in os.listdir(rt):
                if n.startswith("wayland-") and not n.endswith(".lock"):
                    wl = n
                    break
            if wl:
                break
            time.sleep(0.1)
        if not wl:
            print("FAIL: compositor did not create a Wayland socket", file=sys.stderr)
            return 1

        globals_found = list_globals(os.path.join(rt, wl))
        counts = collections.Counter(iface for _, iface, _ in globals_found)
        versions = collections.defaultdict(list)
        for _, iface, ver in globals_found:
            versions[iface].append(ver)

        print(f"Total globals advertised: {len(globals_found)}")
        duplicates = {
            iface: (cnt, versions[iface])
            for iface, cnt in sorted(counts.items())
            if cnt > 1 and iface not in MULTI_INSTANCE_ALLOWED
        }
        if duplicates:
            print(f"FAIL: Duplicate singleton Wayland globals detected: {duplicates}", file=sys.stderr)
            return 1

        if counts["wl_shm"] != 1:
            print(f"FAIL: Expected exactly 1 wl_shm global, got {counts['wl_shm']}", file=sys.stderr)
            return 1
        if versions["wl_shm"][0] < 2:
            print(f"FAIL: Expected wl_shm version >= 2, got {versions['wl_shm']}", file=sys.stderr)
            return 1
        if counts["zwp_linux_dmabuf_v1"] > 1:
            print(f"FAIL: Expected at most 1 zwp_linux_dmabuf_v1 global, got {counts['zwp_linux_dmabuf_v1']}", file=sys.stderr)
            return 1

        print(
            f"PASS: All singleton globals unique (wl_shm={versions['wl_shm']}, "
            f"zwp_linux_dmabuf_v1={versions.get('zwp_linux_dmabuf_v1', [])})"
        )
        return 0
    finally:
        comp.terminate()
        try:
            comp_rc = comp.wait(timeout=3)
        except subprocess.TimeoutExpired:
            comp.kill()
            comp_rc = comp.wait(timeout=2)
        shutil.rmtree(tmp, ignore_errors=True)
        assert comp_rc == 0, f"tinexus-comp exited with {comp_rc}"


if __name__ == "__main__":
    raise SystemExit(main())
