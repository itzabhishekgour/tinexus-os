#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Ensure every external runtime Depends package declared by Tinexus .deb packages
# (or tools/package_tinexus_debs.sh) is installed inside a target rootfs BEFORE
# running `dpkg -i` on the Tinexus packages.
#
# Usage:
#   check_deb_depends.sh [--install] [--check-only] [--from-script <path>] <rootfs> [deb...]
#
# With --install: installs any missing packages via apt-get inside <rootfs>, then
# re-verifies and exits non-zero if any remain missing.
# With --check-only: never modifies <rootfs>; exits non-zero if any are missing.
# Pass "/" as <rootfs> to inspect the current host without chroot.

set -euo pipefail

MODE="check"
FROM_SCRIPT=""
while [ $# -gt 0 ]; do
    case "$1" in
        --install) MODE="install"; shift ;;
        --check-only) MODE="check"; shift ;;
        --from-script) FROM_SCRIPT="$2"; shift 2 ;;
        --) shift; break ;;
        *) break ;;
    esac
done

[ $# -ge 1 ] || { echo "Usage: $0 [--install|--check-only] [--from-script <script>] <rootfs> [deb...]" >&2; exit 2; }
ROOTFS="$1"
shift

raw_deps=""
if [ -n "$FROM_SCRIPT" ]; then
    [ -f "$FROM_SCRIPT" ] || { echo "[FATAL] Script not found: $FROM_SCRIPT" >&2; exit 1; }
    raw_deps="$(grep '^Depends:' "$FROM_SCRIPT" | sed 's/^Depends:[[:space:]]*//' | tr '\n' ',')"
fi
for deb in "$@"; do
    [ -f "$deb" ] || { echo "[FATAL] Deb not found: $deb" >&2; exit 1; }
    d="$(dpkg-deb -f "$deb" Depends 2>/dev/null || true)"
    raw_deps="${raw_deps}, ${d}"
done

# Normalize comma-separated Depends into unique external package names (skip tinexus-* and alternatives keep first)
declare -A seen=()
pkgs=()
IFS=',' read -ra tokens <<< "$raw_deps"
for tok in "${tokens[@]}"; do
    # Strip alternatives (keep first candidate), version constraints, and whitespace
    tok="${tok%%|*}"
    tok="${tok%%(*}"
    tok="${tok%%:*}"
    pkg="$(echo "$tok" | tr -d '[:space:]')"
    [ -z "$pkg" ] && continue
    case "$pkg" in
        tinexus-*|\$*) continue ;;
    esac
    if [ -z "${seen[$pkg]:-}" ]; then
        seen["$pkg"]=1
        pkgs+=("$pkg")
    fi
done

[ ${#pkgs[@]} -gt 0 ] || { echo "[INFO] No external Depends found."; exit 0; }

run_in_root() {
    if [ "$ROOTFS" = "/" ]; then
        "$@"
    else
        chroot "$ROOTFS" env -i \
            DEBIAN_FRONTEND=noninteractive \
            PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            "$@"
    fi
}

find_missing() {
    local missing=()
    for p in "${pkgs[@]}"; do
        local st
        st="$(run_in_root dpkg-query -W -f='${db:Status-Abbrev}' "$p" 2>/dev/null || true)"
        case "$st" in
            ii*) ;;
            *) missing+=("$p") ;;
        esac
    done
    printf '%s\n' "${missing[@]}"
}

mapfile -t missing < <(find_missing | sed '/^$/d')
if [ ${#missing[@]} -eq 0 ]; then
    echo "[OK] All ${#pkgs[@]} external Tinexus Depends packages are installed in ${ROOTFS}."
    exit 0
fi

echo "[INFO] Missing ${#missing[@]} Tinexus Depends package(s) in ${ROOTFS}: ${missing[*]}"
if [ "$MODE" = "check" ]; then
    exit 1
fi

run_in_root apt-get -o Dpkg::Use-Pty=false update </dev/null || true
run_in_root apt-get -o Dpkg::Use-Pty=false install -y --no-install-recommends "${missing[@]}" </dev/null

mapfile -t still_missing < <(find_missing | sed '/^$/d')
if [ ${#still_missing[@]} -ne 0 ]; then
    echo "[FATAL] Still missing required Tinexus Depends package(s) in ${ROOTFS}: ${still_missing[*]}" >&2
    exit 1
fi
echo "[OK] Installed and verified all ${#pkgs[@]} external Tinexus Depends packages in ${ROOTFS}."
