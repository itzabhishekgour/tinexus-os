#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus Platform — First-Party Debian (.deb) Package Builde
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="${PROJECT_DIR:-$(dirname "$SCRIPT_DIR")}"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
BIN_DIR="${BIN_DIR:-$BUILD_DIR/bin}"
LIB_DIR="${LIB_DIR:-$BUILD_DIR/lib}"
OUT_DEB_DIR="${1:-${OUT_DEB_DIR:-$BUILD_DIR/debs}}"
DEFAULT_VERSION="$(tr -d '[:space:]' < "$PROJECT_DIR/VERSION" 2>/dev/null || echo 0.1.0)"
KEYRING_FILE="${KEYRING_FILE:-$PROJECT_DIR/data/apt/tinexus-archive-keyring.gpg}"
APT_SOURCES_FILE="${APT_SOURCES_FILE:-$PROJECT_DIR/data/apt/tinexus.sources}"
STRICT_PACKAGING="${STRICT_PACKAGING:-0}"
REQUIRE_KEYRING="${REQUIRE_KEYRING:-0}"
ALLOW_DIRTY="${ALLOW_DIRTY:-0}"
if [ -z "${VERSION:-}" ]; then
    if git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --short HEAD >/dev/null 2>&1; then
        GIT_COUNT="$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-list --count HEAD)"
        GIT_SHA="$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --short HEAD)"
        GIT_DIRTY=""
        if [ -n "$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" status --porcelain)" ]; then
            if [ "$STRICT_PACKAGING" -eq 1 ] && [ "$ALLOW_DIRTY" -ne 1 ]; then
                echo -e "\e[1;31m[FATAL]\e[0m Working tree has uncommitted or untracked changes. Commit changes first (or set ALLOW_DIRTY=1 to build a .dirty package)." >&2
                exit 1
            fi
            GIT_DIRTY=".dirty"
        fi
        VERSION="${DEFAULT_VERSION}+$(date -u +%Y%m%d).${GIT_COUNT}.g${GIT_SHA}${GIT_DIRTY}"
    else
        VERSION="$DEFAULT_VERSION"
    fi
fi

info()    { echo -e "\e[1;34m[INFO]\e[0m $1"; }
success() { echo -e "\e[1;32m[SUCCESS]\e[0m $1"; }
fatal()   { echo -e "\e[1;31m[FATAL]\e[0m $1"; exit 1; }

if [ -z "${TINEXUS_APT_SUITE:-}" ]; then
    fatal "TINEXUS_APT_SUITE must be explicitly set to 'stable' or 'testing' (no default)."
fi
case "$TINEXUS_APT_SUITE" in
    stable|testing) ;;
    *) fatal "TINEXUS_APT_SUITE must be 'stable' or 'testing' (got: $TINEXUS_APT_SUITE)" ;;
esac

# ── Pre-Packaging Build Step ──────────────────────────────────────────────────
# Build BUILD_DIR first so stale binaries are never packaged, aborting on any error.
BUILD_FIRST="${BUILD_FIRST:-1}"
if [ "$BUILD_FIRST" -eq 1 ]; then
    if [ ! -f "$BUILD_DIR/CMakeCache.txt" ]; then
        fatal "BUILD_DIR ($BUILD_DIR) is not configured (missing CMakeCache.txt). Configure with CMake before packaging."
    fi
    if [ ! -f "$BUILD_DIR/build.ninja" ] && [ ! -f "$BUILD_DIR/Makefile" ]; then
        fatal "BUILD_DIR ($BUILD_DIR) has no build.ninja or Makefile."
    fi
    info "Building $BUILD_DIR before packaging (BUILD_FIRST=1)..."
    if ! cmake --build "$BUILD_DIR" -j"$(nproc)"; then
        fatal "Build failed in $BUILD_DIR! Refusing to package stale binaries."
    fi
    success "Build completed cleanly in $BUILD_DIR."
else
    info "Skipping pre-packaging build (BUILD_FIRST=0)."
fi

