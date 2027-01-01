#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Cross-UID behaviour test for KI-100 (root-side tinexus-splash handover).

Runs tinexus-splash as uid 0 (root-equivalent inside an unprivileged user
namespace mapped via newuidmap/newgidmap) with a 0700 pid dir and 0600
splash.pid, and runs the consumer check as a distinct unprivileged uid (1000).

A temporary LD_PRELOAD fake-framebuffer shim backs /dev/fb0 (or the test fb
path) with a memfd so the real tinexus-splash binary runs without touching the
host display hardware or /run/tinexus-splash.
"""

from __future__ import annotations

import errno
import os
import pwd
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import textwrap
import time
from pathlib import Path

SKIP_RC = 77

FAKE_FB_SHIM_C = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int g_fake_fb_fd = -1;
static const uint32_t kWidth = 320;
static const uint32_t kHeight = 240;
static const uint32_t kBpp = 32;
static const uint32_t kLineLen = 320 * 4;
static const uint32_t kMemLen = 320 * 240 * 4;

static int is_target_fb(const char* path) {
    if (!path) return 0;
    const char* target = getenv("TINEXUS_TEST_FAKE_FB");
    if (target && target[0] != '\0' && strcmp(path, target) == 0) {
        return 1;
    }
    /* Never let a tested binary touch the host's real /dev/fb0. */
    if (strcmp(path, "/dev/fb0") == 0) {
        return 1;
    }
    return 0;
}

static int make_fake_fb_fd(void) {
    static int (*real_open_internal)(const char*, int, ...) = NULL;
    if (!real_open_internal) real_open_internal = dlsym(RTLD_NEXT, "open");
    const char* backing = getenv("TINEXUS_TEST_FAKE_FB_BACKING");
    int fd = -1;
    if (backing && backing[0] != '\0') {
        fd = real_open_internal(backing, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    } else {
        fd = memfd_create("tinexus-test-fb", MFD_CLOEXEC);
    }
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)kMemLen) != 0) {
        close(fd);
        return -1;
    }
    g_fake_fb_fd = fd;
    return fd;
}

int open(const char* pathname, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (is_target_fb(pathname)) {
        return make_fake_fb_fd();
    }
    static int (*real_open)(const char*, int, ...) = NULL;
    if (!real_open) real_open = dlsym(RTLD_NEXT, "open");
    return (flags & O_CREAT) ? real_open(pathname, flags, mode) : real_open(pathname, flags);
}

int open64(const char* pathname, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (is_target_fb(pathname)) {
        return make_fake_fb_fd();
    }
    static int (*real_open64)(const char*, int, ...) = NULL;
    if (!real_open64) real_open64 = dlsym(RTLD_NEXT, "open64");
    return (flags & O_CREAT) ? real_open64(pathname, flags, mode) : real_open64(pathname, flags);
}

int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    void* arg = va_arg(ap, void*);
    va_end(ap);

    if (fd >= 0 && fd == g_fake_fb_fd) {
        if (request == FBIOGET_VSCREENINFO && arg) {
            struct fb_var_screeninfo* v = (struct fb_var_screeninfo*)arg;
            memset(v, 0, sizeof(*v));
            v->xres = kWidth;
            v->yres = kHeight;
            v->xres_virtual = kWidth;
            v->yres_virtual = kHeight;
            v->bits_per_pixel = kBpp;
            v->red.offset = 16;
            v->red.length = 8;
            v->green.offset = 8;
            v->green.length = 8;
            v->blue.offset = 0;
            v->blue.length = 8;
            return 0;
        }
        if (request == FBIOGET_FSCREENINFO && arg) {
            struct fb_fix_screeninfo* f = (struct fb_fix_screeninfo*)arg;
            memset(f, 0, sizeof(*f));
            strncpy(f->id, "testfb", sizeof(f->id) - 1);
            f->smem_len = kMemLen;
            f->line_length = kLineLen;
            return 0;
        }
    }

    static int (*real_ioctl)(int, unsigned long, ...) = NULL;
    if (!real_ioctl) real_ioctl = dlsym(RTLD_NEXT, "ioctl");
    return real_ioctl(fd, request, arg);
}

int close(int fd) {
    if (fd >= 0 && fd == g_fake_fb_fd) {
        g_fake_fb_fd = -1;
    }
    static int (*real_close)(int) = NULL;
    if (!real_close) real_close = dlsym(RTLD_NEXT, "close");
    return real_close(fd);
}
"""


