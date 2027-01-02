#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Regression test (KI-082): ensure tinexus-session lets D-Bus/systemd own portals."""

import os
import re
import sys


def main() -> int:
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    session_cpp = os.path.join(repo, "src", "session", "main.cpp")
    with open(session_cpp, encoding="utf-8") as f:
        src = f.read()

    manual_launches = re.findall(r'launch_bg_if_absent\("xdg-desktop-portal[^"]*"', src)
    if manual_launches:
        print(f"FAIL: manual xdg-desktop-portal launches still present: {manual_launches}", file=sys.stderr)
        return 1

    if "dbus-update-activation-environment" not in src:
        print("FAIL: dbus-update-activation-environment missing from src/session/main.cpp", file=sys.stderr)
        return 1

    if 'launch_bg_if_absent("tinexus-polkit-agent"' not in src:
        print("FAIL: tinexus-polkit-agent launch unexpectedly removed", file=sys.stderr)
        return 1

    services = {
        "/usr/share/dbus-1/services/org.freedesktop.portal.Desktop.service": "org.freedesktop.portal.Desktop",
        "/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.gtk.service": "org.freedesktop.impl.portal.desktop.gtk",
        "/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.wlr.service": "org.freedesktop.impl.portal.desktop.wlr",
    }
    for path, expected_name in services.items():
        if not os.path.exists(path):
            print(f"FAIL: missing D-Bus portal activation file: {path}", file=sys.stderr)
            return 1
        with open(path, encoding="utf-8") as f:
            body = f.read()
        if f"Name={expected_name}" not in body:
            print(f"FAIL: {path} missing Name={expected_name}", file=sys.stderr)
            return 1

    print("PASS: KI-082 session delegates xdg-desktop-portal startup to D-Bus/systemd activation")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
