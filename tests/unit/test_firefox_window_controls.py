#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify Tinexus keeps GSettings button-layout override + compositor SERVER_SIDE
support while shipping ZERO Firefox profile, CSS, pref, or policy modifications."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[2]


def non_comment_lines(text: str) -> str:
    return "\n".join(
        ln for ln in text.splitlines() if not ln.lstrip().startswith("#")
    )


def main() -> int:
    errors = []

    # 1. GSettings override exists, compiles to ':maximize,minimize,close',
    #    applies to users who never set it, and does NOT override a user's own value.
    override = REPO / "data/glib-2.0/schemas/99_tinexus.gschema.override"
    if not override.is_file():
        errors.append("missing data/glib-2.0/schemas/99_tinexus.gschema.override")
    else:
        txt = override.read_text(encoding="utf-8")
        if "button-layout=':maximize,minimize,close'" not in txt:
            errors.append("99_tinexus.gschema.override missing button-layout=':maximize,minimize,close'")
        if (
            shutil.which("glib-compile-schemas")
            and shutil.which("gsettings")
            and Path("/usr/share/glib-2.0/schemas").is_dir()
        ):
            tmp = Path(tempfile.mkdtemp(prefix="tx-gschema-"))
            try:
                schema_dir = tmp / "schemas"
                schema_dir.mkdir()
                for f in Path("/usr/share/glib-2.0/schemas").iterdir():
                    if f.name not in ("gschemas.compiled", override.name):
                        (schema_dir / f.name).symlink_to(f)
                shutil.copy2(override, schema_dir / override.name)
                r = subprocess.run(
                    ["glib-compile-schemas", str(schema_dir)],
                    capture_output=True,
                    text=True,
                )
                if r.returncode != 0:
                    errors.append(f"glib-compile-schemas failed: {r.stderr}")
                else:
                    fake_home = tmp / "home"
                    fake_home.mkdir()
                    env = {
                        "GSETTINGS_SCHEMA_DIR": str(schema_dir),
                        "GSETTINGS_BACKEND": "keyfile",
                        "XDG_CONFIG_HOME": str(fake_home / ".config"),
                        "HOME": str(fake_home),
                        "PATH": "/usr/bin:/bin",
                    }
                    # Unset user gets Tinexus default
                    g1 = subprocess.run(
                        ["gsettings", "get", "org.gnome.desktop.wm.preferences", "button-layout"],
                        env=env,
                        capture_output=True,
                        text=True,
                    )
                    if g1.stdout.strip() != "':maximize,minimize,close'":
                        errors.append(f"default button-layout got {g1.stdout.strip()!r}")
                    # User-chosen value is preserved (override is default only)
                    subprocess.run(
                        ["gsettings", "set", "org.gnome.desktop.wm.preferences", "button-layout", "close:minimize,maximize"],
                        env=env,
                        check=True,
                        capture_output=True,
                        text=True,
                    )
                    g2 = subprocess.run(
                        ["gsettings", "get", "org.gnome.desktop.wm.preferences", "button-layout"],
                        env=env,
                        capture_output=True,
                        text=True,
                    )
                    if g2.stdout.strip() != "'close:minimize,maximize'":
                        errors.append(f"user button-layout was overridden: {g2.stdout.strip()!r}")
            finally:
                shutil.rmtree(tmp, ignore_errors=True)

    # 2. No Firefox modification template files remain in repo data/
    for forbidden_path in (
        "data/firefox/99-tinexus.js",
        "data/firefox/userChrome.css",
        "data/portals/firefox-policies.json",
    ):
        if (REPO / forbidden_path).exists():
            errors.append(f"forbidden Firefox modification file still exists: {forbidden_path}")

    # 3. AppearanceUtils.hpp does not seed Firefox profiles or overwrite user button-layout
    app_hpp = (REPO / "src/common/include/common/AppearanceUtils.hpp").read_text(encoding="utf-8")
    if "sync_firefox_profile_theme" in app_hpp:
        errors.append("AppearanceUtils.hpp still contains sync_firefox_profile_theme")
    if 'gsettings", "set", "org.gnome.desktop.wm.preferences", "button-layout"' in app_hpp:
        errors.append("AppearanceUtils.hpp must not overwrite user button-layout via gsettings set")

    # 4. Packaging keeps gschema override + compile steps, ships NO Firefox mods or policy
    deb_sh = (REPO / "tools/package_tinexus_debs.sh").read_text(encoding="utf-8")
    deb_code = non_comment_lines(deb_sh)
    for req in (
        "usr/share/glib-2.0/schemas/99_tinexus.gschema.override",
        "glib-compile-schemas /usr/share/glib-2.0/schemas",
    ):
        if req not in deb_code:
            errors.append(f"package_tinexus_debs.sh missing {req}")
    for forbidden in (
        "firefox-policies",
        "policies.json",
        "created-firefox-policies",
        "userChrome.css",
        "99-tinexus.js",
        "usr/share/tinexus/firefox",
        "usr/lib/firefox",
        "/etc/firefox",
    ):
        if forbidden in deb_code:
            errors.append(f"package_tinexus_debs.sh must not contain {forbidden!r}")

    # 5. ISO scripts keep no Firefox profile/pref/CSS/policy modifications
    for script in (
        "tools/build_release_iso.sh",
        "tools/update_system_iso.sh",
        "tools/rebuild_desktop_iso.sh",
    ):
        code = non_comment_lines((REPO / script).read_text(encoding="utf-8"))
        for forbidden in (
            "/.mozilla",
            "tinexus.default",
            "profiles.ini",
            "installs.ini",
            "userChrome.css",
            "99-tinexus.js",
            "firefox.js",
            "syspref.js",
            "firefox-policies",
            "policies.json",
        ):
            if forbidden in code:
                errors.append(f"{script} must not contain {forbidden!r}")

    iso_code = non_comment_lines((REPO / "tools/build_release_iso.sh").read_text(encoding="utf-8"))
    for req in (
        "usr/share/glib-2.0/schemas/99_tinexus.gschema.override",
        "glib-compile-schemas /usr/share/glib-2.0/schemas",
    ):
        if req not in iso_code:
            errors.append(f"build_release_iso.sh missing {req}")

    # 6. Compositor still honors explicit SERVER_SIDE for external browsers
    dec_cpp = (REPO / "src/comp/window/decoration_manager.cpp").read_text(encoding="utf-8")
    if "is_default_csd_browser" not in dec_cpp:
        errors.append("decoration_manager.cpp missing is_default_csd_browser split")
    ss_idx = dec_cpp.find("requested_mode == WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE")
    br_idx = dec_cpp.find("if (is_default_csd_browser(app_id))")
    if ss_idx < 0 or br_idx < 0 or ss_idx > br_idx:
        errors.append("decoration_manager.cpp must honor explicit SERVER_SIDE before browser CSD default")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        return 1

    print("PASS: test_firefox_window_controls")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