def find_subid_start(path: Path, username: str, uid: str) -> int | None:
    if not path.is_file():
        return None
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        parts = line.split(":")
        if len(parts) >= 3 and parts[0] in (username, uid):
            try:
                start = int(parts[1])
                count = int(parts[2])
                if count >= 1:
                    return start
            except ValueError:
                continue
    return None


def find_splash_binary() -> Path | None:
    env_bin = os.environ.get("TINEXUS_SPLASH_BIN")
    if env_bin:
        p = Path(env_bin)
        return p if p.is_file() and os.access(p, os.X_OK) else None
    repo = Path(__file__).resolve().parents[2]
    for rel in ("build/debug/bin/tinexus-splash", "build/bin/tinexus-splash"):
        cand = repo / rel
        if cand.is_file() and os.access(cand, os.X_OK):
            return cand
    return None


def compile_shim(tmpdir: Path) -> Path:
    cc = shutil.which("cc") or shutil.which("gcc")
    if not cc:
        raise RuntimeError("no C compiler found")
    src = tmpdir / "fake_fb.c"
    so = tmpdir / "libfake_fb.so"
    src.write_text(FAKE_FB_SHIM_C, encoding="utf-8")
    subprocess.run(
        [cc, "-shared", "-fPIC", "-O2", str(src), "-ldl", "-o", str(so)],
        check=True,
        capture_output=True,
        text=True,
    )
    os.chmod(so, 0o755)
    return so


