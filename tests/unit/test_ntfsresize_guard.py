#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Unit tests for tools/tinexus-ntfsresize-guard (no root / no real disks touched)."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
GUARD = REPO_ROOT / "tools" / "tinexus-ntfsresize-guard"


class TestNtfsResizeGuard(unittest.TestCase):
    def _make_stub(self, d: Path, name: str, body: str) -> Path:
        p = d / name
        p.write_text(f"#!/bin/sh\n{body}\n")
        p.chmod(0o755)
        return p

    def _run(self, args, env_extra):
        env = os.environ.copy()
        env.update(env_extra)
        return subprocess.run(
            ["sh", str(GUARD), *args],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )

    def test_clean_resize_strips_force(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            log = d / "args.log"
            real = self._make_stub(d, "real-ntfsresize", f'printf "%s\\n" "$@" > "{log}"')
            nf = self._make_stub(d, "fake-ntfsfix", "echo 'NTFS volume version is 3.1.'; exit 0")
            dev = d / "fake-dev"
            dev.write_bytes(b"\x00" * 64)
            res = self._run(
                ["--no-progress-bar", "--force", str(dev), "--size", "123456789"],
                {
                    "TINEXUS_NTFSRESIZE_REAL": str(real),
                    "TINEXUS_NTFSFIX_BIN": str(nf),
                    "TINEXUS_BITLOCKER_CHECK": "1",
                },
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            got = log.read_text().splitlines()
            self.assertNotIn("--force", got)
            self.assertEqual(got, ["--no-progress-bar", str(dev), "--size", "123456789"])

    def test_double_force_stripped(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            log = d / "args.log"
            real = self._make_stub(d, "real-ntfsresize", f'printf "%s\\n" "$@" > "{log}"')
            nf = self._make_stub(d, "fake-ntfsfix", "echo 'NTFS volume version is 3.1.'; exit 0")
            dev = d / "fake-dev"
            dev.write_bytes(b"\x00" * 64)
            res = self._run(
                ["-ff", "-f", "--size", "500000", str(dev)],
                {
                    "TINEXUS_NTFSRESIZE_REAL": str(real),
                    "TINEXUS_NTFSFIX_BIN": str(nf),
                    "TINEXUS_BITLOCKER_CHECK": "1",
                },
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            got = log.read_text().splitlines()
            self.assertNotIn("-ff", got)
            self.assertNotIn("-f", got)

    def test_dirty_or_hibernated_ntfs_blocked(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            log = d / "args.log"
            real = self._make_stub(d, "real-ntfsresize", f'printf "%s\\n" "$@" > "{log}"')
            nf = self._make_stub(d, "fake-ntfsfix", "echo 'Windows is hibernated, refused to mount.'; exit 1")
            dev = d / "fake-dev"
            dev.write_bytes(b"\x00" * 64)
            res = self._run(
                ["--no-progress-bar", "--force", str(dev), "--size", "123456789"],
                {
                    "TINEXUS_NTFSRESIZE_REAL": str(real),
                    "TINEXUS_NTFSFIX_BIN": str(nf),
                    "TINEXUS_BITLOCKER_CHECK": "1",
                },
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("BLOCKED", res.stderr)
            self.assertFalse(log.exists(), "real ntfsresize must not run on dirty/hibernated NTFS")

    def test_bitlocker_magic_blocked(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            log = d / "args.log"
            real = self._make_stub(d, "real-ntfsresize", f'printf "%s\\n" "$@" > "{log}"')
            nf = self._make_stub(d, "fake-ntfsfix", "exit 0")
            dev = d / "fake-bitlocker"
            dev.write_bytes(b"\xeb\x58\x90-FVE-FS-" + b"\x00" * 32)
            res = self._run(
                ["--no-progress-bar", "--force", str(dev), "--size", "123456789"],
                {
                    "TINEXUS_NTFSRESIZE_REAL": str(real),
                    "TINEXUS_NTFSFIX_BIN": str(nf),
                    "TINEXUS_BITLOCKER_CHECK": "1",
                },
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("BitLocker", res.stderr)
            self.assertFalse(log.exists(), "real ntfsresize must not run on BitLocker")

    def test_readonly_info_passes_through(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            log = d / "args.log"
            real = self._make_stub(d, "real-ntfsresize", f'printf "%s\\n" "$@" > "{log}"')
            nf = self._make_stub(d, "fake-ntfsfix", "echo 'Windows is hibernated'; exit 1")
            dev = d / "fake-bitlocker"
            dev.write_bytes(b"\xeb\x58\x90-FVE-FS-" + b"\x00" * 32)
            res = self._run(
                ["--info", str(dev)],
                {
                    "TINEXUS_NTFSRESIZE_REAL": str(real),
                    "TINEXUS_NTFSFIX_BIN": str(nf),
                    "TINEXUS_BITLOCKER_CHECK": "1",
                },
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(log.read_text().splitlines(), ["--info", str(dev)])


if __name__ == "__main__":
    unittest.main()
