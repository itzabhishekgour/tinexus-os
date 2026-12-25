#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Unit tests for tools/tinexus-rtc-policy (no root / no real disks touched)."""
import os
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT = REPO_ROOT / "tools" / "tinexus-rtc-policy"


class TestRtcPolicy(unittest.TestCase):
    def _make_fake_hwclock(self, tmpdir: Path):
        log_path = tmpdir / "hwclock.log"
        hw = tmpdir / "fake-hwclock"
        hw.write_text(f"#!/bin/sh\necho \"$@\" >> '{log_path}'\n")
        hw.chmod(hw.stat().st_mode | stat.S_IEXEC)
        return hw, log_path

    def _run(self, args, env_extra):
        env = os.environ.copy()
        env.update(env_extra)
        return subprocess.run(
            ["sh", str(SCRIPT), *args],
            env=env,
            capture_output=True,
            text=True,
            check=True,
        )

    def test_live_with_windows_never_writes_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            (esp / "EFI/Microsoft/Boot").mkdir(parents=True)
            (esp / "EFI/Microsoft/Boot/bootmgfw.efi").write_bytes(b"fake")
            hw, log = self._make_fake_hwclock(d)
            adj = d / "adjtime"
            res = self._run(
                ["--mode", "live"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_ADJTIME_PATH": str(adj),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "1",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertIn("LOCAL", res.stdout)
            self.assertFalse(log.exists(), "live mode must never invoke hwclock")
            self.assertFalse(adj.exists(), "live mode must not overwrite /etc/adjtime")

    def test_live_without_windows_never_writes_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            esp.mkdir()
            hw, log = self._make_fake_hwclock(d)
            res = self._run(
                ["--mode", "live"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "1",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertIn("UTC", res.stdout)
            self.assertFalse(log.exists(), "live mode must never invoke hwclock")

    def test_install_windows_unsynced_sets_local_no_hwclock(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            (esp / "efi/microsoft/boot").mkdir(parents=True)
            (esp / "efi/microsoft/boot/BOOTMGFW.EFI").write_bytes(b"fake")
            hw, log = self._make_fake_hwclock(d)
            adj = d / "adjtime"
            self._run(
                ["--mode", "install"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_ADJTIME_PATH": str(adj),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "0",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nLOCAL\n")
            self.assertFalse(log.exists(), "must not write RTC when not NTP-synced")

    def test_install_windows_synced_writes_local_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            (esp / "EFI/Microsoft/Boot").mkdir(parents=True)
            (esp / "EFI/Microsoft/Boot/bootmgfw.efi").write_bytes(b"fake")
            hw, log = self._make_fake_hwclock(d)
            adj = d / "adjtime"
            self._run(
                ["--mode", "install"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_ADJTIME_PATH": str(adj),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "1",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nLOCAL\n")
            self.assertEqual(log.read_text().strip(), "--systohc --local")

    def test_install_no_windows_unsynced_sets_utc_no_hwclock(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            esp.mkdir()
            hw, log = self._make_fake_hwclock(d)
            adj = d / "adjtime"
            self._run(
                ["--mode", "install"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_ADJTIME_PATH": str(adj),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "0",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nUTC\n")
            self.assertFalse(log.exists(), "must not write RTC when not NTP-synced")

    def test_install_no_windows_synced_writes_utc_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            esp.mkdir()
            hw, log = self._make_fake_hwclock(d)
            adj = d / "adjtime"
            self._run(
                ["--mode", "install"],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_ADJTIME_PATH": str(adj),
                    "TINEXUS_RTC_FAKE_NTP_SYNCED": "1",
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nUTC\n")
            self.assertEqual(log.read_text().strip(), "--systohc --utc")

    def _make_fake_chronyc(self, tmpdir: Path, body: str):
        ch = tmpdir / "fake-chronyc"
        ch.write_text(f"#!/bin/sh\n{body}\n")
        ch.chmod(ch.stat().st_mode | stat.S_IEXEC)
        return ch

    def test_chrony_csv_synced_writes_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            (esp / "EFI/Microsoft/Boot").mkdir(parents=True)
            (esp / "EFI/Microsoft/Boot/bootmgfw.efi").write_bytes(b"fake")
            hw, log = self._make_fake_hwclock(d)
            ch = self._make_fake_chronyc(
                d,
                'echo "B97DBE7B,185.125.190.123,3,1798185747.216527235,0.0005,-0.0003,0.0003,7.9,212.7,18.9,0.2,0.008,1.1,Normal"',
            )
            adj = d / "adjtime"
            self._run(
                ["--mode", "install", "--adjtime", str(adj)],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_CHRONYC_BIN": str(ch),
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nLOCAL\n")
            self.assertEqual(log.read_text().strip(), "--systohc --local")

    def test_chrony_csv_unsynced_does_not_write_rtc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            esp.mkdir()
            hw, log = self._make_fake_hwclock(d)
            ch = self._make_fake_chronyc(
                d,
                'echo "00000000,,0,0.000000000,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,Not synchronised"',
            )
            adj = d / "adjtime"
            self._run(
                ["--mode", "install", "--adjtime", str(adj)],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_CHRONYC_BIN": str(ch),
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nUTC\n")
            self.assertFalse(log.exists(), "unsynced chrony CSV must not invoke hwclock")

    def test_chrony_loopback_fallback_when_socket_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            esp = d / "esp"
            esp.mkdir()
            hw, log = self._make_fake_hwclock(d)
            ch = self._make_fake_chronyc(
                d,
                'if [ "$1" = "-c" ] && [ "$2" = "-h" ]; then\n'
                '  echo "B97DBE7B,185.125.190.123,3,1798185747.216527235,0.0005,-0.0003,0.0003,7.9,212.7,18.9,0.2,0.008,1.1,Normal"\n'
                '  exit 0\n'
                'fi\n'
                'exit 1',
            )
            adj = d / "adjtime"
            self._run(
                ["--mode", "install", "--adjtime", str(adj)],
                {
                    "TINEXUS_RTC_ESP_SCAN_DIR": str(esp),
                    "TINEXUS_RTC_CHRONYC_BIN": str(ch),
                    "TINEXUS_RTC_HWCLOCK_BIN": str(hw),
                },
            )
            self.assertEqual(adj.read_text(), "0.0 0 0.0\n0\nUTC\n")
            self.assertEqual(log.read_text().strip(), "--systohc --utc")


if __name__ == "__main__":
    unittest.main()
