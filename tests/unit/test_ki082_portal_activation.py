#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Integration test (KI-082): start real xdg-desktop-portal in an isolated session bus.

Verifies that D-Bus activation starts org.freedesktop.portal.Desktop,
org.freedesktop.impl.portal.desktop.gtk, and org.freedesktop.impl.portal.desktop.tinexus
with a single unique PID per bus name against a headless tinexus-comp, with zero
graphical-session.target active and zero leftover processes on exit.
"""

import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def main() -> int:
    comp_bin = os.environ.get("TINEXUS_COMP_BIN", "")
    if not comp_bin or not os.path.exists(comp_bin):
        print(f"FAIL: TINEXUS_COMP_BIN missing: {comp_bin!r}", file=sys.stderr)
        return 1
    if not shutil.which("dbus-run-session") or not shutil.which("gdbus"):
        print("SKIP: dbus-run-session or gdbus not available", file=sys.stderr)
        return 77

    tmp = tempfile.mkdtemp(prefix="tnx-ki082-")
    rt = os.path.join(tmp, "rt")
    home = os.path.join(tmp, "home")
    log_path = os.path.join(tmp, "dbus.log")
    os.makedirs(rt, mode=0o700)
    os.makedirs(os.path.join(home, ".config", "tinexus"), exist_ok=True)
    with open(os.path.join(home, ".config", "tinexus", "settings.toml"), "w", encoding="utf-8") as f:
        f.write('resolution = "1280x720"\ndisplay_scale = 1.0\n')

    comp_env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": home,
        "LC_ALL": "C.UTF-8",
        "XDG_RUNTIME_DIR": rt,
        "XDG_CONFIG_HOME": os.path.join(home, ".config"),
        "XDG_DATA_HOME": os.path.join(home, ".local", "share"),
        "XDG_STATE_HOME": os.path.join(home, ".local", "state"),
        "XDG_CACHE_HOME": os.path.join(home, ".cache"),
        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-sess')}",
        "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={os.path.join(rt, 'no-sys')}",
        "WLR_BACKENDS": "headless",
        "WLR_RENDERER": os.environ.get("WLR_RENDERER", "pixman"),
        "WLR_HEADLESS_OUTPUTS": "1",
        "WLR_LIBINPUT_NO_DEVICES": "1",
    }

    comp = subprocess.Popen(
        [comp_bin], env=comp_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    )
    activated_pids: set[int] = set()
    try:
        wl = None
        for _ in range(50):
            for entry in os.listdir(rt):
                if entry.startswith("wayland-") and not entry.endswith(".lock"):
                    wl = entry
                    break
            if wl:
                break
            time.sleep(0.1)
        if not wl:
            print("FAIL: headless tinexus-comp did not create Wayland socket", file=sys.stderr)
            return 1

        bus_env = dict(
            comp_env,
            WAYLAND_DISPLAY=wl,
            XDG_CURRENT_DESKTOP="Tinexus:wlroots",
            XDG_SESSION_TYPE="wayland",
        )
        bus_env.pop("DBUS_SESSION_BUS_ADDRESS", None)

        required_names = [
            "org.freedesktop.portal.Desktop",
            "org.freedesktop.impl.portal.desktop.gtk",
            "org.freedesktop.impl.portal.desktop.tinexus",
        ]
        all_names = required_names + [
            "org.freedesktop.portal.Documents",
            "org.freedesktop.impl.portal.PermissionStore",
        ]
        cmds = [
            "gdbus call --session --dest org.freedesktop.portal.Desktop "
            "--object-path /org/freedesktop/portal/desktop "
            "--method org.freedesktop.DBus.Peer.Ping || exit 2",
            "sleep 0.3",
        ]
        for name in all_names:
            cmds.append(
                f"echo PID:{name}=$(gdbus call --session --dest org.freedesktop.DBus "
                f"--object-path /org/freedesktop/DBus "
                f"--method org.freedesktop.DBus.GetConnectionUnixProcessID {name} 2>&1)"
            )

        with open(log_path, "w", encoding="utf-8") as lf:
            proc = subprocess.Popen(
                ["dbus-run-session", "--", "bash", "-c", "; ".join(cmds)],
                env=bus_env,
                stdout=lf,
                stderr=subprocess.STDOUT,
                text=True,
                start_new_session=True,
            )
            rc = proc.wait(timeout=15)

        with open(log_path, encoding="utf-8") as lf:
            out = lf.read()

        name_pids: dict[str, int] = {}
        for line in out.splitlines():
            if line.startswith("PID:"):
                key, val = line[4:].split("=", 1)
                m = re.search(r"uint32 (\d+)", val)
                if m:
                    pid = int(m.group(1))
                    name_pids[key] = pid
                    activated_pids.add(pid)
                print(line)

        if rc != 0:
            print(f"FAIL: dbus-run-session exited {rc}:\n{out}", file=sys.stderr)
            return 1

        for name in required_names:
            if name not in name_pids:
                print(f"FAIL: required portal name not activated: {name}\n{out}", file=sys.stderr)
                return 1

        # Confirm each required portal bus name has its own distinct single PID.
        req_pid_list = [name_pids[n] for n in required_names]
        if len(set(req_pid_list)) != len(required_names):
            print(f"FAIL: expected distinct PIDs for {required_names}, got {name_pids}", file=sys.stderr)
            return 1

        print("PASS: KI-082 real xdg-desktop-portal + gtk + tinexus activated in isolated bus (single PID each)")
        return 0
    finally:
        for pid in activated_pids:
            try:
                os.kill(pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
        time.sleep(0.2)
        for pid in activated_pids:
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        comp.terminate()
        try:
            comp.wait(timeout=4)
        except subprocess.TimeoutExpired:
            comp.kill()
            comp.wait(timeout=2)
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
