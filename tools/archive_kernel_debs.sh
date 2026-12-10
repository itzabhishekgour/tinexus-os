#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Download and checksum pinned kernel/firmware .deb packages outside the git repo.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

usage() {
    cat <<EOF
Usage: bash "$0" [KERNEL_VERSION]

Downloads linux-image-<ver>, linux-modules-<ver>, linux-image-generic, and
firmware .deb packages into KERNEL_ARCHIVE_DIR (default: \$HOME/kernel-archive/<ver>)
and generates/verifies SHA256SUMS.

Options:
  KERNEL_VERSION        Kernel release string (default: \$KVER or \$PROJECT_DIR/KERNEL_VERSION)
  KERNEL_ARCHIVE_DIR    Destination directory outside repo (default: \$HOME/kernel-archive/<ver>)
  KERNEL_FIRMWARE_PKGS  Space-separated override for firmware package list
  -h, --help            Show this help message
EOF
}

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    usage
    exit 0
fi

RAW_KVER="${1:-${KVER:-}}"
if [ -z "$RAW_KVER" ] && [ -f "$PROJECT_DIR/KERNEL_VERSION" ]; then
    RAW_KVER="$(tr -d '[:space:]' < "$PROJECT_DIR/KERNEL_VERSION" 2>/dev/null || true)"
fi

if [ "$RAW_KVER" = "latest" ]; then
    if [ -d /lib/modules ]; then
        RAW_KVER="$(find /lib/modules -mindepth 1 -maxdepth 1 -type d -printf '%f\n' 2>/dev/null | sort -V -r | head -n 1 || true)"
    fi
    if [ -z "$RAW_KVER" ] || [ "$RAW_KVER" = "latest" ]; then
        RAW_KVER="$(uname -r 2>/dev/null || true)"
    fi
fi

KVER="$RAW_KVER"
if [ -z "$KVER" ]; then
    echo "[FATAL] Kernel version not specified (pass arg, set KVER, or create $PROJECT_DIR/KERNEL_VERSION)." >&2
    exit 1
fi

ARCHIVE_DIR="${KERNEL_ARCHIVE_DIR:-$HOME/kernel-archive/$KVER}"
mkdir -p "$ARCHIVE_DIR"

echo "[INFO] Archiving kernel packages for '$KVER' into '$ARCHIVE_DIR'..."

DEFAULT_FIRMWARE_PKGS=(
    "linux-firmware"
    "linux-firmware-intel-graphics"
    "linux-firmware-intel-misc"
    "linux-firmware-intel-wireless"
    "linux-firmware-mediatek"
    "linux-firmware-nvidia-graphics"
    "linux-firmware-realtek"
    "linux-firmware-amd-graphics"
    "linux-firmware-amd-misc"
    "linux-firmware-broadcom-wireless"
    "linux-firmware-misc"
)

if [ -n "${KERNEL_FIRMWARE_PKGS:-}" ]; then
    read -r -a FIRMWARE_PKGS <<< "$KERNEL_FIRMWARE_PKGS"
else
    FIRMWARE_PKGS=("${DEFAULT_FIRMWARE_PKGS[@]}")
fi

PKGS=(
    "linux-image-$KVER"
    "linux-modules-$KVER"
    "linux-image-generic"
    "${FIRMWARE_PKGS[@]}"
)

(
    cd "$ARCHIVE_DIR"
    for pkg in "${PKGS[@]}"; do
        echo "[INFO] Downloading $pkg..."
        apt-get download "$pkg"
    done
    rm -f SHA256SUMS
    sha256sum -- *.deb > SHA256SUMS
    sha256sum -c SHA256SUMS
)

echo "[SUCCESS] Kernel .deb archive ready at: $ARCHIVE_DIR"
