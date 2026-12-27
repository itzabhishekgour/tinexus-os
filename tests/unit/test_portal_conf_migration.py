#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify tinexus-compositor postinst removes only exact historical /etc/xdg copies
of tinexus-portals.conf using real dpkg in a throwaway root."""

import os
import re
import subprocess
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PKG_SCRIPT = REPO_ROOT / "tools" / "package_tinexus_debs.sh"
PORTALS_CONF = REPO_ROOT / "assets" / "portals" / "tinexus-portals.conf"

OLD_V1 = (
    "[preferred]\n"
    "default=wlr;gtk;\n"
    "org.freedesktop.impl.portal.ScreenCast=wlr\n"
    "org.freedesktop.impl.portal.Screenshot=wlr\n"
).encode()

OLD_V2 = (
    "[preferred]\n"
    "default=gtk;wlr;\n"
    "org.freedesktop.impl.portal.ScreenCast=wlr\n"
    "org.freedesktop.impl.portal.Screenshot=wlr\n"
    "org.freedesktop.impl.portal.Settings=gtk\n"
).encode()

EDITED = (
    "[preferred]\n"
    "default=gtk;wlr;\n"
    "org.freedesktop.impl.portal.FileChooser=gtk;\n"
    "org.freedesktop.impl.portal.ScreenCast=wlr\n"
    "org.freedesktop.impl.portal.Screenshot=wlr\n"
    "org.freedesktop.impl.portal.Settings=gtk\n"
).encode()


def extract_comp_postinst() -> str:
    text = PKG_SCRIPT.read_text(encoding="utf-8")
    # Locate the tinexus-compositor postinst block (first EOF_POSTINST after COMP_DIR)
    comp_idx = text.index('cat > "$COMP_DIR/DEBIAN/postinst"')
    m = re.search(
        r"cat > \"\$COMP_DIR/DEBIAN/postinst\" << 'EOF_POSTINST'\n(.*?)\nEOF_POSTINST",
        text[comp_idx:],
        re.DOTALL,
    )
    assert m, "Could not locate tinexus-compositor postinst in package_tinexus_debs.sh"
    return m.group(1) + "\n"


def build_deb(out_path: Path, version: str, portals_bytes: bytes, postinst: str | None):
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        (d / "DEBIAN").mkdir()
        (d / "usr/share/xdg-desktop-portal").mkdir(parents=True)
        (d / "usr/share/xdg-desktop-portal/tinexus-portals.conf").write_bytes(portals_bytes)
        (d / "DEBIAN/control").write_text(
            f"Package: tinexus-compositor\n"
            f"Version: {version}\n"
            f"Architecture: all\n"
            f"Maintainer: Test <test@example.invalid>\n"
            f"Description: Test package for portal config migration\n",
            encoding="utf-8",
        )
        if postinst is not None:
            pi = d / "DEBIAN/postinst"
            pi.write_text(postinst, encoding="utf-8")
            os.chmod(pi, 0o755)
        subprocess.run(
            ["dpkg-deb", "--root-owner-group", "--build", str(d), str(out_path)],
            check=True,
            capture_output=True,
        )


def make_root(base: Path) -> Path:
    root = base / "root"
    (root / "var/lib/dpkg/updates").mkdir(parents=True)
    (root / "var/lib/dpkg/info").mkdir(parents=True)
    (root / "var/lib/dpkg/triggers").mkdir(parents=True)
    (root / "var/lib/dpkg/status").touch()
    (root / "etc/xdg/xdg-desktop-portal").mkdir(parents=True)
    return root


def dpkg_install(root: Path, deb: Path, extra_args=()):
    subprocess.run(
        [
            "dpkg",
            f"--admindir={root / 'var/lib/dpkg'}",
            f"--instdir={root}",
            "--force-not-root",
            "--force-script-chrootless",
            "--log=/dev/null",
            *extra_args,
            "-i",
            str(deb),
        ],
        check=True,
        capture_output=True,
        text=True,
        env={**os.environ, "DPKG_ROOT": str(root)},
    )


def main():
    postinst = extract_comp_postinst()
    cur_bytes = PORTALS_CONF.read_bytes()

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        deb_v1 = tmp / "tinexus-compositor_1.0_all.deb"
        deb_v2 = tmp / "tinexus-compositor_2.0_all.deb"
        build_deb(deb_v1, "1.0", OLD_V2, None)
        build_deb(deb_v2, "2.0", cur_bytes, postinst)

        # Case 1: old shipped v1 -> removed on upgrade
        r1 = make_root(tmp / "c1")
        etc1 = r1 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
        etc1.write_bytes(OLD_V1)
        dpkg_install(r1, deb_v1)
        dpkg_install(r1, deb_v2)
        assert not etc1.exists(), "OLD_V1 should be removed by postinst"
        assert (r1 / "usr/share/xdg-desktop-portal/tinexus-portals.conf").read_bytes() == cur_bytes

        # Case 2: old shipped v2 -> removed on upgrade
        r2 = make_root(tmp / "c2")
        etc2 = r2 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
        etc2.write_bytes(OLD_V2)
        dpkg_install(r2, deb_v1)
        dpkg_install(r2, deb_v2)
        assert not etc2.exists(), "OLD_V2 should be removed by postinst"

        # Case 3: shipped v3 (current) copy in /etc/xdg -> removed on upgrade
        r3 = make_root(tmp / "c3")
        etc3 = r3 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
        etc3.write_bytes(cur_bytes)
        dpkg_install(r3, deb_v2)
        assert not etc3.exists(), "Exact copy of current shipped conf should be removed"

        # Case 4: admin-edited file -> preserved on upgrade AND downgrade
        r4 = make_root(tmp / "c4")
        etc4 = r4 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
        etc4.write_bytes(EDITED)
        dpkg_install(r4, deb_v1)
        dpkg_install(r4, deb_v2)
        assert etc4.read_bytes() == EDITED, "Edited /etc/xdg file must be preserved on upgrade"
        dpkg_install(r4, deb_v1, extra_args=["--force-downgrade"])
        assert etc4.read_bytes() == EDITED, "Edited /etc/xdg file must be preserved on downgrade"
        assert (r4 / "usr/share/xdg-desktop-portal/tinexus-portals.conf").read_bytes() == OLD_V2

        # Case 5: symlink -> preserved
        r5 = make_root(tmp / "c5")
        target = r5 / "etc/xdg/xdg-desktop-portal/custom.conf"
        target.write_bytes(OLD_V2)
        etc5 = r5 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
        etc5.symlink_to(target)
        dpkg_install(r5, deb_v2)
        assert etc5.is_symlink(), "Symlink must be preserved"

        # Case 6: no file -> clean install + downgrade
        r6 = make_root(tmp / "c6")
        dpkg_install(r6, deb_v2)
        assert not (r6 / "etc/xdg/xdg-desktop-portal/tinexus-portals.conf").exists()
        assert (r6 / "usr/share/xdg-desktop-portal/tinexus-portals.conf").read_bytes() == cur_bytes
        dpkg_install(r6, deb_v1, extra_args=["--force-downgrade"])
        assert (r6 / "usr/share/xdg-desktop-portal/tinexus-portals.conf").read_bytes() == OLD_V2

    print("PASS: all 6 dpkg portal config migration cases (v1/v2/v3/edited/symlink/absent + downgrade)")


if __name__ == "__main__":
    main()
