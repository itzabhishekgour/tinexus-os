#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify TINEXUS_APT_SUITE is mandatory (no default) in packaging and ISO scripts."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def run_script(script: Path, env_overrides: dict, extra_args=None) -> subprocess.CompletedProcess:
    env = os.environ.copy()
    env.pop("TINEXUS_APT_SUITE", None)
    env.pop("ENABLE_TINEXUS_APT", None)
    env.update(env_overrides)
    cmd = ["bash", str(script)]
    if extra_args:
        cmd.extend(extra_args)
    return subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=15)


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    pkg_script = repo / "tools/package_tinexus_debs.sh"
    iso_script = repo / "tools/build_release_iso.sh"
    errors = []

    for script in (pkg_script, iso_script):
        text = script.read_text(encoding="utf-8")
        for line in text.splitlines():
            if "${TINEXUS_APT_SUITE:-" in line and "${TINEXUS_APT_SUITE:-}" not in line:
                errors.append(f"{script.name} contains a default fallback for TINEXUS_APT_SUITE: {line.strip()}")

        base_env = {"ENABLE_TINEXUS_APT": "0"} if script == iso_script else {}

        # 1. Unset -> must fail immediately with TINEXUS_APT_SUITE message
        r = run_script(script, base_env)
        if r.returncode == 0 or "TINEXUS_APT_SUITE" not in (r.stdout + r.stderr):
            errors.append(f"{script.name} (suite unset): expected failure mentioning TINEXUS_APT_SUITE, got rc={r.returncode}: {r.stdout!r} {r.stderr!r}")

        # 2. Empty -> must fail
        r = run_script(script, {**base_env, "TINEXUS_APT_SUITE": ""})
        if r.returncode == 0 or "TINEXUS_APT_SUITE" not in (r.stdout + r.stderr):
            errors.append(f"{script.name} (suite empty): expected failure mentioning TINEXUS_APT_SUITE, got rc={r.returncode}: {r.stdout!r} {r.stderr!r}")

        # 3. Invalid -> must fail
        r = run_script(script, {**base_env, "TINEXUS_APT_SUITE": "nightly"})
        if r.returncode == 0 or "TINEXUS_APT_SUITE" not in (r.stdout + r.stderr):
            errors.append(f"{script.name} (suite invalid): expected failure mentioning TINEXUS_APT_SUITE, got rc={r.returncode}: {r.stdout!r} {r.stderr!r}")

    # 3b. ENABLE_TINEXUS_APT must be explicitly '0' or '1' (no default) in build_release_iso.sh
    iso_text = iso_script.read_text(encoding="utf-8")
    for line in iso_text.splitlines():
        if "${ENABLE_TINEXUS_APT:-" in line and "${ENABLE_TINEXUS_APT:-}" not in line:
            errors.append(f"{iso_script.name} contains a default fallback for ENABLE_TINEXUS_APT: {line.strip()}")
    for label, val in (("unset", None), ("empty", ""), ("yes", "yes"), ("2", "2")):
        env = {"TINEXUS_APT_SUITE": "testing"}
        if val is not None:
            env["ENABLE_TINEXUS_APT"] = val
        r = run_script(iso_script, env)
        if r.returncode == 0 or "ENABLE_TINEXUS_APT" not in (r.stdout + r.stderr):
            errors.append(f"{iso_script.name} (ENABLE_TINEXUS_APT {label}): expected failure mentioning ENABLE_TINEXUS_APT, got rc={r.returncode}: {r.stdout!r} {r.stderr!r}")

    # 4. Valid values ('testing' and 'stable') must pass the suite gate in package_tinexus_debs.sh
    with tempfile.TemporaryDirectory(prefix="tx-apt-suite-") as td:
        for suite in ("testing", "stable"):
            r = run_script(pkg_script, {
                "TINEXUS_APT_SUITE": suite,
                "BUILD_FIRST": "1",
                "BUILD_DIR": td,
            })
            out = r.stdout + r.stderr
            if "TINEXUS_APT_SUITE" in out:
                errors.append(f"package_tinexus_debs.sh (suite={suite}): unexpectedly rejected valid suite: {out!r}")
            if "CMakeCache.txt" not in out:
                errors.append(f"package_tinexus_debs.sh (suite={suite}): did not reach BUILD_DIR check: rc={r.returncode} {out!r}")

    # 5. Confirm coredump drop-in is shipped in /usr/lib/systemd/coredump.conf.d (not /etc conffile)
    pkg_text = pkg_script.read_text(encoding="utf-8")
    if "/usr/lib/systemd/coredump.conf.d/90-tinexus.conf" not in pkg_text:
        errors.append("package_tinexus_debs.sh does not install 90-tinexus.conf under /usr/lib/systemd/coredump.conf.d/")
    if "/etc/systemd/coredump.conf.d/90-tinexus.conf" in pkg_text:
        errors.append("package_tinexus_debs.sh still references /etc/systemd/coredump.conf.d/90-tinexus.conf")

    # 6. Confirm live-reloadable GTK3 themes (Tinexus-Dark / Tinexus-Light) are staged
    for required in ("Tinexus-Dark", "Tinexus-Light", "gtk-contained-dark.css", "gtk-contained.css"):
        if required not in pkg_text:
            errors.append(f"package_tinexus_debs.sh missing GTK3 live theme entry: {required}")
    gtk3_ini = (repo / "data/gtk/gtk-3.0/settings.ini").read_text(encoding="utf-8")
    if "gtk-theme-name=Tinexus-Dark" not in gtk3_ini:
        errors.append("data/gtk/gtk-3.0/settings.ini must default gtk-theme-name to Tinexus-Dark")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print("PASS: test_apt_suite_required")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
