#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-094: 75-tinexus-drm-probe.rules guards the callout with TEST== so
early initramfs does not log missing-binary warnings before pivot_root."""

from pathlib import Path
import shutil
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parents[2]
RULE_FILE = REPO_ROOT / "data" / "udev" / "75-tinexus-drm-probe.rules"


def main() -> int:
    text = RULE_FILE.read_text(encoding="utf-8")
    active_lines = [
        line.strip()
        for line in text.splitlines()
        if line.strip() and not line.strip().startswith("#")
    ]
    if not active_lines:
        print("FAIL: no active rules in 75-tinexus-drm-probe.rules", file=sys.stderr)
        return 1

    for line in active_lines:
        if 'RUN+="/usr/bin/tinexus-hardware-probe"' in line:
            test_idx = line.find('TEST=="/usr/bin/tinexus-hardware-probe"')
            run_idx = line.find('RUN+="/usr/bin/tinexus-hardware-probe"')
            if test_idx < 0 or test_idx > run_idx:
                print(
                    f"FAIL: missing TEST==\"/usr/bin/tinexus-hardware-probe\" guard before RUN+= in: {line}",
                    file=sys.stderr,
                )
                return 1

    if shutil.which("udevadm"):
        r = subprocess.run(
            ["udevadm", "verify", str(RULE_FILE)],
            capture_output=True,
            text=True,
            check=False,
        )
        if r.returncode != 0:
            print(f"FAIL: udevadm verify failed:\n{r.stdout}{r.stderr}", file=sys.stderr)
            return 1

    print("PASS: test_ki094_udev_probe")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
