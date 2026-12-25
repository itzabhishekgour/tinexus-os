#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Unit tests for tools/tinexus-installer-preflight (no root / no real disks touched)."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT = REPO_ROOT / "tools" / "tinexus-installer-preflight"


class TestInstallerPreflight(unittest.TestCase):
    def _run(self, args, env_extra):
        env = os.environ.copy()
        env.update(env_extra)
        return subprocess.run(
            ["sh", str(SCRIPT), *args],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )

    def test_missing_squashfs_fails(self):
        with tempfile.TemporaryDirectory() as td:
            res = self._run(
                ["--mode", "squashfs"],
                {"TINEXUS_PREFLIGHT_SQUASHFS": str(Path(td) / "missing.squashfs")},
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("not found", res.stderr)

    def test_empty_squashfs_fails(self):
        with tempfile.TemporaryDirectory() as td:
            f = Path(td) / "empty.squashfs"
            f.write_bytes(b"")
            res = self._run(
                ["--mode", "squashfs"],
                {"TINEXUS_PREFLIGHT_SQUASHFS": str(f)},
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("empty", res.stderr)

    def test_valid_file_passes_when_skip_header(self):
        with tempfile.TemporaryDirectory() as td:
            f = Path(td) / "ok.squashfs"
            f.write_bytes(b"hsqs-fake")
            res = self._run(
                ["--mode", "squashfs"],
                {
                    "TINEXUS_PREFLIGHT_SQUASHFS": str(f),
                    "TINEXUS_PREFLIGHT_SKIP_UNSQUASHFS": "1",
                },
            )
            self.assertEqual(res.returncode, 0)
            self.assertIn("OK:", res.stdout)

    def test_corrupt_header_fails_if_unsquashfs_present(self):
        if subprocess.run(["which", "unsquashfs"], capture_output=True).returncode != 0:
            self.skipTest("unsquashfs not installed in host test env")
        with tempfile.TemporaryDirectory() as td:
            f = Path(td) / "bad.squashfs"
            f.write_bytes(b"not-a-squashfs-file")
            res = self._run(
                ["--mode", "squashfs"],
                {"TINEXUS_PREFLIGHT_SQUASHFS": str(f)},
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("header validation", res.stderr)

    def test_windows_check_bitlocker_warns(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            lsblk = d / "lsblk.txt"
            lsblk.write_text("/dev/nvme0n1p3 BitLocker ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 200G\n")
            res = self._run(
                ["--mode", "windows-check"],
                {
                    "TINEXUS_PREFLIGHT_LSBLK_FILE": str(lsblk),
                    "TINEXUS_PREFLIGHT_BITLOCKER_CHECK": "0",
                },
            )
            self.assertEqual(res.returncode, 10)
            self.assertIn("BitLocker", res.stdout)

    def test_windows_check_dirty_ntfs_warns(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            lsblk = d / "lsblk.txt"
            lsblk.write_text("/dev/sda3 ntfs ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 200G\n")
            ntfsfix = d / "fake-ntfsfix"
            ntfsfix.write_text("#!/bin/sh\necho 'Windows is hibernated, refused to mount.'\n")
            ntfsfix.chmod(0o755)
            res = self._run(
                ["--mode", "windows-check"],
                {
                    "TINEXUS_PREFLIGHT_LSBLK_FILE": str(lsblk),
                    "TINEXUS_PREFLIGHT_NTFSFIX_BIN": str(ntfsfix),
                    "TINEXUS_PREFLIGHT_BITLOCKER_CHECK": "0",
                },
            )
            self.assertEqual(res.returncode, 10)
            self.assertIn("dirty or hibernated", res.stdout)

    def test_windows_check_clean_ntfs_passes(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            lsblk = d / "lsblk.txt"
            lsblk.write_text("/dev/sda3 ntfs ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 200G\n")
            ntfsfix = d / "fake-ntfsfix"
            ntfsfix.write_text("#!/bin/sh\necho 'NTFS volume version is 3.1.'\nexit 0\n")
            ntfsfix.chmod(0o755)
            res = self._run(
                ["--mode", "windows-check"],
                {
                    "TINEXUS_PREFLIGHT_LSBLK_FILE": str(lsblk),
                    "TINEXUS_PREFLIGHT_NTFSFIX_BIN": str(ntfsfix),
                    "TINEXUS_PREFLIGHT_BITLOCKER_CHECK": "0",
                },
            )
            self.assertEqual(res.returncode, 0)
            self.assertEqual(res.stdout.strip(), "")


if __name__ == "__main__":
    unittest.main()
