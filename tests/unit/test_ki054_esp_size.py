#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-054: all ISO builder scripts create <= 16 MiB UEFI ESP images so
El Torito's 16-bit sector-count field (Ldsiz) never overflows to 0."""

from pathlib import Path
import re
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]


def main() -> int:
    errors = []
    esp_pattern = re.compile(r"(?:\$ESP_IMG|esp(?:_update)?\.img).*?bs=1M\s+count=(\d+)")
    checked = 0
    for script_name in ("build_release_iso.sh", "update_system_iso.sh"):
        script_path = REPO / "tools" / script_name
        text = script_path.read_text(encoding="utf-8")
        matches = esp_pattern.findall(text)
        if not matches:
            errors.append(f"{script_name}: could not find ESP dd bs=1M count=N line")
            continue
        for m in matches:
            checked += 1
            count = int(m)
            if count > 16 or count <= 0:
                errors.append(
                    f"{script_name}: ESP size {count} MiB overflows or invalidates El Torito 16-bit Ldsiz (must be 1..16 MiB)"
                )
        if shutil.which("bash"):
            r = subprocess.run(["bash", "-n", str(script_path)], capture_output=True, text=True)
            if r.returncode != 0:
                errors.append(f"{script_name}: bash -n failed: {r.stderr}")

    if checked < 2:
        errors.append(f"Expected to check >= 2 ESP dd lines, checked {checked}")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print(f"PASS: test_ki054_esp_size ({checked} ESP image definitions <= 16 MiB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