def build_inner_script() -> str:
    return textwrap.dedent(
        r"""
        import errno
        import os
        import signal
        import stat
        import subprocess
        import sys
        import time
        from pathlib import Path

        READY_FD = int(sys.argv[1])
        GO_FD = int(sys.argv[2])
        SPLASH_BIN = sys.argv[3]
        SHIM_SO = sys.argv[4]
        WORKDIR = Path(sys.argv[5])

        # Create a fresh user namespace before parent writes uid_map/gid_map.
        os.unshare(os.CLONE_NEWUSER)
        os.write(READY_FD, b"r")
        os.close(READY_FD)
        ack = os.read(GO_FD, 1)
        os.close(GO_FD)
        if ack != b"g":
            sys.exit(2)

        os.setgid(0)
        os.setuid(0)
        assert os.geteuid() == 0, f"expected euid 0 in userns, got {os.geteuid()}"

        base_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "LD_PRELOAD": SHIM_SO,
            "TINEXUS_TEST_FAKE_FB": str(WORKDIR / "fake-fb0"),
            "HOME": str(WORKDIR / "home"),
            "XDG_RUNTIME_DIR": str(WORKDIR / "xdg"),
        }
        (WORKDIR / "home").mkdir(mode=0o755, exist_ok=True)
        (WORKDIR / "xdg").mkdir(mode=0o700, exist_ok=True)
        os.chmod(WORKDIR, 0o755)

        def kill_proc(proc: subprocess.Popen[bytes] | None) -> None:
            if proc is None or proc.poll() is not None:
                return
            try:
                proc.terminate()
                proc.wait(timeout=1.5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=1.5)

        def wait_for_pidfile(pid_path: Path, timeout: float = 2.0) -> int:
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                if pid_path.is_file():
                    raw = pid_path.read_text(encoding="utf-8").strip()
                    if raw.isdigit():
                        return int(raw)
                time.sleep(0.02)
            raise AssertionError(f"timed out waiting for PID file {pid_path}")

        def verify_unprivileged_blocked(pid_dir: Path, pid_file: Path, splash_pid: int) -> None:
            st_dir = os.lstat(pid_dir)
            st_file = os.lstat(pid_file)
            assert st_dir.st_uid == 0 and stat.S_IMODE(st_dir.st_mode) == 0o700, (
                f"expected 0700 root pid dir, got uid={st_dir.st_uid} mode={oct(stat.S_IMODE(st_dir.st_mode))}"
            )
            assert st_file.st_uid == 0 and stat.S_IMODE(st_file.st_mode) == 0o600, (
                f"expected 0600 root splash.pid, got uid={st_file.st_uid} mode={oct(stat.S_IMODE(st_file.st_mode))}"
            )

            # Run the consumer strictly as uid/gid 1000 inside this user namespace.
            consumer_code = (
                "import errno, os, signal, sys\n"
                "pid_file = sys.argv[1]\n"
                "splash_pid = int(sys.argv[2])\n"
                "assert os.geteuid() == 1000\n"
                "try:\n"
                "    open(pid_file, 'r').close()\n"
                "    raise AssertionError('unprivileged consumer unexpectedly read splash.pid')\n"
                "except PermissionError as e:\n"
                "    assert e.errno == errno.EACCES, f'expected EACCES, got {e}'\n"
                "try:\n"
                "    os.kill(splash_pid, signal.SIGTERM)\n"
                "    raise AssertionError('unprivileged consumer unexpectedly signaled root splash')\n"
                "except PermissionError as e:\n"
                "    assert e.errno == errno.EPERM, f'expected EPERM, got {e}'\n"
                "print('CONSUMER_BLOCKED_OK')\n"
            )
            res = subprocess.run(
                [sys.executable, "-c", consumer_code, str(pid_file), str(splash_pid)],
                user=1000,
                group=1000,
                capture_output=True,
                text=True,
                timeout=5,
            )
            assert res.returncode == 0 and "CONSUMER_BLOCKED_OK" in res.stdout, (
                f"unprivileged isolation check failed: rc={res.returncode} out={res.stdout!r} err={res.stderr!r}"
            )

        def write_drm_clients(dri_dir: Path, card: str, rows: list[str]) -> None:
            card_dir = dri_dir / card
            card_dir.mkdir(parents=True, exist_ok=True)
            header = f"{'command':>20s} {'tgid':>5s} {'dev':>3s} master a {'uid':>5s} {'magic':>10s}\n"
            body = "".join(r + "\n" for r in rows)
            tmp = card_dir / "clients.tmp"
            tmp.write_text(header + body, encoding="utf-8")
            os.replace(tmp, card_dir / "clients")

        # Scenario 1: DRM master takeover (unprivileged consumer blocked, root splash exits on its own).
        s1_dir = WORKDIR / "s1"
        s1_pid_dir = s1_dir / "pid"
        s1_dri = s1_dir / "dri"
        s1_dri.mkdir(parents=True, exist_ok=True)
        os.chmod(s1_dir, 0o755)
        proc = subprocess.Popen(
            [
                SPLASH_BIN,
                "--fb-device", str(WORKDIR / "fake-fb0"),
                "--pid-dir", str(s1_pid_dir),
                "--dri-clients-dir", str(s1_dri),
                "--max-runtime-ms", "15000",
            ],
            env=base_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            # Handle pre-fix binary that ignores CLI args and falls back to XDG_RUNTIME_DIR.
            pid_file = s1_pid_dir / "splash.pid"
            if not pid_file.is_file():
                alt = WORKDIR / "xdg" / "tinexus" / "splash" / "splash.pid"
                deadline = time.monotonic() + 2.0
                while time.monotonic() < deadline and not pid_file.is_file() and not alt.is_file():
                    time.sleep(0.02)
                if not pid_file.is_file() and alt.is_file():
                    s1_pid_dir = alt.parent
                    pid_file = alt
            splash_pid = wait_for_pidfile(pid_file, timeout=2.0)
            verify_unprivileged_blocked(s1_pid_dir, pid_file, splash_pid)
            assert proc.poll() is None, "splash exited before DRM master takeover"

            # Non-master helper and self-master row must NOT trigger exit.
            write_drm_clients(
                s1_dri,
                "0",
                [
                    f"{'logind helper':>20s} {99999:>5d} {0:>3d}   n    n {0:>5d} {0:>10d}",
                    f"{'tinexus-splash':>20s} {splash_pid:>5d} {0:>3d}   y    y {0:>5d} {1:>10d}",
                ],
            )
            time.sleep(0.6)
            assert proc.poll() is None, "splash prematurely exited on non-master / self DRM client"

            # Another process (command containing spaces) takes DRM master -> splash must self-exit 0.
            write_drm_clients(
                s1_dri,
                "0",
                [
                    f"{'my compositor':>20s} {os.getpid():>5d} {0:>3d}   y    y {1000:>5d} {42:>10d}",
                ],
            )
            try:
                rc = proc.wait(timeout=2.5)
            except subprocess.TimeoutExpired:
                raise AssertionError("splash did not self-exit after another DRM master took over")
            assert rc == 0, f"splash exited with rc={rc} on DRM master takeover"
            assert not pid_file.exists(), "splash left stale splash.pid after DRM master exit"
        finally:
            kill_proc(proc)

        # Scenario 2: Safe monotonic timeout (when no DRM master appears).
        s2_dir = WORKDIR / "s2"
        s2_pid_dir = s2_dir / "pid"
        s2_dri = s2_dir / "dri"
        s2_dri.mkdir(parents=True, exist_ok=True)
        os.chmod(s2_dir, 0o755)
        proc = subprocess.Popen(
            [
                SPLASH_BIN,
                "--fb-device", str(WORKDIR / "fake-fb0"),
                "--pid-dir", str(s2_pid_dir),
                "--dri-clients-dir", str(s2_dri),
                "--max-runtime-ms", "500",
            ],
            env=base_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            pid_file = s2_pid_dir / "splash.pid"
            splash_pid = wait_for_pidfile(pid_file, timeout=2.0)
            verify_unprivileged_blocked(s2_pid_dir, pid_file, splash_pid)
            try:
                rc = proc.wait(timeout=2.5)
            except subprocess.TimeoutExpired:
                raise AssertionError("splash did not self-exit after --max-runtime-ms elapsed")
            assert rc == 0, f"splash exited with rc={rc} on timeout"
            assert not pid_file.exists(), "splash left stale splash.pid after timeout exit"
        finally:
            kill_proc(proc)

        # Scenario 3: Root-side --stop-existing stops running splash cleanly (as used by sddm/greetd drop-ins).
        s3_dir = WORKDIR / "s3"
        s3_pid_dir = s3_dir / "pid"
        s3_dri = s3_dir / "dri"
        s3_dri.mkdir(parents=True, exist_ok=True)
        os.chmod(s3_dir, 0o755)
        proc = subprocess.Popen(
            [
                SPLASH_BIN,
                "--fb-device", str(WORKDIR / "fake-fb0"),
                "--pid-dir", str(s3_pid_dir),
                "--dri-clients-dir", str(s3_dri),
                "--max-runtime-ms", "15000",
            ],
            env=base_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            pid_file = s3_pid_dir / "splash.pid"
            splash_pid = wait_for_pidfile(pid_file, timeout=2.0)
            verify_unprivileged_blocked(s3_pid_dir, pid_file, splash_pid)

            stop_res = subprocess.run(
                [SPLASH_BIN, "--stop-existing", "--pid-dir", str(s3_pid_dir)],
                env=base_env,
                capture_output=True,
                text=True,
                timeout=5,
            )
            assert stop_res.returncode == 0, f"--stop-existing failed: rc={stop_res.returncode}"
            rc = proc.wait(timeout=2.0)
            assert rc == 0, f"splash exited with rc={rc} after --stop-existing"
            assert not pid_file.exists(), "splash left stale splash.pid after --stop-existing"
        finally:
            kill_proc(proc)

        # Scenario 4: --stop-existing cleans up stale and corrupt splash.pid files.
        stale_pid = s3_pid_dir / "splash.pid"
        s3_pid_dir.mkdir(parents=True, exist_ok=True)
        os.chmod(s3_pid_dir, 0o700)
        stale_pid.write_text("999999\n", encoding="utf-8")
        os.chmod(stale_pid, 0o600)
        noop_res = subprocess.run(
            [SPLASH_BIN, "--stop-existing", "--pid-dir", str(s3_pid_dir)],
            env=base_env,
            capture_output=True,
            text=True,
            timeout=5,
        )
        assert noop_res.returncode == 0, f"stale --stop-existing failed: rc={noop_res.returncode}"
        assert not stale_pid.exists(), "stale dead-PID splash.pid was not cleaned up"

        stale_pid.write_text("not-a-pid\n", encoding="utf-8")
        os.chmod(stale_pid, 0o600)
        corrupt_res = subprocess.run(
            [SPLASH_BIN, "--stop-existing", "--pid-dir", str(s3_pid_dir)],
            env=base_env,
            capture_output=True,
            text=True,
            timeout=5,
        )
        assert corrupt_res.returncode == 0, f"corrupt --stop-existing failed: rc={corrupt_res.returncode}"
        assert not stale_pid.exists(), "corrupt splash.pid was not cleaned up"

        # Scenario 5: Background clear self-heals, and does NOT redraw after DRM master takeover.
        s5_dir = WORKDIR / "s5"
        s5_pid_dir = s5_dir / "pid"
        s5_dri = s5_dir / "dri"
        s5_fb_backing = s5_dir / "fb.bin"
        s5_dri.mkdir(parents=True, exist_ok=True)
        os.chmod(s5_dir, 0o755)
        s5_env = dict(base_env)
        s5_env["TINEXUS_TEST_FAKE_FB_BACKING"] = str(s5_fb_backing)
        proc = subprocess.Popen(
            [
                SPLASH_BIN,
                "--fb-device", str(WORKDIR / "fake-fb0"),
                "--pid-dir", str(s5_pid_dir),
                "--dri-clients-dir", str(s5_dri),
                "--max-runtime-ms", "15000",
            ],
            env=s5_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            pid_file = s5_pid_dir / "splash.pid"
            wait_for_pidfile(pid_file, timeout=2.0)
            # Wait for initial #191816 background draw (BGRX: 0x16, 0x18, 0x19).
            expected_px = bytes([0x16, 0x18, 0x19])
            deadline = time.monotonic() + 2.0
            while time.monotonic() < deadline:
                if s5_fb_backing.is_file() and s5_fb_backing.stat().st_size >= 320 * 240 * 4:
                    data = s5_fb_backing.read_bytes()
                    if data[:3] == expected_px:
                        break
                time.sleep(0.03)
            assert s5_fb_backing.read_bytes()[:3] == expected_px, "initial splash bg not drawn"

            # Simulate fbcon/systemd clearing /dev/fb0 to black -> splash must self-heal.
            s5_fb_backing.write_bytes(bytes(320 * 240 * 4))
            deadline = time.monotonic() + 1.5
            while time.monotonic() < deadline:
                if s5_fb_backing.read_bytes()[:3] == expected_px:
                    break
                time.sleep(0.03)
            assert s5_fb_backing.read_bytes()[:3] == expected_px, (
                "splash did not self-heal after framebuffer background was cleared to black"
            )

            # Once another DRM master takes over (SDDM/compositor), clearing fb must NOT trigger redraw.
            write_drm_clients(
                s5_dri,
                "0",
                [f"{'my compositor':>20s} {os.getpid():>5d} {0:>3d}   y    y {1000:>5d} {77:>10d}"],
            )
            rc = proc.wait(timeout=2.5)
            assert rc == 0, f"s5 splash exited with rc={rc}"
            assert not pid_file.exists(), "s5 splash left stale splash.pid"
            s5_fb_backing.write_bytes(bytes(320 * 240 * 4))
            time.sleep(0.3)
            assert s5_fb_backing.read_bytes()[:3] == b"\x00\x00\x00", (
                "splash redrew after DRM master takeover"
            )
        finally:
            kill_proc(proc)

        print("INNER_KI100_OK")
        """
    )


