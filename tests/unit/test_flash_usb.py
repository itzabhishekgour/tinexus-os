#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
import ast
import importlib.util
from pathlib import Path
import unittest


REPO_ROOT = Path(__file__).resolve().parents[2]
FLASH_USB_PATH = REPO_ROOT / "tools" / "flash_usb.py"


def load_flash_usb():
    spec = importlib.util.spec_from_file_location("flash_usb", FLASH_USB_PATH)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


class TestFlashUsbSecurity(unittest.TestCase):
    def test_no_shell_true_in_ast(self):
        source = FLASH_USB_PATH.read_text(encoding="utf-8")
        tree = ast.parse(source, filename=str(FLASH_USB_PATH))
        for node in ast.walk(tree):
            if isinstance(node, ast.Call):
                for kw in node.keywords:
                    if kw.arg == "shell":
                        self.assertIsInstance(kw.value, ast.Constant)
                        self.assertIs(kw.value.value, False, "subprocess shell=True is forbidden")

    def test_argv_builders_and_disk_validation(self):
        mod = load_flash_usb()
        info_cmd = mod.build_disk_info_cmd(1)
        self.assertIsInstance(info_cmd, list)
        self.assertEqual(info_cmd[:3], ["powershell", "-NoProfile", "-Command"])
        self.assertIn("Get-Disk -Number 1", info_cmd[3])

        dismount_cmd = mod.build_dismount_cmd(2)
        self.assertIsInstance(dismount_cmd, list)
        self.assertIn("Get-Partition -DiskNumber 2", dismount_cmd[3])

        rescan_cmd = mod.build_rescan_cmd(1)
        self.assertIsInstance(rescan_cmd, list)
        self.assertIn("Get-Disk -Number 1", rescan_cmd[3])

        for bad in (-1, True, "1; calc.exe", "1 | whoami", "1\nRemove-Item"):
            with self.assertRaises(ValueError):
                mod.build_disk_info_cmd(bad)
            with self.assertRaises(ValueError):
                mod.build_dismount_cmd(bad)
            with self.assertRaises(ValueError):
                mod.build_rescan_cmd(bad)


if __name__ == "__main__":
    unittest.main(verbosity=2)
