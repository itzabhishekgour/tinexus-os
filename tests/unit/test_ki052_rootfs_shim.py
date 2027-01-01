#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify KI-052: resolve_rootfs_file() follows rootfs symlinks safely inside rootfs."""

import os
import re
import subprocess
import tempfile
from pathlib import Path


def extract_function(script_text: str, name: str) -> str:
    m = re.search(rf"(?ms)^{re.escape(name)}\(\)\s*\{{.*?^\}}", script_text)
    assert m, f"function {name}() not found in tools/build_release_iso.sh"
    return m.group(0)


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    script_text = (repo / "tools/build_release_iso.sh").read_text(encoding="utf-8")
    func_src = extract_function(script_text, "resolve_rootfs_file")

    with tempfile.TemporaryDirectory(prefix="tx-ki052-") as td:
        rootfs = Path(td) / "rootfs"
        (rootfs / "usr/lib/shim").mkdir(parents=True)
        (rootfs / "usr/lib/grub/x86_64-efi-signed").mkdir(parents=True)
        (rootfs / "etc/alternatives").mkdir(parents=True)

        # Real dualsigned shim inside fake rootfs
        real_shim = rootfs / "usr/lib/shim/shimx64.efi.dualsigned"
        real_shim.write_bytes(b"FAKE-SIGNED-SHIM")
        # Chained absolute symlink -> relative symlink (would fail on host with [ -f ])
        alt_link = rootfs / "etc/alternatives/tinexus-test-shim.efi.signed"
        os.symlink("../../usr/lib/shim/shimx64.efi.dualsigned", alt_link)
        shim_link = rootfs / "usr/lib/shim/shimx64.efi.signed"
        os.symlink("/etc/alternatives/tinexus-test-shim.efi.signed", shim_link)

        # Symlink escape attempt pointing to host /etc/passwd must stay inside rootfs (and fail if absent)
        escape_link = rootfs / "usr/lib/shim/escape.efi"
        os.symlink("/etc/passwd", escape_link)

        # Symlink loop must terminate cleanly with nonzero status
        loop_a = rootfs / "usr/lib/shim/loop_a"
        loop_b = rootfs / "usr/lib/shim/loop_b"
        os.symlink("/usr/lib/shim/loop_b", loop_a)
        os.symlink("/usr/lib/shim/loop_a", loop_b)

        def run_resolve(rel: str) -> subprocess.CompletedProcess:
            return subprocess.run(
                ["bash", "-c", f"{func_src}\nresolve_rootfs_file \"$1\" \"$2\"", "_", str(rootfs), rel],
                capture_output=True, text=True,
            )

        r_ok = run_resolve("/usr/lib/shim/shimx64.efi.signed")
        assert r_ok.returncode == 0, f"expected success, got {r_ok.returncode}: {r_ok.stderr}"
        assert r_ok.stdout.strip() == str(real_shim), f"expected {real_shim}, got {r_ok.stdout.strip()!r}"

        r_esc = run_resolve("/usr/lib/shim/escape.efi")
        assert r_esc.returncode != 0, f"expected escape symlink to fail inside rootfs, got {r_esc.stdout!r}"

        r_loop = run_resolve("/usr/lib/shim/loop_a")
        assert r_loop.returncode != 0, "expected symlink loop to return nonzero"

    # Confirm build_grub_efi_x64 actually uses resolve_rootfs_file (not bare [ -f "$shim_cand" ])
    build_fn = extract_function(script_text, "build_grub_efi_x64")
    assert 'resolve_rootfs_file "$ROOTFS_DIR" "/usr/lib/shim/shimx64.efi.signed"' in build_fn
    assert 'resolve_rootfs_file "$ROOTFS_DIR" "/usr/lib/grub/x86_64-efi-signed/grubx64.efi.signed"' in build_fn

    print("PASS: test_ki052_rootfs_shim")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