mkdir -p "$OUT_DEB_DIR"
WORK_DIR=$(mktemp -d /tmp/tinexus_debs_XXXXXX)
cleanup() {
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

# ── Pre-Packaging Sanity Verification ─────────────────────────────────────────
info "Running strict pre-packaging sanity checks on UI binaries..."
for b in tinexus-shell tinexus-dock tinexus-launcher; do
    bin_path="$BIN_DIR/$b"
    [ -f "$bin_path" ] || fatal "Pre-packaging sanity check FAILED: $b binary not found in $BIN_DIR!"
    
    txui_count=$(strings "$bin_path" | grep -E "txui::|N4txui" -c || true)
    if [ "$txui_count" -ne 0 ]; then
        fatal "CRITICAL SANITY FAILURE: $b contains $txui_count txui references! Legacy txui binary detected. Packaging aborted."
    fi
    
    if ! strings "$bin_path" | grep "libQt6Core" >/dev/null 2>&1; then
        fatal "CRITICAL SANITY FAILURE: $b is NOT linked against Qt6! Packaging aborted."
    fi
    success "Sanity check passed for $b (0 txui references, Qt6 confirmed)."
done

stage_deb_copyright() {
    local pkg_name="$1"
    local pkg_dir="$2"
    local doc_dir="$pkg_dir/usr/share/doc/$pkg_name"
    mkdir -p "$doc_dir"
    cat > "$doc_dir/copyright" << EOF_CPY
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: Tinexus OS ("Aura")
Source: https://github.com/itzabhishekgour/tinexus-os

Files: *
Copyright: 2026 Abhishek Gour and Tinexus contributors
License: GPL-2.0-or-later
 On Debian systems, the complete text of the GNU General Public License
 version 2 can be found in \`/usr/share/common-licenses/GPL-2'.

Files: sdk/* src/common/* src/indexer/* protocols/tinexus-*-v1.xml
Copyright: 2026 Abhishek Gour and Tinexus contributors
License: Apache-2.0
 On Debian systems, the complete text of the Apache License 2.0
 can be found in \`/usr/share/common-licenses/Apache-2.0'.

Files: assets/fonts/*
Copyright: 2016-2023 The Inter Project Authors <rasmus@notion.se>
License: OFL-1.1
 Inter typeface — Copyright (c) 2016-2023 The Inter Project Authors <rasmus@notion.se>
 Source: https://github.com/rsms/inter
 .
 This Font Software is licensed under the SIL Open Font License, Version 1.1
 (copied in /usr/share/doc/$pkg_name/FONT-OFL-1.1.txt and assets/fonts/LICENSE.txt).

Files: src/third_party/stb/*
Copyright: 2017 Sean Barrett
License: MIT
 Permission is hereby granted, free of charge, to any person obtaining a copy of
 this software and associated documentation files (the "Software"), to deal in
 the Software without restriction, including without limitation the rights to
 use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 of the Software, and to permit persons to whom the Software is furnished to do
 so, subject to the following conditions:
 The above copyright notice and this permission notice shall be included in all
 copies or substantial portions of the Software.
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 SOFTWARE.

Files: libvterm (FetchContent fallback in src/terminal/CMakeLists.txt)
Copyright: 2008 Paul Evans <leonerd@leonerd.org.uk>
License: MIT
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 .
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 SOFTWARE.

Files: third-party-runtime-dependencies
Copyright: Upstream Authors (Qt Group / KDE LayerShellQt / wlroots / OpenSSL / Mesa / libvterm / stb)
License: LGPL-3.0-only or GPL-3.0-only and BSD-3-Clause and MIT and Apache-2.0
EOF_CPY
    for lfile in LICENSE LICENSE-GPL-2.0 LICENSE-Apache-2.0; do
        [ -f "$PROJECT_DIR/$lfile" ] && cp -f "$PROJECT_DIR/$lfile" "$doc_dir/$lfile"
    done
    [ -f "$PROJECT_DIR/assets/fonts/LICENSE.txt" ] && cp -f "$PROJECT_DIR/assets/fonts/LICENSE.txt" "$doc_dir/FONT-OFL-1.1.txt"
    chmod 0644 "$doc_dir"/*
}

# ── 1. Package: tinexus-core ──────────────────────────────────────────────────
info "Building tinexus-core_${VERSION}_amd64.deb..."
CORE_DIR="$WORK_DIR/tinexus-core"
mkdir -p "$CORE_DIR/DEBIAN" "$CORE_DIR/usr/bin" "$CORE_DIR/usr/lib/x86_64-linux-gnu" \
         "$CORE_DIR/etc/modprobe.d" "$CORE_DIR/etc/dbus-1/system.d" "$CORE_DIR/etc/udev/rules.d"

cat > "$CORE_DIR/DEBIAN/control" << EOF
Package: tinexus-core
Version: ${VERSION}
Section: base
Priority: required
Architecture: amd64
Depends: dbus, udev, kmod, alsa-utils, apparmor, libnss-myhostname, libc6 (>= 2.38), libsystemd0, libudev1, libssl3t64
Breaks: tinexus-desktop (<< 0.1.0+0~)
Replaces: tinexus-desktop (<< 0.1.0+0~)
Maintainer: Abhishek Gour <abhishek@tinexus.in>
Description: Tinexus Platform Core Supervisor and IPC Broker
 Provides PID 1 runtime manager (tinexus-serviced), central IPC broker
 (tinexus-ipcd), desktop session supervisor (tinexus-session), and core
 shared libraries.
EOF

stage_bin() {
    local bin_name="$1"
    local dest_dir="$2"
    local src_path=""
    if [ -f "$BIN_DIR/$bin_name" ]; then
        src_path="$BIN_DIR/$bin_name"
    elif [ "$STRICT_PACKAGING" -eq 1 ]; then
        fatal "STRICT_PACKAGING: Required binary '$bin_name' missing from BIN_DIR ($BIN_DIR)"
    elif [ -f "$BUILD_DIR/$bin_name" ]; then
        src_path="$BUILD_DIR/$bin_name"
    else
        fatal "Required binary '$bin_name' not found in $BIN_DIR or $BUILD_DIR"
    fi
    cp -L "$src_path" "$dest_dir/"
    chmod 0755 "$dest_dir/$bin_name"
    if command -v readelf >/dev/null 2>&1; then
        local rpath_line
        rpath_line="$(readelf -d "$dest_dir/$bin_name" 2>/dev/null | grep -E '\((RPATH|RUNPATH)\)' || true)"
        if [ -n "$rpath_line" ] && (echo "$rpath_line" | grep -Fq "$PROJECT_DIR" || echo "$rpath_line" | grep -Fq "$BUILD_DIR"); then
            if [ "$STRICT_PACKAGING" -eq 1 ]; then
                fatal "STRICT_PACKAGING: Binary '$bin_name' leaks build-tree RPATH/RUNPATH: $rpath_line"
            fi
            echo -e "\e[1;33m[WARN]\e[0m Binary '$bin_name' has build-tree RPATH/RUNPATH: $rpath_line" >&2
        fi
    fi
    return 0
}

# Copy binaries
for b in tinexus-serviced tinexus-ipcd tinexus-session tinexus-searchd tinexus-settings tinexus-hardware-probe; do
    stage_bin "$b" "$CORE_DIR/usr/bin"
done
if [ -f "$PROJECT_DIR/tools/tinexus-appimage-runner.sh" ]; then
    cp -L "$PROJECT_DIR/tools/tinexus-appimage-runner.sh" "$CORE_DIR/usr/bin/tx-appimage"
    chmod 0755 "$CORE_DIR/usr/bin/tx-appimage"
fi
if [ -f "$PROJECT_DIR/tools/tinexus-session-prep" ]; then
    cp -L "$PROJECT_DIR/tools/tinexus-session-prep" "$CORE_DIR/usr/bin/tinexus-session-prep"
    chmod 0755 "$CORE_DIR/usr/bin/tinexus-session-prep"
fi
for sess_bin in tinexus-greeter-comp tinexus-greeter-start tinexus-session-start; do
    if [ -f "$PROJECT_DIR/tools/$sess_bin" ]; then
        tr -d '\r' < "$PROJECT_DIR/tools/$sess_bin" > "$CORE_DIR/usr/bin/$sess_bin"
        chmod 0755 "$CORE_DIR/usr/bin/$sess_bin"
    fi
done
if [ -f "$PROJECT_DIR/tools/tinexus-load-env" ]; then
    mkdir -p "$CORE_DIR/usr/lib/tinexus"
    tr -d '\r' < "$PROJECT_DIR/tools/tinexus-load-env" > "$CORE_DIR/usr/lib/tinexus/load-env.sh"
    chmod 0755 "$CORE_DIR/usr/lib/tinexus/load-env.sh"
fi
if [ -f "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" ]; then
    mkdir -p "$CORE_DIR/usr/lib/tmpfiles.d"
    tr -d '\r' < "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" > "$CORE_DIR/usr/lib/tmpfiles.d/tinexus.conf"
    chmod 0644 "$CORE_DIR/usr/lib/tmpfiles.d/tinexus.conf"
fi
[ -f "$CORE_DIR/usr/bin/tinexus-serviced" ] || fatal "tinexus-serviced missing from $BIN_DIR"

# Copy shared libraries
mkdir -p "$CORE_DIR/usr/lib/x86_64-linux-gnu" "$CORE_DIR/usr/lib"
if [ "$STRICT_PACKAGING" -eq 1 ]; then
    LIB_SEARCH_DIRS=("$LIB_DIR")
else
    LIB_SEARCH_DIRS=("$LIB_DIR" "$BUILD_DIR/lib" "$PROJECT_DIR/build/lib")
fi
for search_dir in "${LIB_SEARCH_DIRS[@]}"; do
    if [ -d "$search_dir" ]; then
        found_libs=$(find -L "$search_dir" -maxdepth 1 \( -type f -o -type l \) -name "libtinexus*.so*" 2>/dev/null || true)
        if [ -n "$found_libs" ]; then
            echo "$found_libs" | while read -r libfile; do
                [ -n "$libfile" ] || continue
                cp -a "$libfile" "$CORE_DIR/usr/lib/x86_64-linux-gnu/" 2>/dev/null || true
                cp -a "$libfile" "$CORE_DIR/usr/lib/" 2>/dev/null || true
            done
            break
        fi
    fi
done

RELEASE_CHANNEL="${TINEXUS_CHANNEL:-}"
if [ -z "$RELEASE_CHANNEL" ] && [ -f "$APT_SOURCES_FILE" ]; then
    RELEASE_CHANNEL="$(awk 'tolower($1)=="suites:" {print $2; exit}' "$APT_SOURCES_FILE" 2>/dev/null || true)"
fi
mkdir -p "$CORE_DIR/etc/tinexus"
{
    echo 'NAME="Tinexus OS"'
    echo "VERSION=\"${VERSION}\""
    echo 'CODENAME="Aura"'
    [ -n "$RELEASE_CHANNEL" ] && echo "CHANNEL=\"${RELEASE_CHANNEL}\""
} > "$CORE_DIR/etc/tinexus/release"
chmod 0644 "$CORE_DIR/etc/tinexus/release"

# Ensure ld.so configuration file for Tinexus libraries
mkdir -p "$CORE_DIR/etc/ld.so.conf.d"
cat << 'EOF_LD' > "$CORE_DIR/etc/ld.so.conf.d/tinexus.conf"
/usr/lib/x86_64-linux-gnu
/usr/lib
/usr/local/lib
EOF_LD

# Add postinst to run ldconfig upon package installation
cat << 'EOF_POSTINST' > "$CORE_DIR/DEBIAN/postinst"
#!/bin/sh
set -e
if [ "$1" = "configure" ] || [ "$1" = "triggered" ]; then
    if [ "$1" = "configure" ] && command -v ldconfig >/dev/null 2>&1; then
        ldconfig
    fi
    if command -v systemd-tmpfiles >/dev/null 2>&1; then
        systemd-tmpfiles --create tinexus.conf >/dev/null 2>&1 || true
    fi
    if command -v setcap >/dev/null 2>&1; then
        for net_bin in /usr/sbin/dhclient /usr/sbin/wpa_supplicant /usr/sbin/ip /usr/bin/ip /usr/sbin/iw /usr/bin/busybox; do
            if [ -f "$net_bin" ]; then
                setcap -r "$net_bin" >/dev/null 2>&1 || true
            fi
        done
    fi
    if [ -d /var/lib/dhcp ]; then
        chmod 0755 /var/lib/dhcp >/dev/null 2>&1 || true
    fi
    # Unload and remove the superseded tinexus-firefox profile (Ubuntu apparmor ships /etc/apparmor.d/firefox).
    if [ -f /etc/apparmor.d/tinexus-firefox ]; then
        if [ -r /sys/module/apparmor/parameters/enabled ] && [ "$(cat /sys/module/apparmor/parameters/enabled)" = "Y" ]; then
            if command -v apparmor_parser >/dev/null 2>&1; then
                apparmor_parser -R /etc/apparmor.d/tinexus-firefox >/dev/null 2>&1 || true
            fi
        fi
        rm -f /etc/apparmor.d/tinexus-firefox
    fi
    if [ -f /etc/sysctl.d/99-tinexus-userns.conf ] && command -v sysctl >/dev/null 2>&1; then
        sysctl -p /etc/sysctl.d/99-tinexus-userns.conf >/dev/null 2>&1 || true
    fi
    # Restore native /usr/bin/bwrap ONLY on booted, non-chroot, non-live installed systems.
    # ISO build chroots lack /run/systemd/system (and ischroot returns 0); live ISOs use
    # overlayfs or boot=casper/live/toram. Fresh Calamares installs use postinstall.sh.
    in_chroot=0
    if [ ! -d /run/systemd/system ]; then
        in_chroot=1
    elif command -v ischroot >/dev/null 2>&1 && ischroot >/dev/null 2>&1; then
        in_chroot=1
    fi
    root_fs="$(stat -f -c '%T' / 2>/dev/null || true)"
    is_live=0
    case "$root_fs" in
        overlayfs|overlay|aufs|squashfs|tmpfs) is_live=1 ;;
    esac
    if [ -r /proc/cmdline ] && tr ' ' '\n' < /proc/cmdline | grep -Eq '^(boot=casper|live|toram)$'; then
        is_live=1
    fi
    if [ "$in_chroot" -eq 0 ] && [ "$is_live" -eq 0 ] \
       && command -v dpkg-divert >/dev/null 2>&1 \
       && dpkg-divert --list /usr/bin/bwrap 2>/dev/null | grep -Fq 'to /usr/bin/bwrap.real' \
       && [ -f /usr/bin/bwrap.real ] && [ -x /usr/bin/bwrap.real ] \
       && [ "$(od -An -tx1 -N4 /usr/bin/bwrap.real 2>/dev/null | tr -d ' \n')" = "7f454c46" ] \
       && [ -f /usr/bin/bwrap ] \
       && head -n 2 /usr/bin/bwrap 2>/dev/null | grep -q '^#!/bin/sh' \
       && grep -Fq 'Tinexus bubblewrap compatibility shim' /usr/bin/bwrap \
       && grep -Fq 'exec /usr/bin/bwrap.real "$@"' /usr/bin/bwrap; then
        dpkg-divert --local --no-rename --remove /usr/bin/bwrap && mv -f /usr/bin/bwrap.real /usr/bin/bwrap
    fi
    # Ensure /etc/os-release and /etc/lsb-release stay branded as Tinexus across base-files upgrades,
    # using relative symlinks so host-side os-prober resolves the mounted target partition (KI-063, KI-101).
    if [ -f /usr/lib/tinexus-os-release ] && command -v dpkg-divert >/dev/null 2>&1; then
        if ! dpkg-divert --list /etc/os-release 2>/dev/null | grep -Fq 'to /etc/os-release.distrib'; then
            dpkg-divert --local --rename --divert /etc/os-release.distrib --add /etc/os-release
        fi
        ln -sf ../usr/lib/tinexus-os-release /etc/os-release
    fi
    if [ -f /usr/lib/tinexus-lsb-release ] && command -v dpkg-divert >/dev/null 2>&1; then
        if ! dpkg-divert --list /etc/lsb-release 2>/dev/null | grep -Fq 'to /etc/lsb-release.distrib'; then
            dpkg-divert --local --rename --divert /etc/lsb-release.distrib --add /etc/lsb-release
        fi
        ln -sf ../usr/lib/tinexus-lsb-release /etc/lsb-release
    fi
    # Ensure QML_XHR_ALLOW_FILE_READ=1 reaches ONLY sddm-greeter-qt6 regardless of
    # whether SDDM forwards GreeterEnvironment on Wayland (also runs on dpkg trigger
    # if sddm is installed after tinexus-core).
    if [ -x /usr/libexec/tinexus/sddm-greeter-qt6-wrapper ] && command -v dpkg-divert >/dev/null 2>&1; then
        if ! dpkg-divert --list /usr/bin/sddm-greeter-qt6 2>/dev/null | grep -Fq 'to /usr/bin/sddm-greeter-qt6.distrib'; then
            if [ -e /usr/bin/sddm-greeter-qt6 ] || [ -L /usr/bin/sddm-greeter-qt6 ]; then
                dpkg-divert --local --rename --divert /usr/bin/sddm-greeter-qt6.distrib --add /usr/bin/sddm-greeter-qt6
            fi
        fi
        if [ -x /usr/bin/sddm-greeter-qt6.distrib ]; then
            ln -sf /usr/libexec/tinexus/sddm-greeter-qt6-wrapper /usr/bin/sddm-greeter-qt6
        fi
    fi
    # Clean up temporary downgrade fallback greeter theme & generated /etc config if present.
    if [ -d /usr/share/sddm/themes/tinexus-legacy-fallback ]; then
        rm -rf /usr/share/sddm/themes/tinexus-legacy-fallback
    fi
    if [ -f /etc/sddm.conf.d/tinexus.conf ] && head -n 1 /etc/sddm.conf.d/tinexus.conf 2>/dev/null | grep -Fq '# Tinexus downgrade fallback'; then
        rm -f /etc/sddm.conf.d/tinexus.conf
    elif [ -f /etc/sddm.conf.d/tinexus.conf ] && grep -Fq '# Tinexus-repointed-theme' /etc/sddm.conf.d/tinexus.conf 2>/dev/null; then
        sed -i '/# Tinexus-repointed-theme/d; s/^Current=tinexus-legacy-fallback$/Current=tinexus/' /etc/sddm.conf.d/tinexus.conf
    fi
    # Migrate unmodified legacy unowned /etc/sddm.conf.d/tinexus.conf out of the way so
    # /usr/lib/sddm/sddm.conf.d/10-tinexus.conf takes effect. Never destroy admin edits!
    LEGACY_SDDM_SHA="b633ecd206f85fad2f4cdfa62372473fd9a82914ad1c30fb4ba6753b9bf99029"
    if [ -f /etc/sddm.conf.d/tinexus.conf ]; then
        if ! dpkg-query -S /etc/sddm.conf.d/tinexus.conf >/dev/null 2>&1; then
            CUR_SHA="$(sha256sum /etc/sddm.conf.d/tinexus.conf 2>/dev/null | awk '{print $1}')"
            if [ "$CUR_SHA" = "$LEGACY_SDDM_SHA" ]; then
                mv -f /etc/sddm.conf.d/tinexus.conf /etc/sddm.conf.d/tinexus.conf.tinexus-pre-pkg-bak
            else
                echo "Notice: keeping customized /etc/sddm.conf.d/tinexus.conf (defaults live in /usr/lib/sddm/sddm.conf.d/10-tinexus.conf)." >&2
            fi
        fi
    fi
fi
exit 0
EOF_POSTINST
chmod 0755 "$CORE_DIR/DEBIAN/postinst"

# Restore the original /etc/os-release diversion on remove/purge, OR on downgrade
# to any version older than the first release that shipped /usr/lib/tinexus-os-release.
# Also preserve a working SDDM greeter theme & config when downgrading below the first
# release that packaged /usr/lib/sddm/sddm.conf.d/10-tinexus.conf and /usr/share/sddm/themes/tinexus/.
# Note: real dpkg runs "postrm upgrade <target-version>" BEFORE deleting files removed
# from <target-version>, so we MUST decide by version, not by file existence.
cat << 'EOF_POSTRM' > "$CORE_DIR/DEBIAN/postrm"
#!/bin/sh
set -e
FIRST_TINEXUS_OS_RELEASE_VER="0.1.0+20261226.652.gbaa5352"
FIRST_TINEXUS_LSB_RELEASE_VER="0.1.0+20270102.1129"
FIRST_SDDM_PKG_VER="0.1.0+20261226.658"
LAST_NO_SDDM_WRAPPER_VER="0.1.0+20261228.822.g51d330b"
restore_os_release=0
restore_lsb_release=0
restore_sddm_greeter=0
preserve_sddm_fallback=0
case "$1" in
    remove|purge)
        restore_os_release=1
        restore_lsb_release=1
        restore_sddm_greeter=1
        ;;
    upgrade)
        if [ -n "${2:-}" ] && dpkg --compare-versions "$2" lt "$FIRST_TINEXUS_OS_RELEASE_VER"; then
            restore_os_release=1
        fi
        if [ -n "${2:-}" ] && dpkg --compare-versions "$2" lt "$FIRST_TINEXUS_LSB_RELEASE_VER"; then
            restore_lsb_release=1
        fi
        if [ -n "${2:-}" ] && dpkg --compare-versions "$2" le "$LAST_NO_SDDM_WRAPPER_VER"; then
            restore_sddm_greeter=1
        fi
        if [ -n "${2:-}" ] && dpkg --compare-versions "$2" lt "$FIRST_SDDM_PKG_VER"; then
            preserve_sddm_fallback=1
        fi
        ;;
esac
if [ "$preserve_sddm_fallback" -eq 1 ]; then
    if [ -d /usr/share/sddm/themes/tinexus ]; then
        rm -rf /usr/share/sddm/themes/tinexus-legacy-fallback
        mkdir -p /usr/share/sddm/themes/tinexus-legacy-fallback
        cp -a /usr/share/sddm/themes/tinexus/. /usr/share/sddm/themes/tinexus-legacy-fallback/
    fi
    if [ ! -f /etc/sddm.conf.d/tinexus.conf ]; then
        mkdir -p /etc/sddm.conf.d
        if [ -f /etc/sddm.conf.d/tinexus.conf.tinexus-pre-pkg-bak ]; then
            {
                echo "# Tinexus downgrade fallback"
                sed 's/^Current=tinexus$/Current=tinexus-legacy-fallback/' /etc/sddm.conf.d/tinexus.conf.tinexus-pre-pkg-bak
            } > /etc/sddm.conf.d/tinexus.conf
            chmod 0644 /etc/sddm.conf.d/tinexus.conf
        elif [ -f /usr/lib/sddm/sddm.conf.d/10-tinexus.conf ]; then
            {
                echo "# Tinexus downgrade fallback"
                sed 's/^Current=tinexus$/Current=tinexus-legacy-fallback/' /usr/lib/sddm/sddm.conf.d/10-tinexus.conf
            } > /etc/sddm.conf.d/tinexus.conf
            chmod 0644 /etc/sddm.conf.d/tinexus.conf
        fi
    elif grep -qx 'Current=tinexus' /etc/sddm.conf.d/tinexus.conf 2>/dev/null; then
        sed -i 's/^Current=tinexus$/Current=tinexus-legacy-fallback/' /etc/sddm.conf.d/tinexus.conf
        echo "# Tinexus-repointed-theme" >> /etc/sddm.conf.d/tinexus.conf
    fi
fi
if [ "$restore_os_release" -eq 1 ]; then
    if command -v dpkg-divert >/dev/null 2>&1 \
       && dpkg-divert --list /etc/os-release 2>/dev/null | grep -Fq 'to /etc/os-release.distrib'; then
        rm -f /etc/os-release
        dpkg-divert --local --rename --remove /etc/os-release
    fi
    if [ ! -e /etc/os-release ] && [ -e /usr/lib/os-release ]; then
        ln -sf ../usr/lib/os-release /etc/os-release
    fi
fi
if [ "$restore_lsb_release" -eq 1 ]; then
    if command -v dpkg-divert >/dev/null 2>&1 \
       && dpkg-divert --list /etc/lsb-release 2>/dev/null | grep -Fq 'to /etc/lsb-release.distrib'; then
        rm -f /etc/lsb-release
        dpkg-divert --local --rename --remove /etc/lsb-release
    fi
fi
if [ "$restore_sddm_greeter" -eq 1 ]; then
    if command -v dpkg-divert >/dev/null 2>&1 \
       && dpkg-divert --list /usr/bin/sddm-greeter-qt6 2>/dev/null | grep -Fq 'to /usr/bin/sddm-greeter-qt6.distrib'; then
        rm -f /usr/bin/sddm-greeter-qt6
        dpkg-divert --local --rename --remove /usr/bin/sddm-greeter-qt6
    fi
fi
exit 0
EOF_POSTRM
chmod 0755 "$CORE_DIR/DEBIAN/postrm"

cat << 'EOF_TRIGGERS' > "$CORE_DIR/DEBIAN/triggers"
interest-noawait /usr/bin/sddm-greeter-qt6
EOF_TRIGGERS
chmod 0644 "$CORE_DIR/DEBIAN/triggers"

# Stage Tinexus os-release payload (separate from base-files' /usr/lib/os-release),
# stamping VERSION/VERSION_ID/PRETTY_NAME from repo VERSION so they never drift.
if [ -f "$PROJECT_DIR/data/branding/tinexus-os-release" ]; then
    mkdir -p "$CORE_DIR/usr/lib"
    sed -E \
        -e "s|^VERSION=\"[^\"]*\"|VERSION=\"${DEFAULT_VERSION} (Aura)\"|" \
        -e "s|^VERSION_ID=\"[^\"]*\"|VERSION_ID=\"${DEFAULT_VERSION}\"|" \
        -e "s|^PRETTY_NAME=\"[^\"]*\"|PRETTY_NAME=\"Tinexus OS ${DEFAULT_VERSION} (Aura)\"|" \
        "$PROJECT_DIR/data/branding/tinexus-os-release" > "$CORE_DIR/usr/lib/tinexus-os-release"
    chmod 0644 "$CORE_DIR/usr/lib/tinexus-os-release"
fi
if [ -f "$PROJECT_DIR/data/branding/tinexus-lsb-release" ]; then
    mkdir -p "$CORE_DIR/usr/lib"
    sed -E \
        -e "s|^DISTRIB_RELEASE=.*|DISTRIB_RELEASE=${DEFAULT_VERSION}|" \
        -e "s|^DISTRIB_DESCRIPTION=.*|DISTRIB_DESCRIPTION=\"Tinexus OS ${DEFAULT_VERSION} (Aura)\"|" \
        "$PROJECT_DIR/data/branding/tinexus-lsb-release" > "$CORE_DIR/usr/lib/tinexus-lsb-release"
    chmod 0644 "$CORE_DIR/usr/lib/tinexus-lsb-release"
fi

# Stage SDDM Wayland greeter defaults (system conf.d, NOT an /etc conffile) and theme
# so both fresh ISO installs and .deb upgrades install them one way only.
if [ -f "$PROJECT_DIR/data/sddm/tinexus.conf" ]; then
    mkdir -p "$CORE_DIR/usr/lib/sddm/sddm.conf.d"
    tr -d '\r' < "$PROJECT_DIR/data/sddm/tinexus.conf" > "$CORE_DIR/usr/lib/sddm/sddm.conf.d/10-tinexus.conf"
    chmod 0644 "$CORE_DIR/usr/lib/sddm/sddm.conf.d/10-tinexus.conf"
fi
if [ -f "$PROJECT_DIR/data/sddm/sddm-greeter-qt6-wrapper" ]; then
    mkdir -p "$CORE_DIR/usr/libexec/tinexus"
    tr -d '\r' < "$PROJECT_DIR/data/sddm/sddm-greeter-qt6-wrapper" > "$CORE_DIR/usr/libexec/tinexus/sddm-greeter-qt6-wrapper"
    chmod 0755 "$CORE_DIR/usr/libexec/tinexus/sddm-greeter-qt6-wrapper"
fi
if [ -d "$PROJECT_DIR/data/sddm/theme" ]; then
    mkdir -p "$CORE_DIR/usr/share/sddm/themes/tinexus"
    cp -f "$PROJECT_DIR/data/sddm/theme/"* "$CORE_DIR/usr/share/sddm/themes/tinexus/" 2>/dev/null || true
    if [ -f "$PROJECT_DIR/assets/wallpaper/tinexus-glass-dark.png" ]; then
        cp -f "$PROJECT_DIR/assets/wallpaper/tinexus-glass-dark.png" "$CORE_DIR/usr/share/sddm/themes/tinexus/background.png"
    fi
    chmod 0644 "$CORE_DIR/usr/share/sddm/themes/tinexus/"* 2>/dev/null || true
fi

# Strict verification: Ensure libtinexus_common.so.0 is packaged
if [ ! -e "$CORE_DIR/usr/lib/x86_64-linux-gnu/libtinexus_common.so.0" ] && [ ! -e "$CORE_DIR/usr/lib/libtinexus_common.so.0" ]; then
    fatal "CRITICAL ERROR: libtinexus_common.so.0 was NOT packaged into tinexus-core!"
fi
if [ "$STRICT_PACKAGING" -eq 1 ] && [ ! -e "$CORE_DIR/usr/lib/x86_64-linux-gnu/libtinexus-sdk.so" ] && [ ! -e "$CORE_DIR/usr/lib/libtinexus-sdk.so" ]; then
    fatal "STRICT_PACKAGING: libtinexus-sdk.so missing from LIB_DIR ($LIB_DIR)!"
fi
info "Staged shared libraries in tinexus-core: $(ls "$CORE_DIR/usr/lib/x86_64-linux-gnu"/libtinexus*.so* 2>/dev/null | xargs -n1 basename | tr '\n' ' ')"

# Configuration files
cat << 'EOF' > "$CORE_DIR/etc/modprobe.d/sof-priority.conf"
options snd-intel-dspcfg dsp_driver=0
softdep snd_hda_intel pre: snd_sof_pci_intel_cnl snd_sof_pci_intel_icl snd_sof_pci_intel_tgl snd_sof_pci_intel_mtl snd_sof_intel_hda_generic
softdep snd_sof_intel_hda_generic pre: snd_soc_hdac_hda snd_soc_skl_hda_dsp
EOF

cat << 'EOF' > "$CORE_DIR/etc/dbus-1/system.d/tinexus-logind.conf"
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <policy user="root">
    <allow own="org.freedesktop.login1"/>
    <allow send_destination="org.freedesktop.login1"/>
    <allow receive_sender="org.freedesktop.login1"/>
  </policy>
  <policy context="default">
    <allow send_destination="org.freedesktop.login1"/>
    <allow receive_sender="org.freedesktop.login1"/>
  </policy>
</busconfig>
EOF

mkdir -p "$CORE_DIR/etc/apt/preferences.d"
cp -f "$PROJECT_DIR/data/apt/tinexus-no-snap" "$CORE_DIR/etc/apt/preferences.d/tinexus-no-snap"
chmod 0644 "$CORE_DIR/etc/apt/preferences.d/tinexus-no-snap"

mkdir -p "$CORE_DIR/etc/sysctl.d"
cp -f "$PROJECT_DIR/data/sysctl/99-tinexus-userns.conf" "$CORE_DIR/etc/sysctl.d/99-tinexus-userns.conf"
chmod 0644 "$CORE_DIR/etc/sysctl.d/99-tinexus-userns.conf"

if [ -f "$PROJECT_DIR/data/systemd/coredump.conf.d/90-tinexus.conf" ]; then
    mkdir -p "$CORE_DIR/usr/lib/systemd/coredump.conf.d"
    tr -d '\r' < "$PROJECT_DIR/data/systemd/coredump.conf.d/90-tinexus.conf" > "$CORE_DIR/usr/lib/systemd/coredump.conf.d/90-tinexus.conf"
    chmod 0644 "$CORE_DIR/usr/lib/systemd/coredump.conf.d/90-tinexus.conf"
fi

cat > "$CORE_DIR/DEBIAN/conffiles" << 'EOF_CONF'
/etc/ld.so.conf.d/tinexus.conf
/etc/modprobe.d/sof-priority.conf
/etc/dbus-1/system.d/tinexus-logind.conf
/etc/apt/preferences.d/tinexus-no-snap
/etc/sysctl.d/99-tinexus-userns.conf
EOF_CONF

stage_deb_copyright "tinexus-core" "$CORE_DIR"
dpkg-deb --root-owner-group --build "$CORE_DIR" "$OUT_DEB_DIR/tinexus-core_${VERSION}_amd64.deb"
success "Built tinexus-core_${VERSION}_amd64.deb"

# ── 2. Package: tinexus-compositor ────────────────────────────────────────────
info "Building tinexus-compositor_${VERSION}_amd64.deb..."
COMP_DIR="$WORK_DIR/tinexus-compositor"
mkdir -p "$COMP_DIR/DEBIAN" "$COMP_DIR/usr/bin" "$COMP_DIR/etc/udev/rules.d"

cat > "$COMP_DIR/DEBIAN/control" << EOF
Package: tinexus-compositor
Version: ${VERSION}
Section: x11
Priority: required
Architecture: amd64
Depends: tinexus-core (= ${VERSION}), libwayland-server0, libxkbcommon0, libpixman-1-0, libinput10, libseat1, libegl-mesa0, libgbm1, libwlroots-0.19, libliftoff0, libxcb-errors0, libxcb-ewmh2, libxcb-icccm4, xdg-desktop-portal-wlr, xdg-desktop-portal-gtk, pipewire, pipewire-pulse, pipewire-alsa, pulseaudio-utils, libasound2-plugins, grim, slurp, wl-clipboard, xwayland, plymouth, plymouth-label
Breaks: tinexus-desktop (<< 0.1.0+0~)
Replaces: tinexus-desktop (<< 0.1.0+0~)
Maintainer: Abhishek Gour <abhishek@tinexus.in>
Description: Tinexus Wayland Compositor (wlroots based)
 Provides tinexus-comp compositor, hardware probe tools, and early splash.
EOF

for b in tinexus-comp tinexus-splash tinexus-comp-inspector; do
    stage_bin "$b" "$COMP_DIR/usr/bin"
done
[ -f "$COMP_DIR/usr/bin/tinexus-comp" ] || fatal "tinexus-comp missing from $BIN_DIR"

# Stage portal configuration for xdg-desktop-portal
mkdir -p "$COMP_DIR/usr/share/xdg-desktop-portal"
if [ -f "$PROJECT_DIR/assets/portals/tinexus-portals.conf" ]; then
    cp -L "$PROJECT_DIR/assets/portals/tinexus-portals.conf" "$COMP_DIR/usr/share/xdg-desktop-portal/tinexus-portals.conf"
    chmod 0644 "$COMP_DIR/usr/share/xdg-desktop-portal/tinexus-portals.conf"
fi

# Stage Tinexus Plymouth boot/shutdown/restart theme (Plymouth owns boot & shutdown
# on installed systems; tinexus-splash stays available for live ISO initramfs).
if [ -d "$PROJECT_DIR/data/plymouth/themes/tinexus" ]; then
    mkdir -p "$COMP_DIR/usr/share/plymouth/themes/tinexus"
    cp -L "$PROJECT_DIR/data/plymouth/themes/tinexus/"* "$COMP_DIR/usr/share/plymouth/themes/tinexus/"
    chmod 0644 "$COMP_DIR/usr/share/plymouth/themes/tinexus/"*
fi

cat << 'EOF' > "$COMP_DIR/etc/udev/rules.d/72-tinexus-seat.rules"
SUBSYSTEM=="input", ENV{ID_INPUT}=="1", ENV{ID_SEAT}="seat0", TAG+="seat", TAG+="seat0", TAG+="uaccess"
SUBSYSTEM=="sound", GROUP="audio", MODE="0660", ENV{ID_SEAT}="seat0", TAG+="seat", TAG+="seat0", TAG+="uaccess"
SUBSYSTEM=="drm", KERNEL=="card[0-9]*", GROUP="video", MODE="0660", ENV{ID_SEAT}="seat0", TAG+="seat", TAG+="seat0", TAG+="master-of-seat", TAG+="uaccess"
SUBSYSTEM=="drm", KERNEL=="renderD[0-9]*", GROUP="render", MODE="0660", ENV{ID_SEAT}="seat0", TAG+="seat", TAG+="seat0", TAG+="uaccess"
EOF

cat > "$COMP_DIR/DEBIAN/conffiles" << 'EOF_CONF'
/etc/udev/rules.d/72-tinexus-seat.rules
EOF_CONF

cat > "$COMP_DIR/DEBIAN/postinst" << 'EOF_POSTINST'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    if command -v udevadm >/dev/null 2>&1; then
        udevadm control --reload-rules >/dev/null 2>&1 || true
    fi
    # Remove stale unowned /etc/xdg copy of tinexus-portals.conf ONLY if it is a
    # regular file matching a historical version we shipped from assets/portals/.
    # Any admin-edited override or symlink is left untouched.
    LEGACY_CONF="${DPKG_ROOT:-}/etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
    if [ -f "$LEGACY_CONF" ] && [ ! -L "$LEGACY_CONF" ] && command -v sha256sum >/dev/null 2>&1; then
        ACTUAL_HASH=$(sha256sum "$LEGACY_CONF" | awk '{print $1}')
        case "$ACTUAL_HASH" in
            2c0f4067d6183043c45bb44a6894e28674017f9dab61e6479436f56a9218ac76|\
            e71d6a1c0445b0bf175e651faaa02173799d185bc662133d9c37fcbd2d9f2727|\
            f4f024f84bd4879868140c8defb2d67c2c76bf9f88b34181acd72a55e71e7d5a)
                rm -f "$LEGACY_CONF"
                echo "tinexus-compositor: removed stale shipped /etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
                ;;
            *)
                echo "tinexus-compositor: preserving customized /etc/xdg/xdg-desktop-portal/tinexus-portals.conf"
                ;;
        esac
    fi
    # Verify enough free space before modifying Plymouth default or rebuilding initramfs
    # so a full disk never leaves /boot/initrd.img truncated or corrupted.
    if [ -z "${DPKG_ROOT:-}" ] && { command -v update-initramfs >/dev/null 2>&1 || command -v dracut >/dev/null 2>&1; }; then
        MIN_INITRAMFS_MB=250
        MIN_INITRAMFS_KB=$((MIN_INITRAMFS_MB * 1024))
        LOW_SPACE=0
        for CHECK_DIR in /boot /var/tmp "${TMPDIR:-/tmp}"; do
            [ -d "$CHECK_DIR" ] || continue
            FREE_KB=$(df -Pk "$CHECK_DIR" 2>/dev/null | awk 'NR==2 {print $4}')
            case "$FREE_KB" in
                ''|*[!0-9]*)
                    ;;
                *)
                    if [ "$FREE_KB" -lt "$MIN_INITRAMFS_KB" ]; then
                        echo "tinexus-compositor: ERROR: $CHECK_DIR has only $((FREE_KB / 1024)) MB free (< ${MIN_INITRAMFS_MB} MB required for safe initramfs rebuild)." >&2
                        LOW_SPACE=1
                    fi
                    ;;
            esac
        done
        if [ "$LOW_SPACE" -eq 1 ]; then
            echo "tinexus-compositor: aborting initramfs rebuild cleanly; existing boot image and default Plymouth theme were NOT modified." >&2
            echo "tinexus-compositor: free disk space and run 'sudo dpkg --configure -a' (or 'sudo update-initramfs -u')." >&2
            exit 1
        fi
    fi
    # Register Tinexus Plymouth theme for shutdown/restart splash
    THEME_FILE="${DPKG_ROOT:-}/usr/share/plymouth/themes/tinexus/tinexus.plymouth"
    if [ -f "$THEME_FILE" ] && command -v update-alternatives >/dev/null 2>&1; then
        ALT_ROOT_OPT=""
        [ -n "${DPKG_ROOT:-}" ] && ALT_ROOT_OPT="--admindir=${DPKG_ROOT}/var/lib/dpkg/alternatives --altdir=${DPKG_ROOT}/etc/alternatives"
        # shellcheck disable=SC2086
        update-alternatives $ALT_ROOT_OPT --install \
            /usr/share/plymouth/themes/default.plymouth \
            default.plymouth \
            /usr/share/plymouth/themes/tinexus/tinexus.plymouth \
            200 >/dev/null 2>&1 || true
        # shellcheck disable=SC2086
        update-alternatives $ALT_ROOT_OPT --set \
            default.plymouth \
            /usr/share/plymouth/themes/tinexus/tinexus.plymouth >/dev/null 2>&1 || true
    fi
    if [ -z "${DPKG_ROOT:-}" ] && command -v systemctl >/dev/null 2>&1; then
        systemctl enable plymouth-reboot.service plymouth-poweroff.service plymouth-halt.service >/dev/null 2>&1 || true
    fi
    if [ -z "${DPKG_ROOT:-}" ]; then
        if command -v update-initramfs >/dev/null 2>&1; then
            update-initramfs -u || {
                echo "tinexus-compositor: ERROR: update-initramfs -u failed; check /boot, /var/tmp, and ${TMPDIR:-/tmp} free space." >&2
                exit 1
            }
        elif command -v dracut >/dev/null 2>&1; then
            dracut --regenerate-all --force || {
                echo "tinexus-compositor: ERROR: dracut regeneration failed; check /boot, /var/tmp, and ${TMPDIR:-/tmp} free space." >&2
                exit 1
            }
        fi
    fi
fi
exit 0
EOF_POSTINST
chmod 0755 "$COMP_DIR/DEBIAN/postinst"

cat > "$COMP_DIR/DEBIAN/prerm" << 'EOF_PRERM'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "deconfigure" ]; then
    if command -v update-alternatives >/dev/null 2>&1; then
        ALT_ROOT_OPT=""
        [ -n "${DPKG_ROOT:-}" ] && ALT_ROOT_OPT="--admindir=${DPKG_ROOT}/var/lib/dpkg/alternatives --altdir=${DPKG_ROOT}/etc/alternatives"
        # shellcheck disable=SC2086
        update-alternatives $ALT_ROOT_OPT --remove \
            default.plymouth \
            /usr/share/plymouth/themes/tinexus/tinexus.plymouth >/dev/null 2>&1 || true
    fi
fi
exit 0
EOF_PRERM
chmod 0755 "$COMP_DIR/DEBIAN/prerm"

cat > "$COMP_DIR/DEBIAN/postrm" << 'EOF_POSTRM'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ] || [ ! -f "${DPKG_ROOT:-}/usr/share/plymouth/themes/tinexus/tinexus.plymouth" ]; then
    if command -v update-alternatives >/dev/null 2>&1; then
        ALT_ROOT_OPT=""
        [ -n "${DPKG_ROOT:-}" ] && ALT_ROOT_OPT="--admindir=${DPKG_ROOT}/var/lib/dpkg/alternatives --altdir=${DPKG_ROOT}/etc/alternatives"
        # shellcheck disable=SC2086
        update-alternatives $ALT_ROOT_OPT --remove \
            default.plymouth \
            /usr/share/plymouth/themes/tinexus/tinexus.plymouth >/dev/null 2>&1 || true
    fi
    if [ -z "${DPKG_ROOT:-}" ] && { command -v update-initramfs >/dev/null 2>&1 || command -v dracut >/dev/null 2>&1; }; then
        MIN_INITRAMFS_MB=250
        MIN_INITRAMFS_KB=$((MIN_INITRAMFS_MB * 1024))
        LOW_SPACE=0
        for CHECK_DIR in /boot /var/tmp "${TMPDIR:-/tmp}"; do
            [ -d "$CHECK_DIR" ] || continue
            FREE_KB=$(df -Pk "$CHECK_DIR" 2>/dev/null | awk 'NR==2 {print $4}')
            case "$FREE_KB" in
                ''|*[!0-9]*)
                    ;;
                *)
                    if [ "$FREE_KB" -lt "$MIN_INITRAMFS_KB" ]; then
                        echo "tinexus-compositor: warning: $CHECK_DIR has only $((FREE_KB / 1024)) MB free (< ${MIN_INITRAMFS_MB} MB); skipping initramfs rebuild during removal." >&2
                        LOW_SPACE=1
                    fi
                    ;;
            esac
        done
        if [ "$LOW_SPACE" -eq 0 ]; then
            if command -v update-initramfs >/dev/null 2>&1; then
                update-initramfs -u || echo "tinexus-compositor: warning: update-initramfs -u failed during removal" >&2
            elif command -v dracut >/dev/null 2>&1; then
                dracut --regenerate-all --force || echo "tinexus-compositor: warning: dracut regeneration failed during removal" >&2
            fi
        fi
    fi
fi
exit 0
EOF_POSTRM
chmod 0755 "$COMP_DIR/DEBIAN/postrm"

stage_deb_copyright "tinexus-compositor" "$COMP_DIR"
dpkg-deb --root-owner-group --build "$COMP_DIR" "$OUT_DEB_DIR/tinexus-compositor_${VERSION}_amd64.deb"
success "Built tinexus-compositor_${VERSION}_amd64.deb"

# ── 3. Package: tinexus-desktop ───────────────────────────────────────────────
info "Building tinexus-desktop_${VERSION}_amd64.deb..."
DESK_DIR="$WORK_DIR/tinexus-desktop"
mkdir -p "$DESK_DIR/DEBIAN" "$DESK_DIR/usr/bin" "$DESK_DIR/usr/share/tinexus/fonts" \
         "$DESK_DIR/usr/share/backgrounds" "$DESK_DIR/usr/share/icons/hicolor/scalable/apps" \
         "$DESK_DIR/usr/share/pixmaps" "$DESK_DIR/etc/pam.d"

cat > "$DESK_DIR/DEBIAN/control" << EOF
Package: tinexus-desktop
Version: ${VERSION}
Section: x11
Priority: required
Architecture: amd64
Depends: tinexus-core (= ${VERSION}), tinexus-compositor (= ${VERSION}), qt6-wayland, qtwayland5, qt5ct, libqt6core6t64, libqt6gui6, libqt6qml6, libqt6quick6, libqt6dbus6, libqt6network6, libqt6svg6, qt6-svg-plugins, qt6-image-formats-plugins, libqt6widgets6, libpolkit-qt6-1-1, qml6-module-qtcore, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-effects, qml6-module-qtquick-window, qml6-module-qtquick-shapes, liblayershellqtinterface6, layer-shell-qt, libpam0g, foot, fonts-dejavu-core, fonts-noto-cjk
Provides: polkit-1-auth-agent
Maintainer: Abhishek Gour <abhishek@tinexus.in>
Description: Tinexus Shell, Dock, Launcher, Lock, and Wallpaper Environment
 Provides the Qt6/QML desktop shell components:
  - tinexus-shell: AuraStatusCapsule top bar, notification center, control center
  - tinexus-dock: floating application dock
  - tinexus-launcher: Ctrl+K command palette
  - tinexus-lock: PAM-authenticated layer-shell lock screen
  - tinexus-notifications: org.freedesktop.Notifications daemon
  - tinexus-clipd: Wayland wlr-data-control clipboard persistence daemon
  - tinexus-wallpaper: wallpaper renderer and dynamic solar schedule
EOF

# Copy desktop shell and session binaries (tinexus-settings belongs to tinexus-core)
for b in tinexus-shell tinexus-polkit-agent tinexus-screencast-chooser tinexus-portal-chooser tinexus-dock tinexus-launcher tinexus-lock tinexus-wallpaper tinexus-notifications tinexus-clipd tinexus-screenshot; do
    stage_bin "$b" "$DESK_DIR/usr/bin"
done

# Stage xdg-desktop-portal FileChooser supervisor (non-QML) + child UI binary
mkdir -p "$DESK_DIR/usr/libexec"
stage_bin "tinexus-chooser-ui" "$DESK_DIR/usr/libexec"
mkdir -p "$DESK_DIR/usr/share/xdg-desktop-portal/portals" \
         "$DESK_DIR/usr/share/dbus-1/services" \
         "$DESK_DIR/usr/share/tinexus/portals" \
         "$DESK_DIR/etc/chromium/policies/recommended"
if [ -f "$PROJECT_DIR/data/portals/tinexus.portal" ]; then
    cp -f "$PROJECT_DIR/data/portals/tinexus.portal" "$DESK_DIR/usr/share/xdg-desktop-portal/portals/tinexus.portal"
    chmod 0644 "$DESK_DIR/usr/share/xdg-desktop-portal/portals/tinexus.portal"
fi
if [ -f "$PROJECT_DIR/data/portals/org.freedesktop.impl.portal.desktop.tinexus.service" ]; then
    cp -f "$PROJECT_DIR/data/portals/org.freedesktop.impl.portal.desktop.tinexus.service" "$DESK_DIR/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.tinexus.service"
    chmod 0644 "$DESK_DIR/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.tinexus.service"
fi
# Never ship /etc/firefox/policies/policies.json directly in the package (avoids
# dpkg conflict/overwrite if distro, another package, or admin owns it).
# Ship a template under /usr/share/tinexus/portals/ and install in postinst only if absent.
if [ -f "$PROJECT_DIR/data/portals/firefox-policies.json" ]; then
    cp -f "$PROJECT_DIR/data/portals/firefox-policies.json" "$DESK_DIR/usr/share/tinexus/portals/firefox-policies.json"
    chmod 0644 "$DESK_DIR/usr/share/tinexus/portals/firefox-policies.json"
fi
if [ -f "$PROJECT_DIR/data/portals/chromium-portal.json" ]; then
    cp -f "$PROJECT_DIR/data/portals/chromium-portal.json" "$DESK_DIR/etc/chromium/policies/recommended/tinexus-portal.json"
    chmod 0644 "$DESK_DIR/etc/chromium/policies/recommended/tinexus-portal.json"
fi

# Stage lightweight GTK3 live-reloadable themes (Tinexus-Dark / Tinexus-Light)
# so Chrome/Chromium/GTK3 apps update window-control SVGs live on theme toggle
# without restarting (GTK3 reloads theme CSS on notify::gtk-theme-name, not user gtk.css).
if [ -d "$PROJECT_DIR/data/gtk/gtk-3.0" ] && [ -d "$PROJECT_DIR/data/gtk/assets" ]; then
    for pair in "Tinexus-Dark:gtk-contained-dark.css:gtk.css" "Tinexus-Light:gtk-contained.css:gtk-light.css"; do
        IFS=: read -r theme_name adwaita_css tinexus_css <<< "$pair"
        tdir="$DESK_DIR/usr/share/themes/$theme_name/gtk-3.0"
        mkdir -p "$tdir/assets"
        {
            printf '@import url("resource:///org/gtk/libgtk/theme/Adwaita/%s");\n\n' "$adwaita_css"
            tr -d '\r' < "$PROJECT_DIR/data/gtk/gtk-3.0/$tinexus_css"
        } > "$tdir/gtk.css"
        cp -f "$PROJECT_DIR/data/gtk/assets/"*.svg "$tdir/assets/"
        chmod 0644 "$tdir/gtk.css" "$tdir/assets/"*.svg
    done
fi

# Stage lightweight GTK3/GTK4 settings (+ GTK4 user CSS fallback) into /etc/skel/.config/
if [ -d "$PROJECT_DIR/data/gtk" ]; then
    if [ -d "$PROJECT_DIR/data/gtk/gtk-3.0" ]; then
        mkdir -p "$DESK_DIR/etc/skel/.config/gtk-3.0"
        cp -f "$PROJECT_DIR/data/gtk/gtk-3.0/settings.ini" "$DESK_DIR/etc/skel/.config/gtk-3.0/settings.ini"
        chmod 0644 "$DESK_DIR/etc/skel/.config/gtk-3.0/settings.ini"
    fi
    if [ -d "$PROJECT_DIR/data/gtk/gtk-4.0" ]; then
        mkdir -p "$DESK_DIR/etc/skel/.config/gtk-4.0/assets"
        cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/settings.ini" "$DESK_DIR/etc/skel/.config/gtk-4.0/settings.ini"
        cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk.css" "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk.css"
        cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk.css" "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk-dark.css"
        cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk-light.css" "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk-light.css"
        cp -f "$PROJECT_DIR/data/gtk/assets/"*.svg "$DESK_DIR/etc/skel/.config/gtk-4.0/assets/"
        chmod 0644 "$DESK_DIR/etc/skel/.config/gtk-4.0/settings.ini" \
                   "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk.css" \
                   "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk-dark.css" \
                   "$DESK_DIR/etc/skel/.config/gtk-4.0/gtk-light.css" \
                   "$DESK_DIR/etc/skel/.config/gtk-4.0/assets/"*.svg
    fi
fi

# Stage managed Chromium-family CSD titlebar policies (SystemTitleBarEnabled: false)
if [ -f "$PROJECT_DIR/data/browser-policies/tinexus.json" ]; then
    for pol_dir in \
        "$DESK_DIR/etc/opt/chrome/policies/managed" \
        "$DESK_DIR/etc/chromium/policies/managed" \
        "$DESK_DIR/etc/brave/policies/managed"; do
        mkdir -p "$pol_dir"
        cp -f "$PROJECT_DIR/data/browser-policies/tinexus.json" "$pol_dir/tinexus.json"
        chmod 0644 "$pol_dir/tinexus.json"
    done
fi

# Copy desktop shell QML components
for comp in common dock shell launcher lock polkit-agent screencast-chooser portal-chooser; do
    if [ -d "$PROJECT_DIR/src/$comp/qml" ]; then
        mkdir -p "$DESK_DIR/usr/share/tinexus/$comp/qml"
        cp -r "$PROJECT_DIR/src/$comp/qml/"* "$DESK_DIR/usr/share/tinexus/$comp/qml/"
        mkdir -p "$DESK_DIR/usr/share/tinexus-$comp/qml"
        cp -r "$PROJECT_DIR/src/$comp/qml/"* "$DESK_DIR/usr/share/tinexus-$comp/qml/"
    fi
    # Also copy any fonts or assets folders if present in component
    for asset_dir in fonts icons assets; do
        if [ -d "$PROJECT_DIR/src/$comp/$asset_dir" ]; then
            mkdir -p "$DESK_DIR/usr/share/tinexus/$comp/$asset_dir"
            cp -r "$PROJECT_DIR/src/$comp/$asset_dir/"* "$DESK_DIR/usr/share/tinexus/$comp/$asset_dir/" 2>/dev/null || true
        fi
    done
done

# Stage udev rules (backlight permissions & rfkill; 72-tinexus-seat.rules belongs to tinexus-compositor)
mkdir -p "$DESK_DIR/etc/udev/rules.d"
if [ -d "$PROJECT_DIR/data/udev" ]; then
    for urule in "$PROJECT_DIR/data/udev/"*.rules; do
        [ -f "$urule" ] || continue
        [ "$(basename "$urule")" = "72-tinexus-seat.rules" ] && continue
        cp -f "$urule" "$DESK_DIR/etc/udev/rules.d/"
    done
    chmod 0644 "$DESK_DIR/etc/udev/rules.d/"*.rules 2>/dev/null || true
fi

# Stage polkit authorization rules & actions (poweroff, reboot, suspend, user admin)
mkdir -p "$DESK_DIR/etc/polkit-1/rules.d" "$DESK_DIR/usr/share/polkit-1/actions"
if [ -d "$PROJECT_DIR/data/polkit" ]; then
    cp -f "$PROJECT_DIR/data/polkit/"*.rules "$DESK_DIR/etc/polkit-1/rules.d/" 2>/dev/null || true
    cp -f "$PROJECT_DIR/data/polkit/"*.policy "$DESK_DIR/usr/share/polkit-1/actions/" 2>/dev/null || true
    chmod 0755 "$DESK_DIR/etc/polkit-1/rules.d"
    chmod 0644 "$DESK_DIR/etc/polkit-1/rules.d/"*.rules 2>/dev/null || true
    chmod 0644 "$DESK_DIR/usr/share/polkit-1/actions/"*.policy 2>/dev/null || true
fi

# Fonts
if [ -f "$PROJECT_DIR/assets/fonts/Inter-Regular.ttf" ]; then
    mkdir -p "$DESK_DIR/usr/share/fonts/truetype/inter" "$DESK_DIR/usr/share/tinexus/fonts"
    cp "$PROJECT_DIR/assets/fonts/Inter-Regular.ttf" "$DESK_DIR/usr/share/fonts/truetype/inter/"
    cp "$PROJECT_DIR/assets/fonts/Inter-Bold.ttf" "$DESK_DIR/usr/share/fonts/truetype/inter/"
    cp "$PROJECT_DIR/assets/fonts/Inter-Regular.ttf" "$DESK_DIR/usr/share/tinexus/fonts/"
    cp "$PROJECT_DIR/assets/fonts/Inter-Bold.ttf" "$DESK_DIR/usr/share/tinexus/fonts/"
fi

# Wallpapers & Logos
mkdir -p "$DESK_DIR/usr/share/tinexus/wallpapers" \
         "$DESK_DIR/usr/share/backgrounds" \
         "$DESK_DIR/usr/share/tinexus" \
         "$DESK_DIR/usr/share/pixmaps" \
         "$DESK_DIR/usr/share/icons/hicolor/scalable/apps" \
         "$DESK_DIR/usr/share/icons/hicolor/32x32/apps"

if [ -d "$PROJECT_DIR/assets/wallpaper" ]; then
    cp -L "$PROJECT_DIR"/assets/wallpaper/* "$DESK_DIR/usr/share/tinexus/wallpapers/" 2>/dev/null || true
    for wf in "$DESK_DIR/usr/share/tinexus/wallpapers/"*; do
        [ -f "$wf" ] || continue
        bn="$(basename "$wf")"
        ln -sf "/usr/share/tinexus/wallpapers/$bn" "$DESK_DIR/usr/share/backgrounds/$bn"
    done
    if [ -f "$DESK_DIR/usr/share/tinexus/wallpapers/tinexus-lake-dark.png" ]; then
        ln -sf "/usr/share/tinexus/wallpapers/tinexus-lake-dark.png" "$DESK_DIR/usr/share/backgrounds/default.png"
    fi
fi
if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" ]; then
    cp -L "$PROJECT_DIR/assets/logo/tinexus-logo.png" "$DESK_DIR/usr/share/tinexus/tinexus-logo.png"
    cp -L "$PROJECT_DIR/assets/logo/tinexus-logo.png" "$DESK_DIR/usr/share/pixmaps/tinexus-logo.png"
fi
if ls "$PROJECT_DIR"/assets/logo/tinexus-wordmark-*.png >/dev/null 2>&1; then
    mkdir -p "$DESK_DIR/usr/share/tinexus/logo"
    cp -L "$PROJECT_DIR"/assets/logo/tinexus-wordmark-*.png "$DESK_DIR/usr/share/tinexus/logo/"
fi
if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo-32.png" ]; then
    cp -L "$PROJECT_DIR/assets/logo/tinexus-logo-32.png" "$DESK_DIR/usr/share/icons/hicolor/32x32/apps/tinexus-logo.png"
fi
if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo.svg" ]; then
    cp -L "$PROJECT_DIR/assets/logo/tinexus-logo.svg" "$DESK_DIR/usr/share/icons/hicolor/scalable/apps/tinexus-logo.svg"
fi
if ls "$PROJECT_DIR"/assets/icons/tinexus-*.png >/dev/null 2>&1; then
    mkdir -p "$DESK_DIR/usr/share/tinexus/icons" "$DESK_DIR/usr/share/pixmaps"
    cp -L "$PROJECT_DIR"/assets/icons/tinexus-*.png "$DESK_DIR/usr/share/tinexus/icons/"
    cp -L "$PROJECT_DIR"/assets/icons/tinexus-*.png "$DESK_DIR/usr/share/pixmaps/"
fi
for isz in 256x256 128x128 64x64 48x48; do
    if [ -d "$PROJECT_DIR/assets/icons/apps/$isz" ]; then
        mkdir -p "$DESK_DIR/usr/share/icons/hicolor/$isz/apps"
        cp -L "$PROJECT_DIR/assets/icons/apps/$isz/"tinexus-*.png "$DESK_DIR/usr/share/icons/hicolor/$isz/apps/" 2>/dev/null || true
    fi
done
if [ -d "$PROJECT_DIR/assets/icons/status" ]; then
    mkdir -p "$DESK_DIR/usr/share/tinexus/icons/status"
    cp -L "$PROJECT_DIR"/assets/icons/status/*.svg "$DESK_DIR/usr/share/tinexus/icons/status/" 2>/dev/null || true
    chmod 0644 "$DESK_DIR/usr/share/tinexus/icons/status/"*.svg 2>/dev/null || true
fi

# System Audio Assets & Sounds
mkdir -p "$DESK_DIR/usr/share/sounds/tinexus"
if [ -d "$PROJECT_DIR/assets/sounds" ]; then
    cp -L "$PROJECT_DIR"/assets/sounds/* "$DESK_DIR/usr/share/sounds/tinexus/" 2>/dev/null || true
fi

# PAM configurations installed from single source of truth in data/pam/
for pam_file in tinexus-lock tinexus-session greetd; do
    [ -f "$PROJECT_DIR/data/pam/$pam_file" ] || fatal "Required PAM config missing: data/pam/$pam_file"
    cp -f "$PROJECT_DIR/data/pam/$pam_file" "$DESK_DIR/etc/pam.d/$pam_file"
    chmod 0644 "$DESK_DIR/etc/pam.d/$pam_file"
done

# Desktop and Autostart registration for tinexus-dock
mkdir -p "$DESK_DIR/etc/xdg/autostart" "$DESK_DIR/usr/share/applications"
cat << 'EOF_DOCK_DESKTOP' > "$DESK_DIR/usr/share/applications/tinexus-dock.desktop"
[Desktop Entry]
Name=Tinexus Dock
Comment=Tinexus Wayland Dock
Exec=/usr/bin/tinexus-dock
Icon=user-desktop
Terminal=false
Type=Application
Categories=System;Core;
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_DOCK_DESKTOP
cp -f "$DESK_DIR/usr/share/applications/tinexus-dock.desktop" "$DESK_DIR/etc/xdg/autostart/tinexus-dock.desktop"

# NoDisplay desktop entries matching Qt/xdg-desktop-portal app IDs (KI-097)
cat << 'EOF_PORTAL_DESKTOPS' > "$DESK_DIR/usr/share/applications/io.tinexus.shell.Dock.desktop"
[Desktop Entry]
Name=Tinexus Dock
Exec=/usr/bin/tinexus-dock
Icon=user-desktop
Terminal=false
Type=Application
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_PORTAL_DESKTOPS

cat << 'EOF_PORTAL_DESKTOPS' > "$DESK_DIR/usr/share/applications/io.tinexus.shell.TopBar.desktop"
[Desktop Entry]
Name=Tinexus Shell
Exec=/usr/bin/tinexus-shell
Icon=user-desktop
Terminal=false
Type=Application
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_PORTAL_DESKTOPS

cat << 'EOF_PORTAL_DESKTOPS' > "$DESK_DIR/usr/share/applications/tinexus-launcher.desktop"
[Desktop Entry]
Name=Tinexus Launcher
Exec=/usr/bin/tinexus-launcher
Icon=system-search
Terminal=false
Type=Application
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_PORTAL_DESKTOPS

cat << 'EOF_PORTAL_DESKTOPS' > "$DESK_DIR/usr/share/applications/tinexus-desktop.desktop"
[Desktop Entry]
Name=Tinexus Desktop
Exec=/usr/bin/tinexus-desktop
Icon=user-desktop
Terminal=false
Type=Application
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_PORTAL_DESKTOPS

cat << 'EOF_PORTAL_DESKTOPS' > "$DESK_DIR/usr/share/applications/tinexus-polkit-agent.desktop"
[Desktop Entry]
Name=Tinexus Polkit Agent
Exec=/usr/bin/tinexus-polkit-agent
Icon=dialog-password
Terminal=false
Type=Application
NoDisplay=true
OnlyShowIn=Tinexus;
EOF_PORTAL_DESKTOPS

# Generate DEBIAN/conffiles for every /etc file shipped in tinexus-desktop
(cd "$DESK_DIR" && find etc -type f | sort | sed 's|^|/|') > "$DESK_DIR/DEBIAN/conffiles"

cat > "$DESK_DIR/DEBIAN/postinst" << 'EOF_POSTINST'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    if command -v udevadm >/dev/null 2>&1; then
        udevadm control --reload-rules >/dev/null 2>&1 || true
    fi
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -f -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
    fi
    if command -v fc-cache >/dev/null 2>&1; then
        fc-cache -f /usr/share/fonts/truetype/inter >/dev/null 2>&1 || true
    fi
    # Install Firefox default portal policy ONLY if no policies.json already exists.
    # Never overwrite or replace a distro, package, or admin-supplied policies.json.
    FF_POLICY="/etc/firefox/policies/policies.json"
    FF_TMPL="/usr/share/tinexus/portals/firefox-policies.json"
    FF_MARKER="/var/lib/tinexus/created-firefox-policies"
    if [ -f "$FF_TMPL" ]; then
        if [ -e "$FF_POLICY" ] || [ -L "$FF_POLICY" ]; then
            echo "tinexus-desktop: preserving existing $FF_POLICY"
        else
            mkdir -p /etc/firefox/policies /var/lib/tinexus
            cp -p "$FF_TMPL" "$FF_POLICY"
            chmod 0644 "$FF_POLICY"
            touch "$FF_MARKER"
        fi
    fi
fi
exit 0
EOF_POSTINST
chmod 0755 "$DESK_DIR/DEBIAN/postinst"

cat > "$DESK_DIR/DEBIAN/postrm" << 'EOF_POSTRM'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    FF_POLICY="/etc/firefox/policies/policies.json"
    FF_TMPL="/usr/share/tinexus/portals/firefox-policies.json"
    FF_MARKER="/var/lib/tinexus/created-firefox-policies"
    # Remove policies.json only if we created it and it has not been modified.
    if [ -f "$FF_MARKER" ]; then
        if [ -f "$FF_POLICY" ] && [ -f "$FF_TMPL" ] && cmp -s "$FF_POLICY" "$FF_TMPL"; then
            rm -f "$FF_POLICY"
        fi
        rm -f "$FF_MARKER"
    fi
fi
exit 0
EOF_POSTRM
chmod 0755 "$DESK_DIR/DEBIAN/postrm"

stage_deb_copyright "tinexus-desktop" "$DESK_DIR"
dpkg-deb --root-owner-group --build "$DESK_DIR" "$OUT_DEB_DIR/tinexus-desktop_${VERSION}_amd64.deb"
success "Built tinexus-desktop_${VERSION}_amd64.deb"

# ── 4. Package: tinexus-apps ──────────────────────────────────────────────────
info "Building tinexus-apps_${VERSION}_amd64.deb..."
APPS_DIR="$WORK_DIR/tinexus-apps"
mkdir -p "$APPS_DIR/DEBIAN" "$APPS_DIR/usr/bin" "$APPS_DIR/usr/share/applications"

cat > "$APPS_DIR/DEBIAN/control" << EOF
Package: tinexus-apps
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: amd64
Depends: tinexus-desktop (= ${VERSION}), libqt6core6t64, libqt6gui6, libqt6qml6, libqt6quick6, libqt6network6, libqt6svg6, qt6-svg-plugins, qt6-image-formats-plugins, libqt6widgets6, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-effects, qml6-module-qtquick-window, qml6-module-qtquick-shapes, libvterm0, libarchive13t64 | libarchive13, packagekit (>= 1.3.4-3ubuntu1), calamares, parted, e2fsprogs, dosfstools, squashfs-tools, rsync, efibootmgr, btrfs-progs, grub-efi-amd64-bin, grub-pc-bin
Maintainer: Abhishek Gour <abhishek@tinexus.in>
Description: Tinexus Core User Applications
 Includes Settings UI, Activity Monitor, File Manager, About Profiler,
 Terminal Emulator, Text Editor, Photo Viewer, Calculator, and App Installer.
EOF

for b in tinexus-settings-ui tinexus-user-admin tinexus-apt-refresh tinexus-apt-upgrade tinexus-proxy-admin tinexus-files tinexus-desktop tinexus-about tinexus-monitor tinexus-terminal tinexus-edit tinexus-photos tinexus-calc tinexus-app-installer; do
    stage_bin "$b" "$APPS_DIR/usr/bin"
done

# Copy app QML directories
for app in settings-ui about monitor files terminal editor photos calc app-installer; do
    if [ -d "$PROJECT_DIR/src/$app/qml" ]; then
        target_name="tinexus-$app"
        [ "$app" = "settings-ui" ] && target_name="tinexus-settings"
        [ "$app" = "editor" ] && target_name="tinexus-edit"
        mkdir -p "$APPS_DIR/usr/share/$target_name/qml"
        cp -r "$PROJECT_DIR/src/$app/qml/"* "$APPS_DIR/usr/share/$target_name/qml/"
        for common_qml in WindowControls.qml RoundedWindowFrame.qml TinexusAboutWindow.qml WindowResizeEdges.qml; do
            if [ -f "$PROJECT_DIR/src/common/qml/$common_qml" ]; then
                cp -f "$PROJECT_DIR/src/common/qml/$common_qml" "$APPS_DIR/usr/share/$target_name/qml/" 2>/dev/null || true
            fi
        done
        rm -f "$APPS_DIR/usr/share/$target_name/qml/"{MacTrafficLights,MacButton,MacCard,MacComboBox,MacSettingRow,MacSquircleIcon}.qml 2>/dev/null || true
        mkdir -p "$APPS_DIR/usr/share/tinexus/$app/qml"
        cp -r "$PROJECT_DIR/src/$app/qml/"* "$APPS_DIR/usr/share/tinexus/$app/qml/"
        rm -f "$APPS_DIR/usr/share/tinexus/$app/qml/"{MacTrafficLights,MacButton,MacCard,MacComboBox,MacSettingRow,MacSquircleIcon}.qml 2>/dev/null || true
        if [ "$app" = "settings-ui" ]; then
            mkdir -p "$APPS_DIR/usr/share/tinexus-settings-ui/qml"
            cp -r "$PROJECT_DIR/src/$app/qml/"* "$APPS_DIR/usr/share/tinexus-settings-ui/qml/"
            rm -f "$APPS_DIR/usr/share/tinexus-settings-ui/qml/"{MacTrafficLights,MacButton,MacCard,MacComboBox,MacSettingRow,MacSquircleIcon}.qml 2>/dev/null || true
        fi
    fi
    for asset_dir in fonts icons assets; do
        if [ -d "$PROJECT_DIR/src/$app/$asset_dir" ]; then
            mkdir -p "$APPS_DIR/usr/share/tinexus/$app/$asset_dir"
            cp -r "$PROJECT_DIR/src/$app/$asset_dir/"* "$APPS_DIR/usr/share/tinexus/$app/$asset_dir/" 2>/dev/null || true
        fi
    done
done
for wn_app in files editor photos calc; do
    wn_src="$PROJECT_DIR/src/$wn_app/data/whats-new.json"
    if [ -f "$wn_src" ]; then
        wn_pkg="tinexus-$wn_app"
        [ "$wn_app" = "editor" ] && wn_pkg="tinexus-edit"
        mkdir -p "$APPS_DIR/usr/share/tinexus/$wn_app" "$APPS_DIR/usr/share/$wn_pkg"
        cp -f "$wn_src" "$APPS_DIR/usr/share/tinexus/$wn_app/whats-new.json"
        cp -f "$wn_src" "$APPS_DIR/usr/share/$wn_pkg/whats-new.json"
        chmod 0644 "$APPS_DIR/usr/share/tinexus/$wn_app/whats-new.json" "$APPS_DIR/usr/share/$wn_pkg/whats-new.json"
    fi
done
if [ -d "$PROJECT_DIR/assets/icons/tinexus-file-icons" ]; then
    mkdir -p "$APPS_DIR/usr/share/tinexus/icons/tinexus-file-icons"
    cp -rf "$PROJECT_DIR/assets/icons/tinexus-file-icons/"* "$APPS_DIR/usr/share/tinexus/icons/tinexus-file-icons/" 2>/dev/null || true
fi
if [ -d "$PROJECT_DIR/assets/icons/tinexus-monitor-icons" ]; then
    mkdir -p "$APPS_DIR/usr/share/tinexus/icons/tinexus-monitor-icons"
    cp -rf "$PROJECT_DIR/assets/icons/tinexus-monitor-icons/"* "$APPS_DIR/usr/share/tinexus/icons/tinexus-monitor-icons/" 2>/dev/null || true
fi

for dfile in tinexus-edit.desktop tinexus-photos.desktop tinexus-calc.desktop; do
    if [ -f "$PROJECT_DIR/data/applications/$dfile" ]; then
        cp -f "$PROJECT_DIR/data/applications/$dfile" "$APPS_DIR/usr/share/applications/$dfile"
    fi
done
if [ -f "$PROJECT_DIR/data/applications/mimeapps.list" ]; then
    mkdir -p "$APPS_DIR/etc/xdg"
    cp -f "$PROJECT_DIR/data/applications/mimeapps.list" "$APPS_DIR/etc/xdg/mimeapps.list"
    cp -f "$PROJECT_DIR/data/applications/mimeapps.list" "$APPS_DIR/usr/share/applications/defaults.list"
fi

# Generate .desktop application launcher entries
cat > "$APPS_DIR/usr/share/applications/tinexus-files.desktop" << 'EOF'
[Desktop Entry]
Name=Files
Comment=Tinexus File Manager
Exec=/usr/bin/tinexus-files
Icon=tinexus-files
Terminal=false
Type=Application
Categories=System;Utility;Core;
Actions=new-window;

[Desktop Action new-window]
Name=New Window
Exec=/usr/bin/tinexus-files
EOF

cat > "$APPS_DIR/usr/share/applications/tinexus-about.desktop" << 'EOF'
[Desktop Entry]
Name=About Tinexus
Comment=System Profiler and Hardware Specifications
Exec=/usr/bin/tinexus-about
Icon=tinexus-about
Terminal=false
Type=Application
Categories=System;Core;
EOF

cat > "$APPS_DIR/usr/share/applications/tinexus-monitor.desktop" << 'EOF'
[Desktop Entry]
Name=Activity Monitor
Comment=Platform Resource and Process Monitor
Exec=/usr/bin/tinexus-monitor
Icon=tinexus-monitor
Terminal=false
Type=Application
Categories=System;Monitor;Core;
EOF

cat > "$APPS_DIR/usr/share/applications/tinexus-settings.desktop" << 'EOF'
[Desktop Entry]
Name=Settings
Comment=Tinexus System Settings
Exec=/usr/bin/tinexus-settings-ui
Icon=tinexus-settings
Terminal=false
Type=Application
Categories=System;Settings;
EOF

# NoDisplay desktop entry matching Qt/xdg-desktop-portal app ID (KI-097)
cat > "$APPS_DIR/usr/share/applications/io.tinexus.shell.Settings.desktop" << 'EOF'
[Desktop Entry]
Name=Settings
Comment=Tinexus System Settings
Exec=/usr/bin/tinexus-settings-ui
Icon=tinexus-settings
Terminal=false
Type=Application
NoDisplay=true
EOF

cat > "$APPS_DIR/usr/share/applications/tinexus-terminal.desktop" << 'EOF'
[Desktop Entry]
Name=Tinexus Terminal
Comment=Default GPU Wayland Terminal
Exec=/usr/bin/tinexus-terminal
Icon=utilities-terminal
Terminal=false
Type=Application
Categories=System;TerminalEmulator;Core;
Actions=new-window;

[Desktop Action new-window]
Name=New Window
Exec=/usr/bin/tinexus-terminal
EOF

cat > "$APPS_DIR/usr/share/applications/tinexus-app-installer.desktop" << 'EOF'
[Desktop Entry]
Name=App Installer
Comment=Install and manage Tinexus applications
Exec=/usr/bin/tinexus-app-installer --install %f
Icon=system-software-install
Terminal=false
Type=Application
NoDisplay=true
MimeType=application/x-compressed-tar;application/x-xz-compressed-tar;application/x-bzip-compressed-tar;application/x-zstd-compressed-tar;application/x-tar;application/vnd.appimage;application/vnd.debian.binary-package;
Categories=System;Utility;
EOF

# foot already ships /usr/share/applications/foot.desktop; do not overwrite it.

if [ -f "$PROJECT_DIR/data/calamares/scripts/tinexus-installer" ]; then
    mkdir -p "$APPS_DIR/usr/bin"
    tr -d '\r' < "$PROJECT_DIR/data/calamares/scripts/tinexus-installer" > "$APPS_DIR/usr/bin/tinexus-installer"
    chmod 0755 "$APPS_DIR/usr/bin/tinexus-installer"
fi

# NOTE: /usr/share/applications/tinexus-installer.desktop is intentionally NOT shipped
# in tinexus-apps so installed systems never show "Install Tinexus OS" in the launcher.
# tools/build_release_iso.sh creates it exclusively inside the live ISO rootfs.

# Hide upstream calamares.desktop via /usr/local override (never mutates calamares-data file)
if [ -f "$PROJECT_DIR/data/applications/calamares-override.desktop" ]; then
    mkdir -p "$APPS_DIR/usr/local/share/applications"
    cp -f "$PROJECT_DIR/data/applications/calamares-override.desktop" "$APPS_DIR/usr/local/share/applications/calamares.desktop"
    chmod 0644 "$APPS_DIR/usr/local/share/applications/calamares.desktop"
fi

(cd "$APPS_DIR" && [ -d etc ] && find etc -type f | sort | sed 's|^|/|') > "$APPS_DIR/DEBIAN/conffiles" || true

cat > "$APPS_DIR/DEBIAN/postinst" << 'EOF_POSTINST'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || true
    fi
fi
exit 0
EOF_POSTINST
chmod 0755 "$APPS_DIR/DEBIAN/postinst"

stage_deb_copyright "tinexus-apps" "$APPS_DIR"
dpkg-deb --root-owner-group --build "$APPS_DIR" "$OUT_DEB_DIR/tinexus-apps_${VERSION}_amd64.deb"
success "Built tinexus-apps_${VERSION}_amd64.deb"

# ── 5. Package: tinexus-archive-keyring (public key + APT source) ────────────
# Never ship a throwaway/test key or enable tinexus.sources without a real key.
ALLOW_TEST_KEYRING="${ALLOW_TEST_KEYRING:-0}"
if [ -f "$KEYRING_FILE" ] && [ -f "$APT_SOURCES_FILE" ]; then
    if grep -qaE 'PRIVATE KEY|secring' "$KEYRING_FILE" 2>/dev/null; then
        fatal "REFUSING to package $KEYRING_FILE: appears to contain private key material!"
    fi
    if command -v gpg >/dev/null 2>&1; then
        kr_uids="$(gpg --show-keys --with-colons "$KEYRING_FILE" 2>/dev/null | awk -F: '/^uid:/ {print $10}')"
        [ -n "$kr_uids" ] || fatal "REFUSING to package $KEYRING_FILE: not a valid OpenPGP public keyring!"
        if [ "$ALLOW_TEST_KEYRING" -ne 1 ] && printf '%s\n' "$kr_uids" | grep -qiE 'throwaway|untrusted|example\.invalid|example\.com|localhost|dummy|fake|temp|test[- ]key'; then
            fatal "REFUSING to package $KEYRING_FILE: UID looks like a test/throwaway key ($kr_uids). Use your real release key."
        fi
    fi
    info "Building tinexus-archive-keyring_${VERSION}_all.deb (suite: ${TINEXUS_APT_SUITE})..."
    KR_DIR="$WORK_DIR/tinexus-archive-keyring"
    mkdir -p "$KR_DIR/DEBIAN" "$KR_DIR/usr/share/keyrings" "$KR_DIR/etc/apt/sources.list.d"
    install -m 0644 "$KEYRING_FILE" "$KR_DIR/usr/share/keyrings/tinexus-archive-keyring.gpg"
    sed "s|^Suites:[[:space:]].*|Suites: ${TINEXUS_APT_SUITE}|" "$APT_SOURCES_FILE" > "$KR_DIR/etc/apt/sources.list.d/tinexus.sources"
    chmod 0644 "$KR_DIR/etc/apt/sources.list.d/tinexus.sources"
    grep -qx "Suites: ${TINEXUS_APT_SUITE}" "$KR_DIR/etc/apt/sources.list.d/tinexus.sources" \
        || fatal "Failed to set Suites: ${TINEXUS_APT_SUITE} in tinexus.sources!"
    cat > "$KR_DIR/DEBIAN/control" << EOF
Package: tinexus-archive-keyring
Version: ${VERSION}
Section: misc
Priority: optional
Architecture: all
Depends: apt, ca-certificates
Maintainer: Abhishek Gour <abhishek@tinexus.in>
Description: Tinexus OS APT archive signing public key and source list
 Installs the Tinexus OS archive public signing key and default ${TINEXUS_APT_SUITE}
 APT source configuration (apt.tinexus.in).
EOF
    cat > "$KR_DIR/DEBIAN/conffiles" << 'EOF_CONF'
/etc/apt/sources.list.d/tinexus.sources
EOF_CONF
    stage_deb_copyright "tinexus-archive-keyring" "$KR_DIR"
    dpkg-deb --root-owner-group --build "$KR_DIR" "$OUT_DEB_DIR/tinexus-archive-keyring_${VERSION}_all.deb"
    success "Built tinexus-archive-keyring_${VERSION}_all.deb"
elif [ "$REQUIRE_KEYRING" -eq 1 ]; then
    fatal "REQUIRE_KEYRING=1 but KEYRING_FILE ($KEYRING_FILE) or APT_SOURCES_FILE ($APT_SOURCES_FILE) is missing!"
else
    info "Skipping tinexus-archive-keyring (no public keyring at $KEYRING_FILE yet)."
fi

echo ""
success "All Tinexus Debian packages generated in $OUT_DEB_DIR:"
ls -lh "$OUT_DEB_DIR"/*.deb
