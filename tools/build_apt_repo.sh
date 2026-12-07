#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus Platform — Signed Static APT Repository Generator
# Produces a CDN / GitHub-Pages-ready APT repository under build/apt-repo/
# Usage:
#   TINEXUS_GPG_KEY="<gpg-key-id-or-email>" VERSION=0.1.0 bash tools/build_apt_repo.sh
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="${PROJECT_DIR:-$(dirname "$SCRIPT_DIR")}"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
BIN_DIR="${BIN_DIR:-$BUILD_DIR/clean_cmake/bin}"
LIB_DIR="${LIB_DIR:-$BUILD_DIR/clean_cmake/lib}"
DEFAULT_VERSION="$(tr -d '[:space:]' < "$PROJECT_DIR/VERSION" 2>/dev/null || echo 0.1.0)"
VERSION="${VERSION:-$DEFAULT_VERSION}"
DEB_DIR="$BUILD_DIR/debs"
REPO_DIR="${1:-$BUILD_DIR/apt-repo}"
DIST="stable"
COMP="main"
ARCH="amd64"

if [ -z "${TINEXUS_GPG_KEY:-}" ]; then
    echo "[ERROR] TINEXUS_GPG_KEY environment variable must be set to your GPG key ID or email." >&2
    exit 1
fi

if ! command -v gpg >/dev/null 2>&1; then
    echo "[ERROR] gpg is required to sign APT repository metadata." >&2
    exit 1
fi

if [ ! -d "$BIN_DIR" ]; then
    BIN_DIR="$BUILD_DIR/bin"
    LIB_DIR="$BUILD_DIR/lib"
fi

echo "[INFO] Building Tinexus v${VERSION} .deb packages..."
BIN_DIR="$BIN_DIR" LIB_DIR="$LIB_DIR" VERSION="$VERSION" \
    bash "$SCRIPT_DIR/package_tinexus_debs.sh" "$DEB_DIR"

echo "[INFO] Staging static APT repository layout at $REPO_DIR..."
rm -rf "$REPO_DIR"
POOL_DIR="$REPO_DIR/pool/$COMP/t/tinexus"
DIST_DIR="$REPO_DIR/dists/$DIST"
BIN_META="$DIST_DIR/$COMP/binary-$ARCH"
mkdir -p "$POOL_DIR" "$BIN_META"

cp -f "$DEB_DIR"/*.deb "$POOL_DIR/"

(
    cd "$REPO_DIR"
    dpkg-scanpackages --multiversion "pool" > "$BIN_META/Packages"
    gzip -9c "$BIN_META/Packages" > "$BIN_META/Packages.gz"
    xz -c "$BIN_META/Packages" > "$BIN_META/Packages.xz"

    apt-ftparchive \
        -o "APT::FTPArchive::Release::Origin=Tinexus" \
        -o "APT::FTPArchive::Release::Label=Tinexus OS Official" \
        -o "APT::FTPArchive::Release::Suite=$DIST" \
        -o "APT::FTPArchive::Release::Codename=$DIST" \
        -o "APT::FTPArchive::Release::Architectures=$ARCH" \
        -o "APT::FTPArchive::Release::Components=$COMP" \
        -o "APT::FTPArchive::Release::Description=Official Tinexus OS OTA Package Repository" \
        release "$DIST_DIR" > "$DIST_DIR/Release"
)

echo "[INFO] Signing APT Release metadata with GPG key: $TINEXUS_GPG_KEY"
gpg --batch --yes --default-key "$TINEXUS_GPG_KEY" -abs -o "$DIST_DIR/Release.gpg" "$DIST_DIR/Release"
gpg --batch --yes --default-key "$TINEXUS_GPG_KEY" --clearsign -o "$DIST_DIR/InRelease" "$DIST_DIR/Release"
gpg --batch --yes --export "$TINEXUS_GPG_KEY" > "$REPO_DIR/tinexus-archive-keyring.gpg"

cat > "$REPO_DIR/tinexus.list.example" << EOF_SRC
# Place in /etc/apt/sources.list.d/tinexus.list once hosted (e.g. GitHub Pages / Cloudflare R2):
# deb [signed-by=/etc/apt/trusted.gpg.d/tinexus-archive-keyring.gpg] ${TINEXUS_APT_URL:-https://apt.tinexus.in/} stable main
EOF_SRC

echo "[SUCCESS] Static APT repository ready at: $REPO_DIR"
