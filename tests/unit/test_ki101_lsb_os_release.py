#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-101: /etc/lsb-release is branded as Tinexus (keeping DISTRIB_CODENAME=resolute)
and both /etc/os-release and /etc/lsb-release use relative symlinks so host-side
os-prober resolves the target partition rather than the live ISO host."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[2]


def main() -> int:
    errors = []

    lsb_path = REPO / "data/branding/tinexus-lsb-release"
    if not lsb_path.is_file():
        print("FAIL: data/branding/tinexus-lsb-release missing", file=sys.stderr)
        return 1

    lsb_txt = lsb_path.read_text(encoding="utf-8")
    for required in (
        "DISTRIB_ID=Tinexus",
        "DISTRIB_CODENAME=resolute",
        'DISTRIB_DESCRIPTION="Tinexus OS ',
    ):
        if required not in lsb_txt:
            errors.append(f"tinexus-lsb-release missing {required!r}")

    for script_name in ("package_tinexus_debs.sh", "build_release_iso.sh", "update_system_iso.sh"):
        script = (REPO / "tools" / script_name).read_text(encoding="utf-8")
        if "ln -sf ../usr/lib/tinexus-os-release /etc/os-release" not in script:
            errors.append(f"{script_name}: /etc/os-release must use relative symlink ../usr/lib/tinexus-os-release")
        if "ln -sf /usr/lib/tinexus-os-release /etc/os-release" in script:
            errors.append(f"{script_name}: absolute /etc/os-release symlink still present")
        if "dpkg-divert --local --rename --divert /etc/lsb-release.distrib --add /etc/lsb-release" not in script:
            errors.append(f"{script_name}: missing /etc/lsb-release dpkg-divert setup")
        if "ln -sf ../usr/lib/tinexus-lsb-release /etc/lsb-release" not in script:
            errors.append(f"{script_name}: /etc/lsb-release must use relative symlink ../usr/lib/tinexus-lsb-release")

    # Isolated throwaway rootfs simulation (no sudo, never touches host /etc)
    if shutil.which("dpkg-divert"):
        tmp = Path(tempfile.mkdtemp(prefix="tinexus-ki101-"))
        try:
            admindir = tmp / "admindir"
            root = tmp / "root"
            (admindir / "info").mkdir(parents=True)
            (admindir / "updates").mkdir(parents=True)
            (admindir / "status").write_text("", encoding="utf-8")
            (admindir / "diversions").write_text("", encoding="utf-8")
            (root / "etc").mkdir(parents=True)
            (root / "usr/lib").mkdir(parents=True)
            (root / "usr/lib/os-release").write_text('PRETTY_NAME="Ubuntu 26.04.1 LTS"\nID=ubuntu\n', encoding="utf-8")
            (root / "etc/os-release").symlink_to("../usr/lib/os-release")
            (root / "etc/lsb-release").write_text(
                'DISTRIB_ID=Ubuntu\nDISTRIB_RELEASE=26.04\nDISTRIB_CODENAME=resolute\nDISTRIB_DESCRIPTION="Ubuntu 26.04.1 LTS"\n',
                encoding="utf-8",
            )
            os_rel = (REPO / "data/branding/tinexus-os-release").read_text(encoding="utf-8")
            (root / "usr/lib/tinexus-os-release").write_text(os_rel, encoding="utf-8")
            (root / "usr/lib/tinexus-lsb-release").write_text(lsb_txt, encoding="utf-8")

            for target in ("/etc/os-release", "/etc/lsb-release"):
                subprocess.run(
                    [
                        "dpkg-divert", f"--admindir={admindir}", f"--instdir={root}",
                        "--local", "--rename", "--divert", f"{target}.distrib",
                        "--add", target,
                    ],
                    check=True,
                    capture_output=True,
                )
            (root / "etc/os-release").symlink_to("../usr/lib/tinexus-os-release")
            (root / "etc/lsb-release").symlink_to("../usr/lib/tinexus-lsb-release")

            # Verify relative symlinks resolve strictly inside the throwaway root (os-prober style)
            resolved_os = (root / "etc/os-release").resolve()
            resolved_lsb = (root / "etc/lsb-release").resolve()
            if not str(resolved_os).startswith(str(root.resolve()) + "/"):
                errors.append(f"/etc/os-release escaped throwaway root: {resolved_os}")
            if not str(resolved_lsb).startswith(str(root.resolve()) + "/"):
                errors.append(f"/etc/lsb-release escaped throwaway root: {resolved_lsb}")
            if "ID=tinexus" not in (root / "etc/os-release").read_text(encoding="utf-8"):
                errors.append("resolved /etc/os-release missing ID=tinexus")
            if "DISTRIB_ID=Tinexus" not in (root / "etc/lsb-release").read_text(encoding="utf-8"):
                errors.append("resolved /etc/lsb-release missing DISTRIB_ID=Tinexus")
            if "DISTRIB_ID=Ubuntu" not in (root / "etc/lsb-release.distrib").read_text(encoding="utf-8"):
                errors.append("original /etc/lsb-release.distrib missing after divert")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print("PASS: test_ki101_lsb_os_release")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