def main() -> int:
    splash_bin = find_splash_binary()
    if splash_bin is None:
        print("SKIP: tinexus-splash binary not found", file=sys.stderr)
        return SKIP_RC

    newuidmap = shutil.which("newuidmap")
    newgidmap = shutil.which("newgidmap")
    if not newuidmap or not newgidmap:
        print("SKIP: newuidmap/newgidmap not available", file=sys.stderr)
        return SKIP_RC

    pw = pwd.getpwuid(os.getuid())
    subuid = find_subid_start(Path("/etc/subuid"), pw.pw_name, str(os.getuid()))
    subgid = find_subid_start(Path("/etc/subgid"), pw.pw_name, str(os.getgid()))
    if subuid is None or subgid is None:
        print("SKIP: subordinate UID/GID range unavailable for cross-UID userns test", file=sys.stderr)
        return SKIP_RC

    with tempfile.TemporaryDirectory(prefix="tinexus-ki100-") as tmp:
        tmpdir = Path(tmp)
        os.chmod(tmpdir, 0o755)
        try:
            shim_so = compile_shim(tmpdir)
        except (RuntimeError, subprocess.CalledProcessError) as exc:
            print(f"SKIP: failed to compile fake-fb shim: {exc}", file=sys.stderr)
            return SKIP_RC

        inner_py = tmpdir / "inner.py"
        inner_py.write_text(build_inner_script(), encoding="utf-8")
        os.chmod(inner_py, 0o755)

        ready_r, ready_w = os.pipe()
        go_r, go_w = os.pipe()
        proc = subprocess.Popen(
            [
                sys.executable,
                str(inner_py),
                str(ready_w),
                str(go_r),
                str(splash_bin),
                str(shim_so),
                str(tmpdir),
            ],
            pass_fds=(ready_w, go_r),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        os.close(ready_w)
        os.close(go_r)

        try:
            ready = os.read(ready_r, 1)
            os.close(ready_r)
            if ready != b"r":
                out, err = proc.communicate(timeout=5)
                print(f"SKIP: userns setup failed: out={out!r} err={err!r}", file=sys.stderr)
                return SKIP_RC

            uid_res = subprocess.run(
                [newuidmap, str(proc.pid), "0", str(os.getuid()), "1", "1000", str(subuid), "1"],
                capture_output=True,
                text=True,
            )
            gid_res = subprocess.run(
                [newgidmap, str(proc.pid), "0", str(os.getgid()), "1", "1000", str(subgid), "1"],
                capture_output=True,
                text=True,
            )
            if uid_res.returncode != 0 or gid_res.returncode != 0:
                os.write(go_w, b"x")
                os.close(go_w)
                proc.wait(timeout=5)
                print(
                    f"SKIP: newuidmap/newgidmap rejected mapping: uid={uid_res.stderr!r} gid={gid_res.stderr!r}",
                    file=sys.stderr,
                )
                return SKIP_RC

            os.write(go_w, b"g")
            os.close(go_w)

            out, err = proc.communicate(timeout=20)
            if proc.returncode != 0 or "INNER_KI100_OK" not in out:
                print(f"FAIL: rc={proc.returncode}\nstdout:\n{out}\nstderr:\n{err}", file=sys.stderr)
                return 1
        except BaseException:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
            raise

    print("PASS: test_ki100_splash_pid (cross-UID isolation, DRM-master exit, timeout, --stop-existing)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
