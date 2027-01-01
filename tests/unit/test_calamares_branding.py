#!/usr/bin/env python3
"""Regression checks for Calamares branding, QML navigation, ISO ESP stubs, and polkit Provides."""
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

import yaml

REPO_ROOT = Path(__file__).resolve().parents[2]
BRAND_DIR = REPO_ROOT / "data" / "calamares" / "branding" / "tinexus"
WELCOME_CONF = REPO_ROOT / "data" / "calamares" / "modules" / "welcome.conf"
ISO_SCRIPT = REPO_ROOT / "tools" / "build_release_iso.sh"
DEB_SCRIPT = REPO_ROOT / "tools" / "package_tinexus_debs.sh"


def fail(msg: str) -> None:
    print(f"FAIL: {msg}", file=sys.stderr)
    sys.exit(1)


def main() -> None:
    # 1. calamares-navigation.qml must import io.calamares.ui 1.0 (ViewManager)
    nav_qml = (BRAND_DIR / "calamares-navigation.qml").read_text(encoding="utf-8")
    if not re.search(r"^\s*import\s+io\.calamares\.ui\s+1\.0\b", nav_qml, re.MULTILINE):
        fail("calamares-navigation.qml missing 'import io.calamares.ui 1.0' (ViewManager undefined)")
    if not re.search(r"^\s*import\s+io\.calamares\.core\s+1\.0\b", nav_qml, re.MULTILINE):
        fail("calamares-navigation.qml missing 'import io.calamares.core 1.0'")

    # 2. Branding descriptors & welcome.conf YAML validity
    for desc in sorted(BRAND_DIR.glob("branding*.desc")):
        data = yaml.safe_load(desc.read_text(encoding="utf-8"))
        for key, expected in (("sidebar", "none"), ("navigation", "qml"), ("slideshow", "show.qml")):
            if data.get(key) != expected:
                fail(f"{desc.name}: expected {key}={expected!r}, got {data.get(key)!r}")

    welcome = yaml.safe_load(WELCOME_CONF.read_text(encoding="utf-8"))
    lang_icon = welcome.get("languageIcon", "")
    if not lang_icon.startswith("/etc/calamares/branding/tinexus/"):
        fail(f"welcome.conf languageIcon unexpected: {lang_icon!r}")
    if not (BRAND_DIR / os.path.basename(lang_icon)).is_file():
        fail(f"welcome.conf languageIcon file missing in repo: {os.path.basename(lang_icon)}")

    # 3. SVGs must parse cleanly
    for svg in sorted(BRAND_DIR.glob("*.svg")):
        ET.parse(svg)

    # 4. No stale blue-cast palette hexes left in data/calamares/
    stale_re = re.compile(r"(13131a|141420|1e1e2a|6b8cef|f0f0f8|6befac|efc86b)", re.IGNORECASE)
    for path in sorted((REPO_ROOT / "data" / "calamares").rglob("*")):
        if path.is_file() and path.suffix in {".qss", ".qml", ".js", ".desc", ".conf"}:
            m = stale_re.search(path.read_text(encoding="utf-8"))
            if m:
                fail(f"stale color {m.group(0)} found in {path.relative_to(REPO_ROOT)}")

    # 5. ISO script must stage & validate signed GRUB search stubs in esp.img
    iso_text = ISO_SCRIPT.read_text(encoding="utf-8")
    for needle in ("::/EFI/ubuntu/grub.cfg", "::/EFI/BOOT/grub.cfg", "$ISO_TREE/EFI/ubuntu/grub.cfg"):
        if needle not in iso_text:
            fail(f"tools/build_release_iso.sh missing {needle!r}")

    # 6. tinexus-desktop must declare Provides: polkit-1-auth-agent
    deb_text = DEB_SCRIPT.read_text(encoding="utf-8")
    if "Provides: polkit-1-auth-agent" not in deb_text:
        fail("tools/package_tinexus_debs.sh missing 'Provides: polkit-1-auth-agent'")

    # 7. QComboBox dropdown popup must use compact list mode and style selected items
    dark_qss = (BRAND_DIR / "stylesheet-dark.qss").read_text(encoding="utf-8")
    if "QComboBox QAbstractItemView::item:selected" not in dark_qss:
        fail("stylesheet-dark.qss missing QComboBox QAbstractItemView::item:selected rule")
    if "combobox-popup: 0" not in dark_qss:
        fail("stylesheet-dark.qss missing 'combobox-popup: 0' (removes white QComboBoxPrivateScroller bars)")

    # 8. Real calamares -D6 smoke test (if calamares binary & qml dir exist)
    calamares_bin = shutil.which("calamares")
    if calamares_bin and Path("/usr/share/calamares/qml").is_dir():
        with tempfile.TemporaryDirectory(prefix="tnx-cal-test-") as td:
            tmp = Path(td)
            brand_dst = tmp / "branding" / "tinexus"
            mod_dst = tmp / "modules"
            brand_dst.parent.mkdir(parents=True)
            mod_dst.mkdir(parents=True)
            shutil.copytree(BRAND_DIR, brand_dst)
            for conf in glob.glob(str(REPO_ROOT / "data" / "calamares" / "modules" / "*.conf")):
                shutil.copy2(conf, mod_dst / os.path.basename(conf))
            os.symlink("/usr/share/calamares/qml", tmp / "qml")

            # Rewrite /etc/calamares/branding/tinexus/ to tmp for isolated offscreen test
            for f in (mod_dst / "welcome.conf", brand_dst / "stylesheet.qss"):
                f.write_text(
                    f.read_text(encoding="utf-8").replace(
                        "/etc/calamares/branding/tinexus/", f"{brand_dst}/"
                    ),
                    encoding="utf-8",
                )

            probe_qml = brand_dst / "calamares-navigation.qml"
            probe_qml.write_text(
                probe_qml.read_text(encoding="utf-8").replace(
                    "height: 72",
                    'height: 72\n    Timer { interval: 1500; running: true; repeat: false; '
                    'onTriggered: console.log("NAV_AFTER count=" + stepRepeater.count + '
                    '" rowCount=" + ViewManager.rowCount() + " idx=" + ViewManager.currentStepIndex + '
                    '" backVis=" + ViewManager.backAndNextVisible + " quitVis=" + ViewManager.quitVisible) }',
                    1,
                ),
                encoding="utf-8",
            )

            (tmp / "settings.conf").write_text(
                """modules-search: [ local, /usr/lib/x86_64-linux-gnu/calamares/modules ]
sequence:
  - show:
      - welcome
      - locale
      - keyboard
      - users
      - summary
      - finished
branding: tinexus
prompt-install: false
dont-chroot: true
oem-setup: false
disable-cancel: false
disable-cancel-during-exec: false
hide-back-and-next-during-exec: false
quit-at-end: false
""",
                encoding="utf-8",
            )

            env = os.environ.copy()
            env["QT_QPA_PLATFORM"] = "offscreen"
            env["QT_STYLE_OVERRIDE"] = "Fusion"
            env["HOME"] = str(tmp)
            env["XDG_RUNTIME_DIR"] = str(tmp)
            try:
                proc = subprocess.run(
                    [calamares_bin, "-D6", "-c", str(tmp)],
                    env=env,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    timeout=4,
                    check=False,
                )
                out = proc.stdout
            except subprocess.TimeoutExpired as exc:
                out = (exc.stdout or "")
                if isinstance(out, bytes):
                    out = out.decode("utf-8", errors="replace")

            for bad in ("ReferenceError:", "TypeError:", "Cannot open file"):
                if bad in out:
                    fail(f"Real calamares -D6 logged {bad!r}:\n{out}")
            if "NAV_AFTER count=6 rowCount=6 idx=0 backVis=true quitVis=true" not in out:
                fail(f"NAV_AFTER probe missing or wrong in calamares -D6 output:\n{out}")
    else:
        print("SKIP: calamares binary not installed")
        sys.exit(77)

    print("PASS: test_calamares_branding")


if __name__ == "__main__":
    main()
