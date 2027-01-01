#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify compositor lock_confirm/is_locked IPC and fail-closed suspend guards."""

import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def send_ctl(sock_path: Path, cmd: str, timeout: float = 2.0) -> str:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(timeout)
        s.connect(str(sock_path))
        s.sendall((cmd + "\n").encode("utf-8"))
        data = b""
        while b"\n" not in data:
            chunk = s.recv(128)
            if not chunk:
                break
            data += chunk
        return data.decode("utf-8", errors="replace").strip()


def check_source_guards(repo: Path) -> list[str]:
    errors = []

    idle_cpp = (repo / "src/comp/backend/wlroots_idle_power.cpp").read_text(encoding="utf-8")
    if "bool WlrootsBackend::trigger_session_lock_if_enabled()" not in idle_cpp:
        errors.append("trigger_session_lock_if_enabled() does not return bool")
    if idle_cpp.count("trigger_session_lock_if_enabled()") < 5:
        errors.append("expected trigger_session_lock_if_enabled() callers to be intact")
    if "if (!self->trigger_session_lock_if_enabled())" not in idle_cpp:
        errors.append("handle_idle_timer() does not gate suspend on trigger_session_lock_if_enabled()")
    switch_idx = idle_cpp.find("void WlrootsBackend::setup_switch(")
    if switch_idx < 0:
        errors.append("setup_switch() not found in wlroots_idle_power.cpp")
    else:
        switch_body = idle_cpp[switch_idx:]
        if "trigger_session_lock_if_enabled()" not in switch_body:
            errors.append("setup_switch() lid close does not trigger session lock")
        if "request_logind_suspend()" in switch_body:
            errors.append("setup_switch() lid close still calls request_logind_suspend() (logind owns lid suspend)")

    sleep_cpp = (repo / "src/session/sleep_inhibitor.cpp").read_text(encoding="utf-8")
    if "bool SleepInhibitor::ensure_lock_screen_active()" not in sleep_cpp:
        errors.append("SleepInhibitor::ensure_lock_screen_active() does not return bool")
    if "request_compositor_lock_and_confirm" not in sleep_cpp:
        errors.append("SleepInhibitor does not confirm lock via comp-ctl.sock")
    if "if (is_lock_on_sleep_enabled() && !ensure_lock_screen_active())" not in sleep_cpp:
        errors.append("handle_prepare_for_sleep() releases delay inhibitor even when lock fails")

    sys_cpp = (repo / "src/settings-ui/qt/controllers/SystemController.cpp").read_text(encoding="utf-8")
    if "request_compositor_lock_and_confirm" not in sys_cpp:
        errors.append("SystemController::sessionSuspend() does not confirm lock via comp-ctl.sock")

    return errors


def check_headless_comp_ctl(comp_bin: Path) -> list[str]:
    errors = []
    tmp_root = Path(tempfile.mkdtemp(prefix="tinexus-lock-guard-"))
    comp_proc = None
    try:
        xdg_rt = tmp_root / "runtime"
        home = tmp_root / "home"
        cfg = tmp_root / "config"
        xdg_rt.mkdir(mode=0o700)
        home.mkdir(mode=0o700)
        cfg.mkdir(mode=0o700)
        ctl_sock = xdg_rt / "tinexus" / "comp-ctl.sock"

        # Copy comp into an isolated dir with a failing stub tinexus-lock sibling so we
        # test fail-closed cover confirmation without EVER executing /usr/bin/tinexus-lock.
        isolated_dir = tmp_root / "bin"
        isolated_dir.mkdir(mode=0o700)
        isolated_comp = isolated_dir / comp_bin.name
        shutil.copy2(comp_bin, isolated_comp)
        stub_pids = tmp_root / "spawned_locks.pid"
        stub_lock = isolated_dir / "tinexus-lock"
        stub_lock.write_text(f"#!/bin/sh\necho $$ >> '{stub_pids}'\nexit 1\n", encoding="utf-8")
        stub_lock.chmod(0o755)

        env = os.environ.copy()
        env.update({
            "XDG_RUNTIME_DIR": str(xdg_rt),
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(cfg),
            "LD_LIBRARY_PATH": str(comp_bin.parent.parent / "lib"),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "TINEXUS_NO_XWAYLAND": "1",
            "TINEXUS_LOG_LEVEL": "info",
            "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent/tinexus-test-system-bus",
            "DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent/tinexus-test-session-bus",
            "LIBSEAT_BACKEND": "noop",
        })

        comp_proc = subprocess.Popen(
            [str(isolated_comp)],
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

        deadline = time.monotonic() + 8.0
        while time.monotonic() < deadline:
            if ctl_sock.exists():
                break
            if comp_proc.poll() is not None:
                out = comp_proc.stdout.read() if comp_proc.stdout else ""
                errors.append(f"tinexus-comp exited early ({comp_proc.returncode}): {out[-400:]}")
                return errors
            time.sleep(0.05)

        if not ctl_sock.exists():
            errors.append("comp-ctl.sock never appeared")
            return errors

        initial = send_ctl(ctl_sock, "is_locked")
        if initial != "MISS":
            errors.append(f"expected initial is_locked=MISS, got {initial!r}")

        confirmed = send_ctl(ctl_sock, "lock_confirm")
        if confirmed != "OK":
            errors.append(f"expected lock_confirm=OK (lock UI or fail-closed cover), got {confirmed!r}")

        after = send_ctl(ctl_sock, "is_locked")
        if after != "OK":
            errors.append(f"expected is_locked=OK after lock_confirm, got {after!r}")

        # Even after a failed lock-client exec/respawn tick, the compositor must remain locked
        # with its opaque black cover active.
        time.sleep(0.5)
        still_locked = send_ctl(ctl_sock, "is_locked")
        if still_locked != "OK":
            errors.append(f"expected is_locked=OK after failed lock-client start, got {still_locked!r}")
    finally:
        if comp_proc is not None and comp_proc.poll() is None:
            comp_proc.terminate()
            try:
                comp_proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                comp_proc.kill()
                comp_proc.wait(timeout=2)
        stub_pids = tmp_root / "spawned_locks.pid"
        if stub_pids.exists():
            leaked = []
            for line in stub_pids.read_text(encoding="utf-8", errors="replace").splitlines():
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
            if leaked:
                errors.append(f"Leaked stub lock processes: {leaked}")
        shutil.rmtree(tmp_root, ignore_errors=True)
    return errors


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    comp_bin = Path(sys.argv[1]) if len(sys.argv) >= 2 else repo / "build/debug/bin/tinexus-comp"

    errors = check_source_guards(repo)
    if comp_bin.exists():
        errors.extend(check_headless_comp_ctl(comp_bin))
    else:
        errors.append(f"compositor binary not found: {comp_bin}")

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1

    print("PASS: test_suspend_lock_guard")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
