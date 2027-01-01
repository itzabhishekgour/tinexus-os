#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-006: ext-session-lock-v1 client crash keeps session locked and respawns tinexus-lock."""

import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

CLIENT_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include "ext-session-lock-v1-client-protocol.h"

static struct ext_session_lock_manager_v1 *g_lock_mgr = NULL;
static int g_locked = 0;

static void on_global(void *data, struct wl_registry *reg, uint32_t name,
                      const char *iface, uint32_t ver) {
    (void)data; (void)ver;
    if (strcmp(iface, ext_session_lock_manager_v1_interface.name) == 0) {
        g_lock_mgr = wl_registry_bind(reg, name, &ext_session_lock_manager_v1_interface, 1);
    }
}
static void on_global_rm(void *d, struct wl_registry *r, uint32_t n) { (void)d;(void)r;(void)n; }
static const struct wl_registry_listener reg_l = { on_global, on_global_rm };

static void on_locked(void *d, struct ext_session_lock_v1 *l) { (void)d;(void)l; g_locked = 1; }
static void on_finished(void *d, struct ext_session_lock_v1 *l) { (void)d;(void)l; }
static const struct ext_session_lock_v1_listener lock_l = { on_locked, on_finished };

int main(void) {
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) return 2;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!g_lock_mgr) return 3;

    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(g_lock_mgr);
    ext_session_lock_v1_add_listener(lock, &lock_l, NULL);
    wl_display_flush(dpy);
    printf("LOCK_SENT\n");
    fflush(stdout);
    while (1) {
        if (wl_display_dispatch(dpy) < 0) break;
    }
    return 0;
}
"""


def send_ctl(sock_path: Path, cmd: str) -> str:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(2.0)
        s.connect(str(sock_path))
        s.sendall((cmd + "\n").encode("utf-8"))
        data = s.recv(128)
        return data.decode("utf-8", errors="replace").strip()


def main() -> int:
    comp_bin = Path(sys.argv[1]) if len(sys.argv) >= 2 else Path(os.environ.get("TINEXUS_COMP_BIN", ""))
    if not comp_bin.exists():
        print(f"SKIP: compositor binary not found: {comp_bin}")
        return 77
    lock_xml = Path("/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml")
    if not lock_xml.exists() or not shutil.which("wayland-scanner") or not shutil.which("gcc"):
        print("SKIP: wayland-scanner, gcc, or ext-session-lock-v1.xml missing")
        return 77

    tmp = Path(tempfile.mkdtemp(prefix="tinexus-ki006-"))
    comp = None
    cli = None
    try:
        for sub in ("bin", "gen", "rt", "home", "cfg"):
            (tmp / sub).mkdir(mode=0o700)

        # Generate ext-session-lock-v1 client bindings and compile minimal locker
        gen_h = tmp / "gen" / "ext-session-lock-v1-client-protocol.h"
        gen_c = tmp / "gen" / "ext-session-lock-v1-protocol.c"
        subprocess.run(["wayland-scanner", "client-header", str(lock_xml), str(gen_h)], check=True)
        subprocess.run(["wayland-scanner", "private-code", str(lock_xml), str(gen_c)], check=True)
        cli_c = tmp / "client.c"
        cli_bin = tmp / "client"
        cli_c.write_text(CLIENT_C, encoding="utf-8")
        subprocess.run(
            ["gcc", "-O2", str(cli_c), str(gen_c), f"-I{tmp / 'gen'}", "-lwayland-client", "-o", str(cli_bin)],
            check=True,
        )

        # Isolated comp + fake sibling tinexus-lock that records respawn and stays alive
        iso_comp = tmp / "bin" / comp_bin.name
        shutil.copy2(comp_bin, iso_comp)
        marker = tmp / "respawn.log"
        fake_lock = tmp / "bin" / "tinexus-lock"
        fake_lock.write_text(f"#!/bin/sh\necho $$ >> '{marker}'\nexec sleep 15\n", encoding="utf-8")
        fake_lock.chmod(0o755)

        env = os.environ.copy()
        env.update({
            "XDG_RUNTIME_DIR": str(tmp / "rt"),
            "HOME": str(tmp / "home"),
            "XDG_CONFIG_HOME": str(tmp / "cfg"),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "TINEXUS_NO_XWAYLAND": "1",
            "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={tmp / 'no-sys-bus'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp / 'no-ses-bus'}",
            "LIBSEAT_BACKEND": "noop",
        })
        comp_log = tmp / "comp.log"
        with comp_log.open("w", encoding="utf-8") as lf:
            comp = subprocess.Popen([str(iso_comp)], env=env, stdout=lf, stderr=subprocess.STDOUT)

            wl_sock = tmp / "rt" / "wayland-0"
            ctl_sock = tmp / "rt" / "tinexus" / "comp-ctl.sock"
            deadline = time.monotonic() + 8.0
            while time.monotonic() < deadline and (not wl_sock.exists() or not ctl_sock.exists()):
                time.sleep(0.05)
            assert wl_sock.exists() and ctl_sock.exists(), f"comp failed:\n{comp_log.read_text()}"

            cenv = dict(env, WAYLAND_DISPLAY="wayland-0")
            cli = subprocess.Popen([str(cli_bin)], env=cenv, stdout=subprocess.PIPE, text=True)
            line = cli.stdout.readline().strip() if cli.stdout else ""
            assert line == "LOCK_SENT", f"client did not send lock (got {line!r})"
            time.sleep(0.15)
            assert send_ctl(ctl_sock, "is_locked") == "OK", "comp did not enter locked state"

            # Crash the ext-session-lock-v1 client without unlocking
            cli.kill()
            cli.wait(timeout=3)
            cli = None

            # Must remain locked immediately and respawn tinexus-lock with bounded retry
            assert send_ctl(ctl_sock, "is_locked") == "OK", "comp unlocked after ext-session-lock crash"
            r_deadline = time.monotonic() + 2.5
            while time.monotonic() < r_deadline and not marker.exists():
                time.sleep(0.05)

            if not marker.exists():
                print(f"FAIL: tinexus-lock was not respawned after ext-session-lock-v1 crash\n{comp_log.read_text()}", file=sys.stderr)
                return 1
            pids = [p.strip() for p in marker.read_text(encoding="utf-8").splitlines() if p.strip()]
            assert send_ctl(ctl_sock, "is_locked") == "OK", "comp unlocked during respawn"
            print(f"PASS: test_ki006_ext_lock_respawn (respawned pid={pids})")
            return 0
    finally:
        if cli is not None and cli.poll() is None:
            cli.kill()
            cli.wait(timeout=2)
        if comp is not None and comp.poll() is None:
            comp.terminate()
            try:
                comp_rc = comp.wait(timeout=5)
            except subprocess.TimeoutExpired:
                comp.kill()
                comp_rc = comp.wait(timeout=2)
            assert comp_rc == 0, f"tinexus-comp exited with {comp_rc}"
        # Kill and verify zero leaked respawned stub lock processes on success, failure, or timeout
        marker = tmp / "respawn.log"
        if marker.exists():
            leaked = []
            for line in marker.read_text(encoding="utf-8", errors="replace").splitlines():
                line = line.strip()
                if not line.isdigit():
                    continue
                pid = int(line)
                try:
                    os.kill(pid, 9)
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
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
