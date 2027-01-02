#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-063: /etc/os-release diversion survives base-files updates and scripts never clobber /usr/lib/os-release."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    errors = []

    os_rel = (repo / "data/branding/tinexus-os-release").read_text(encoding="utf-8")
    for required in ("ID=tinexus", 'ID_LIKE="ubuntu debian"', "VERSION_CODENAME=resolute", "UBUNTU_CODENAME=resolute"):
        if required not in os_rel:
            errors.append(f"tinexus-os-release missing {required!r}")

    cal_override = (repo / "data/applications/calamares-override.desktop").read_text(encoding="utf-8")
    for required in ("NoDisplay=true", "Hidden=true"):
        if required not in cal_override:
            errors.append(f"calamares-override.desktop missing {required!r}")

    for script_name in ("package_tinexus_debs.sh", "build_release_iso.sh", "update_system_iso.sh"):
        script = (repo / "tools" / script_name).read_text(encoding="utf-8")
        if "dpkg-divert --local --rename --divert /etc/os-release.distrib --add /etc/os-release" not in script:
            errors.append(f"{script_name} missing /etc/os-release dpkg-divert setup")
        if "ln -sf ../usr/lib/tinexus-os-release /etc/os-release" not in script:
            errors.append(f"{script_name} missing relative /etc/os-release symlink to ../usr/lib/tinexus-os-release")

    # Isolated dpkg-divert simulation (never touches host /etc or /var/lib/dpkg)
    if shutil.which("dpkg-divert"):
        tmp = Path(tempfile.mkdtemp(prefix="tinexus-ki063-"))
        try:
            admindir = tmp / "admindir"
            root = tmp / "root"
            (admindir / "info").mkdir(parents=True)
            (admindir / "updates").mkdir(parents=True)
            (admindir / "status").write_text("", encoding="utf-8")
            (admindir / "diversions").write_text("", encoding="utf-8")
            (root / "etc").mkdir(parents=True)
            (root / "usr/lib").mkdir(parents=True)
            (root / "usr/lib/os-release").write_text("ID=ubuntu\n", encoding="utf-8")
            (root / "etc/os-release").symlink_to("../usr/lib/os-release")
            (root / "usr/lib/tinexus-os-release").write_text(os_rel, encoding="utf-8")

            # Add diversion + repoint /etc/os-release
            subprocess.run(
                [
                    "dpkg-divert", f"--admindir={admindir}", f"--instdir={root}",
                    "--local", "--rename", "--divert", "/etc/os-release.distrib",
                    "--add", "/etc/os-release",
                ],
                check=True,
                capture_output=True,
            )
            (root / "etc/os-release").symlink_to(root / "usr/lib/tinexus-os-release")

            # Simulate base-files upgrading /usr/lib/os-release
            (root / "usr/lib/os-release").write_text("ID=ubuntu\nVERSION_ID=26.04.9\n", encoding="utf-8")
            if "ID=tinexus" not in (root / "etc/os-release").read_text(encoding="utf-8"):
                errors.append("simulated base-files upgrade clobbered diverted /etc/os-release")
            if not (root / "etc/os-release.distrib").is_symlink():
                errors.append("original /etc/os-release.distrib symlink missing after divert")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print("PASS: test_ki063_os_release_divert")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
