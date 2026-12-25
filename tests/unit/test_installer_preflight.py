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


if __name__ == "__main__":
    unittest.main()
