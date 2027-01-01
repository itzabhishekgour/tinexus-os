#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-100: tinexus-splash and tinexus-comp agree on splash PID paths."""

from pathlib import Path


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    splash_src = (repo / "src/splash/main.cpp").read_text(encoding="utf-8")
    comp_src = (repo / "src/comp/backend/wlroots_splash.cpp").read_text(encoding="utf-8")

    # Root/initramfs (no XDG_RUNTIME_DIR) writes /run/tinexus-splash/splash.pid before falling back to RuntimePaths.
    root_idx = splash_src.find('if (::geteuid() == 0 && (!xdg || *xdg == \'\\0\')')
    sub_idx = splash_src.find('RuntimePaths::ensure_secure_subdir("splash")')
    assert root_idx != -1 and sub_idx != -1 and root_idx < sub_idx, (
        "src/splash/main.cpp must prioritize /run/tinexus-splash/splash.pid for root without XDG_RUNTIME_DIR"
    )
    assert '"/run/tinexus-splash/splash.pid"' in splash_src, "missing /run/tinexus-splash/splash.pid writer path"

    # Compositor checks both user runtime splash.pid and system /run/tinexus-splash/splash.pid.
    assert '"/splash/splash.pid"' in comp_src, "compositor missing user runtime /splash/splash.pid lookup"
    assert '"/run/tinexus-splash/splash.pid"' in comp_src, "compositor missing /run/tinexus-splash/splash.pid lookup"
    assert '"/run/tinexus-splash.pid"' in comp_src, "compositor missing legacy /run/tinexus-splash.pid lookup"

    print("PASS: test_ki100_splash_pid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
