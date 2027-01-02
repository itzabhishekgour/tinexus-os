#!/usr/bin/env bash
# Copyright (c) 2026 Abhishek Gour
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus Platform — Real Hybrid Bootable ISO Builder (Production Grade)
#
# CRITICAL HARDWARE DRIVERS & FIRMWARE PRESERVATION LIST:
# DO NOT REMOVE the following modules or firmware without explicit architectural review:
# 1. Laptop Input / Touchpad (ASUS TUF / Intel LPSS / AMD I2C / Synaptics / ELAN):
#    - pinctrl-cannonlake, pinctrl-amd, intel-lpss, intel-lpss-pci
#    - i2c-designware-core, i2c-designware-pci, i2c-hid, i2c-hid-acpi
#    - hid-multitouch, psmouse, hid, hid-generic, usbhid, evdev
# 2. Wi-Fi / Networking:
#    - mt7921e, mt7921-common, iwlwifi, iwlmvm, rtw88_8821ce, rtw89_8852be
#    - All matching firmware under /lib/firmware (mediatek, intel, rtw88, rtw89)
# 3. Audio:
#    - snd-hda-intel, snd-hda-codec-realtek, snd-soc-sof, virtio_snd
#    - /etc/asound.conf targeting analog card (defaults.pcm.card, defaults.ctl.card)
# 4. Display / Graphics:
#    - i915, amdgpu, nouveau, bochs, virtio-gpu
#    - Intel DMC/GuC/HuC firmware under /lib/firmware/i915
#
# REQUIREMENTS before running:
#   1. build/kernel/vmlinuz      — Tinexus kernel image
#   2. build/kernel/initramfs.img — Tinexus initramfs (optional; built here if absent)
#   3. Host packages: xorriso squashfs-tools grub-efi-amd64-bin grub-pc-bin dosfstools mtools cpio gzip
#
# USAGE: bash build_release_iso.sh [--smoke-test]
# ==============================================================================
set -e -u -o pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="${PROJECT_DIR:-$(dirname "$SCRIPT_DIR")}"
# shellcheck source=initramfs_module_closure.sh
source "$SCRIPT_DIR/initramfs_module_closure.sh"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
RELEASE_BUILD_DIR="$BUILD_DIR/release_iso"
RELEASE_BIN_DIR="$RELEASE_BUILD_DIR/bin"
RELEASE_LIB_DIR="$RELEASE_BUILD_DIR/lib"
CHROOT_TOOLCHAIN_DIR="${CHROOT_TOOLCHAIN_DIR:-/mnt/rootfs}"
KERNEL_DIR="$BUILD_DIR/kernel"
OUTPUT_ISO="$BUILD_DIR/Tinexus-x86_64.iso"
ROOTFS_DIR="/var/tmp/tinexus_rootfs"
ISO_TREE="/var/tmp/tinexus_iso_tree"
WORK_DIR="/var/tmp/tinexus_iso_work"
SRC_BIND_MNT=""
CLEANUP_ABORTED=0

export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$PROJECT_DIR" log -1 --format=%ct 2>/dev/null || date -u +%s)}"

SMOKE_TEST=0
if [[ "${1:-}" == "--smoke-test" ]]; then
    SMOKE_TEST=1
fi

# ── Logging ───────────────────────────────────────────────────────────────────
info()    { echo -e "\e[1;34m[INFO]\e[0m $1"; }
success() { echo -e "\e[1;32m[SUCCESS]\e[0m $1"; }
warn()    { echo -e "\e[1;33m[WARN]\e[0m $1"; }
error()   { echo -e "\e[1;31m[ERROR]\e[0m $1"; }
fatal()   { echo -e "\e[1;31m[FATAL]\e[0m $1"; exit 1; }

if [ -z "${TINEXUS_APT_SUITE:-}" ]; then
    fatal "TINEXUS_APT_SUITE must be explicitly set to 'stable' or 'testing' (no default)."
fi
case "$TINEXUS_APT_SUITE" in
    stable|testing) ;;
    *) fatal "TINEXUS_APT_SUITE must be 'stable' or 'testing' (got: $TINEXUS_APT_SUITE)" ;;
esac

if [ -z "${ENABLE_TINEXUS_APT:-}" ]; then
    fatal "ENABLE_TINEXUS_APT must be explicitly set to '0' or '1' (no default)."
fi
case "$ENABLE_TINEXUS_APT" in
    0|1) ;;
    *) fatal "ENABLE_TINEXUS_APT must be '0' or '1' (got: $ENABLE_TINEXUS_APT)" ;;
esac

# ── Cleanup ───────────────────────────────────────────────────────────────────
unmount_src_bind() {
    if [ -n "${SRC_BIND_MNT:-}" ] && mountpoint -q "$SRC_BIND_MNT"; then
        if ! umount "$SRC_BIND_MNT"; then
            error "Failed to unmount $SRC_BIND_MNT — refusing to delete any directory!"
            CLEANUP_ABORTED=1
            return 1
        fi
        rmdir "$SRC_BIND_MNT" 2>/dev/null || true
        SRC_BIND_MNT=""
    fi
    return 0
}

cleanup() {
    unmount_src_bind || return 1
    if [ "$CLEANUP_ABORTED" -eq 0 ] && [ -n "${WORK_DIR:-}" ]; then
        rm -rf "$WORK_DIR"
    fi
}

on_signal() {
    cleanup || exit 1
    trap - EXIT INT TERM
    exit 1
}

trap cleanup EXIT
trap on_signal INT TERM

# ── Chroot Release CMake Build (No Host Fallback) ─────────────────────────────
build_release_binaries() {
    info "Building all Tinexus release binaries inside chroot toolchain ($CHROOT_TOOLCHAIN_DIR)..."

    [ -n "${PROJECT_DIR:-}" ] || fatal "PROJECT_DIR is empty!"
    [ -d "$PROJECT_DIR" ] || fatal "PROJECT_DIR does not exist: $PROJECT_DIR"

    local expected_build_dir="$PROJECT_DIR/build/release_iso"
    if [ -z "${RELEASE_BUILD_DIR:-}" ] || [ "$RELEASE_BUILD_DIR" != "$expected_build_dir" ]; then
        fatal "Safety guard failed: RELEASE_BUILD_DIR ('$RELEASE_BUILD_DIR') != '$expected_build_dir'"
    fi

    rm -rf -- "$RELEASE_BUILD_DIR"
    mkdir -p "$RELEASE_BUILD_DIR"

    if [ ! -x "$CHROOT_TOOLCHAIN_DIR/usr/bin/cmake" ] || [ ! -x "$CHROOT_TOOLCHAIN_DIR/usr/bin/g++" ]; then
        if [ -f "$PROJECT_DIR/tools/ensure_mounts.sh" ]; then
            bash "$PROJECT_DIR/tools/ensure_mounts.sh" || fatal "ensure_mounts.sh failed while preparing chroot toolchain"
        elif [ -f "/workspace/tools/ensure_mounts.sh" ]; then
            bash "/workspace/tools/ensure_mounts.sh" || fatal "ensure_mounts.sh failed while preparing chroot toolchain"
        fi
    fi

    [ -x "$CHROOT_TOOLCHAIN_DIR/usr/bin/cmake" ] || fatal "Chroot cmake missing at $CHROOT_TOOLCHAIN_DIR/usr/bin/cmake (host fallback disabled)"
    [ -x "$CHROOT_TOOLCHAIN_DIR/usr/bin/g++" ]   || fatal "Chroot g++ missing at $CHROOT_TOOLCHAIN_DIR/usr/bin/g++ (host fallback disabled)"

    local chroot_src="/mnt/tinexus_release_src"
    local bind_target="$CHROOT_TOOLCHAIN_DIR$chroot_src"
    if mountpoint -q "$bind_target"; then
        fatal "Bind mount target is already mounted: $bind_target (aborting)"
    fi

    mkdir -p "$bind_target"
    mount --bind "$PROJECT_DIR" "$bind_target" || fatal "Failed to bind-mount $PROJECT_DIR to $bind_target"
    SRC_BIND_MNT="$bind_target"

    chroot "$CHROOT_TOOLCHAIN_DIR" /usr/bin/env \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        cmake -S "$chroot_src" -B "$chroot_src/build/release_iso" \
              -DCMAKE_BUILD_TYPE=Release \
              -DENABLE_LEGACY_IPCD=ON \
              -DBUILD_TESTING=OFF || fatal "CMake configure failed inside chroot toolchain!"

    chroot "$CHROOT_TOOLCHAIN_DIR" /usr/bin/env \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        cmake --build "$chroot_src/build/release_iso" -j"$(nproc)" || fatal "CMake build failed inside chroot toolchain!"

    unmount_src_bind || fatal "Failed to unmount $bind_target after build — refusing to continue!"

    [ -f "$RELEASE_BIN_DIR/tinexus-shell" ] || fatal "tinexus-shell missing from $RELEASE_BIN_DIR after release build!"
    [ -f "$RELEASE_BIN_DIR/tinexus-splash" ] || fatal "tinexus-splash missing from $RELEASE_BIN_DIR after release build!"
    [ -e "$RELEASE_LIB_DIR/libtinexus_common.so.0" ] || fatal "libtinexus_common.so.0 missing from $RELEASE_LIB_DIR after release build!"
    success "Clean Release CMake build completed into $RELEASE_BUILD_DIR."
}

# ── Environment Verification ──────────────────────────────────────────────────
verify_env() {
    info "Verifying host toolchain..."
    local missing=()
    for tool in xorriso mksquashfs grub-mkimage mkfs.vfat mcopy mmd cpio gzip sha256sum file; do
        if ! command -v "$tool" &>/dev/null; then missing+=("$tool"); fi
    done
    if [ ${#missing[@]} -ne 0 ]; then
        fatal "Missing tools: ${missing[*]}\nInstall: sudo apt install xorriso squashfs-tools grub-efi-amd64-bin grub-pc-bin dosfstools mtools"
    fi

    export GRUB_EFI_MODS="/usr/lib/grub/x86_64-efi"
    export GRUB_BIOS_MODS="/usr/lib/grub/i386-pc"
    [ -d "$GRUB_EFI_MODS" ] || fatal "GRUB EFI module directory missing: $GRUB_EFI_MODS"
    [ -d "$GRUB_BIOS_MODS" ] || fatal "GRUB BIOS module directory missing: $GRUB_BIOS_MODS"

    # Resolve kernel version: pinned via KERNEL_VERSION file/env, or KERNEL_VERSION=latest for dev builds.
    # Actual kernel/modules/initrd are installed via apt inside the target rootfs (linux-image-generic + dracut).
    export KERNEL_SPEC=""
    if [ -n "${KERNEL_VERSION:-}" ]; then
        KERNEL_SPEC="$KERNEL_VERSION"
    elif [ -f "$PROJECT_DIR/KERNEL_VERSION" ]; then
        KERNEL_SPEC="$(tr -d '[:space:]' < "$PROJECT_DIR/KERNEL_VERSION" 2>/dev/null || true)"
    fi
    [ -n "$KERNEL_SPEC" ] || fatal "KERNEL_VERSION not specified (missing $PROJECT_DIR/KERNEL_VERSION and KERNEL_VERSION env var)"

    export KVER
    if [ "$KERNEL_SPEC" != "latest" ]; then
        if [ -n "${KVER:-}" ] && [ "$KVER" != "$KERNEL_SPEC" ]; then
            fatal "Conflicting kernel versions: KVER='$KVER' != pinned KERNEL_VERSION='$KERNEL_SPEC'"
        fi
        KVER="$KERNEL_SPEC"
        info "Using strict pinned ISO kernel version (KERNEL_VERSION): $KVER (will be installed via apt in rootfs)"
    else
        KVER=""
        info "Using KERNEL_VERSION=latest (dev mode; version will resolve from rootfs apt linux-image-generic)"
    fi

    success "Toolchain & Environment OK."
}

# ── RootFS Generation via Debootstrap & APT ───────────────────────────────────
build_rootfs() {
    info "Building Tinexus root filesystem using pure Ubuntu resolute minbase..."

    # Ensure any previous virtual mounts are unmounted before wiping
    umount -lf "$ROOTFS_DIR/dev/pts" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/dev" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/sys" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/proc" 2>/dev/null || true

    rm -rf "$ROOTFS_DIR" "$ISO_TREE" "$WORK_DIR"
    mkdir -p "$ROOTFS_DIR"

    local suite="resolute"
    local mirror="http://archive.ubuntu.com/ubuntu/"
    local minbase_cache="$PROJECT_DIR/build/minbase-resolute.tar.gz"

    if [ -f "$minbase_cache" ]; then
        info "Unpacking cached Ubuntu resolute minbase from $minbase_cache..."
        tar -xzf "$minbase_cache" -C "$ROOTFS_DIR"
    else
        info "Running debootstrap --variant=minbase $suite..."
        debootstrap --variant=minbase "$suite" "$ROOTFS_DIR" "$mirror"
        info "Caching pristine minbase to $minbase_cache..."
        mkdir -p "$PROJECT_DIR/build"
        tar -czf "$minbase_cache" -C "$ROOTFS_DIR" .
    fi

    info "Configuring APT sources, DNS, and keyrings..."
    if [ -f /usr/share/keyrings/ubuntu-archive-keyring.gpg ]; then
        mkdir -p "$ROOTFS_DIR/usr/share/keyrings"
        cp -L /usr/share/keyrings/ubuntu-archive-keyring.gpg "$ROOTFS_DIR/usr/share/keyrings/"
    fi

    # Configure DNS in rootfs for apt inside chroot
    cp -L /etc/resolv.conf "$ROOTFS_DIR/etc/resolv.conf"

    # Configure APT sources for Ubuntu resolute
    mkdir -p "$ROOTFS_DIR/etc/apt/sources.list.d"
    cat > "$ROOTFS_DIR/etc/apt/sources.list.d/ubuntu.sources" << 'EOF_APT'
Types: deb
URIs: http://archive.ubuntu.com/ubuntu/
Suites: resolute resolute-updates resolute-security
Components: main restricted universe multiverse
Signed-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg
EOF_APT

    # Blank out legacy sources.list
    > "$ROOTFS_DIR/etc/apt/sources.list"

    # Retry transient CDN/TLS drops (e.g. packages.mozilla.org EOF) and disable dpkg pty prompts
    mkdir -p "$ROOTFS_DIR/etc/apt/apt.conf.d"
    cat > "$ROOTFS_DIR/etc/apt/apt.conf.d/80tinexus-apt" << 'EOF_APT_CONF'
Acquire::Retries "5";
Dpkg::Use-Pty "false";
EOF_APT_CONF

    # Prevent daemons from auto-starting during apt install
    cat > "$ROOTFS_DIR/usr/sbin/policy-rc.d" << 'EOF_POLICY'
#!/bin/sh
exit 101
EOF_POLICY
    chmod +x "$ROOTFS_DIR/usr/sbin/policy-rc.d"

    # Bind mount virtual filesystems for chroot before installing ca-certificates
    info "Mounting proc, sys, dev into rootfs chroot..."
    mount --bind /proc "$ROOTFS_DIR/proc"
    mount --bind /sys "$ROOTFS_DIR/sys"
    mount --bind /dev "$ROOTFS_DIR/dev"
    mount --bind /dev/pts "$ROOTFS_DIR/dev/pts"

    # Install ca-certificates before adding HTTPS apt repositories (minbase has none)
    info "Bootstrapping ca-certificates inside chroot before HTTPS repos..."
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false update </dev/null
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false install -y --no-install-recommends ca-certificates </dev/null
    [ -s "$ROOTFS_DIR/etc/ssl/certs/ca-certificates.crt" ] || \
        fatal "ca-certificates bootstrap failed: $ROOTFS_DIR/etc/ssl/certs/ca-certificates.crt missing"

    # ── Mozilla Firefox APT Repository (native deb, no snap) ────────────────
    # Per Mozilla's official Ubuntu installation guide: packages.mozilla.org
    # Download and verify against Mozilla's pinned signing key fingerprint before trusting.
    info "Configuring Mozilla Firefox official APT repository..."
    mkdir -p "$ROOTFS_DIR/usr/share/keyrings"
    local MOZILLA_KEY="$ROOTFS_DIR/usr/share/keyrings/mozilla.gpg"
    local MOZILLA_KEY_FPR="35BAA0B33E9EB396F59CA838C0BA5CE6DC6315A3"
    local MOZILLA_KEY_TMP="${MOZILLA_KEY}.tmp"
    rm -f "$MOZILLA_KEY_TMP"
    if [ ! -f "$MOZILLA_KEY" ]; then
        if command -v wget >/dev/null 2>&1; then
            wget -qO "$MOZILLA_KEY_TMP" "https://packages.mozilla.org/apt/repo-signing-key.gpg" || \
                fatal "Failed to download Mozilla APT signing key"
        else
            curl -fsSL "https://packages.mozilla.org/apt/repo-signing-key.gpg" -o "$MOZILLA_KEY_TMP" || \
                fatal "Failed to download Mozilla APT signing key"
        fi
        if ! gpg --batch --show-keys --with-colons "$MOZILLA_KEY_TMP" 2>/dev/null \
                | awk -F: '/^fpr:/ {print $10}' | grep -Fxq "$MOZILLA_KEY_FPR"; then
            rm -f "$MOZILLA_KEY_TMP"
            fatal "Mozilla APT signing key fingerprint mismatch (expected $MOZILLA_KEY_FPR)"
        fi
        if grep -q "BEGIN PGP PUBLIC KEY BLOCK" "$MOZILLA_KEY_TMP"; then
            gpg --batch --yes --dearmor -o "$MOZILLA_KEY" "$MOZILLA_KEY_TMP"
            rm -f "$MOZILLA_KEY_TMP"
        else
            mv -f "$MOZILLA_KEY_TMP" "$MOZILLA_KEY"
        fi
        chmod 0644 "$MOZILLA_KEY"
    else
        if ! gpg --batch --show-keys --with-colons "$MOZILLA_KEY" 2>/dev/null \
                | awk -F: '/^fpr:/ {print $10}' | grep -Fxq "$MOZILLA_KEY_FPR"; then
            fatal "Existing Mozilla APT signing key $MOZILLA_KEY failed fingerprint check ($MOZILLA_KEY_FPR)"
        fi
    fi
    cat > "$ROOTFS_DIR/etc/apt/sources.list.d/mozilla.sources" << 'EOF_MOZ'
Types: deb
URIs: https://packages.mozilla.org/apt
Suites: mozilla
Components: main
Signed-By: /usr/share/keyrings/mozilla.gpg
EOF_MOZ
    # Pin Firefox from Mozilla repo above Ubuntu and block Ubuntu's transitional snap stub
    mkdir -p "$ROOTFS_DIR/etc/apt/preferences.d"
    cat > "$ROOTFS_DIR/etc/apt/preferences.d/mozilla-firefox" << 'EOF_PIN'
Package: *
Pin: origin packages.mozilla.org
Pin-Priority: 1001

Package: firefox*
Pin: release o=Ubuntu
Pin-Priority: -1
EOF_PIN
    if [ -f "$PROJECT_DIR/data/apt/tinexus-no-snap" ]; then
        cp -f "$PROJECT_DIR/data/apt/tinexus-no-snap" "$ROOTFS_DIR/etc/apt/preferences.d/tinexus-no-snap"
        chmod 0644 "$ROOTFS_DIR/etc/apt/preferences.d/tinexus-no-snap"
    fi
    info "Mozilla Firefox APT repository configured (fingerprint verified: $MOZILLA_KEY_FPR)."

    local -a KERNEL_APT_PKGS=()
    if [ "$KERNEL_SPEC" = "latest" ]; then
        KERNEL_APT_PKGS=(linux-image-generic dracut linux-firmware firmware-sof-signed)
    else
        KERNEL_APT_PKGS=("linux-image-${KERNEL_SPEC}" "linux-modules-${KERNEL_SPEC}" dracut linux-firmware firmware-sof-signed)
    fi

    # APT package list to install inside chroot
    info "Running apt-get update and installing runtime packages inside chroot..."
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false update </dev/null

    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false install -y --no-install-recommends \
            systemd systemd-sysv libpam-systemd systemd-coredump libnss-myhostname chrony util-linux-extra \
            udev kmod dbus dbus-daemon seatd \
            iproute2 net-tools iputils-ping pciutils \
            network-manager wpasupplicant iw rfkill wireless-regdb curl ca-certificates \
            bluez upower power-profiles-daemon usbmuxd usb-modeswitch usb-modeswitch-data \
            pkexec libpolkit-qt6-1-1 packagekit \
            fuse3 libfuse3-4 busybox sudo locales \
            alsa-utils alsa-ucm-conf libasound2t64 brightnessctl \
            mesa-va-drivers mesa-vulkan-drivers libgl1-mesa-dri \
            libegl-mesa0 libgbm1 \
            libwayland-client0 libwayland-server0 libwayland-cursor0 libwayland-egl1 \
            libxkbcommon0 libpixman-1-0 libinput10 libseat1 \
            libwlroots-0.19 libliftoff0 liblayershellqtinterface6 layer-shell-qt \
            libxcb-errors0 libxcb-ewmh2 libxcb-icccm4 libvterm0 \
            qt6-wayland libqt6core6t64 libqt6gui6 libqt6qml6 libqt6quick6 libqt6opengl6 \
            libqt6quicktemplates2-6 libqt6quickcontrols2-6 \
            qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
            qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtquick-dialogs \
            qml6-module-qtquick-effects qml6-module-qtquick-shapes qml6-module-qtcore \
            qt6-svg-plugins qt6-image-formats-plugins \
            qtwayland5 qt5ct \
            foot fonts-inter fonts-jetbrains-mono fonts-dejavu-core fonts-liberation fonts-noto-core fonts-noto-cjk fonts-noto-color-emoji fontconfig \
            papirus-icon-theme librsvg2-common gtk-update-icon-cache \
            libpam-runtime libpam-modules sddm \
            isc-dhcp-client procps libcap2-bin \
            parted e2fsprogs dosfstools squashfs-tools rsync efibootmgr btrfs-progs grub-efi-amd64-bin grub-pc-bin \
            calamares calamares-settings-ubuntu-common \
            "${KERNEL_APT_PKGS[@]}" \
            xdg-desktop-portal xdg-desktop-portal-wlr xdg-desktop-portal-gtk \
            pipewire pipewire-pulse pipewire-alsa libspa-0.2-bluetooth libspa-0.2-libcamera pulseaudio-utils libpulse0 libasound2-plugins wireplumber rtkit \
            grim slurp wl-clipboard libnotify-bin xwayland \
            plymouth plymouth-label \
            vlc 7zip unzip zip xz-utils zstd \
            udisks2 udiskie exfatprogs ntfs-3g \
            gvfs gvfs-backends gvfs-fuse mtp-tools \
            gnome-keyring libpam-gnome-keyring \
            apparmor \
            firefox </dev/null

    # Verify native Mozilla Firefox package is installed (reject Ubuntu snap stub)
    local ff_status ff_ver
    ff_status="$(chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg -s firefox 2>/dev/null || true)"
    echo "$ff_status" | grep -q '^Status: install ok installed$' || \
        fatal "firefox package is not installed in rootfs!"
    ff_ver="$(printf '%s\n' "$ff_status" | awk -F': ' '/^Version:/ {print $2; exit}')"
    [ -n "$ff_ver" ] || fatal "Could not determine installed firefox version from dpkg -s firefox!"
    case "$ff_ver" in
        *snap*)
            fatal "Ubuntu snap-stub firefox installed (Version: $ff_ver); refusing non-Mozilla firefox package!"
            ;;
    esac
    if printf '%s\n' "$ff_status" | grep -qiE '^Maintainer:.*ubuntu'; then
        fatal "firefox package appears to be from Ubuntu instead of Mozilla (Version: $ff_ver)!"
    fi
    [ -e "$ROOTFS_DIR/usr/bin/firefox" ] || fatal "/usr/bin/firefox is missing in rootfs!"
    if grep -IqiE 'snap|snap install firefox|/snap/bin/firefox' "$ROOTFS_DIR/usr/bin/firefox" 2>/dev/null; then
        fatal "/usr/bin/firefox is the Ubuntu snap stub script!"
    fi
    info "Verified native Mozilla Firefox installed: $ff_ver"

    for req_pkg in apparmor packagekit wireless-regdb libspa-0.2-bluetooth libspa-0.2-libcamera rtkit chrony util-linux-extra alsa-ucm-conf libnss-myhostname fonts-noto-core fonts-noto-cjk fonts-noto-color-emoji plymouth plymouth-label "${KERNEL_APT_PKGS[@]}"; do
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            dpkg -s "$req_pkg" 2>/dev/null | grep -q '^Status: install ok installed$' || \
            fatal "Required package not installed in rootfs: $req_pkg"
    done
    [ -d "$ROOTFS_DIR/usr/share/alsa/ucm2" ] && [ -n "$(ls -A "$ROOTFS_DIR/usr/share/alsa/ucm2" 2>/dev/null)" ] || \
        fatal "alsa-ucm-conf UCM2 profiles directory (/usr/share/alsa/ucm2) is missing or empty!"
    info "Verified wireless-regdb, libspa-0.2-bluetooth, libspa-0.2-libcamera, rtkit, chrony, util-linux-extra, alsa-ucm-conf, libnss-myhostname, fonts-noto-core, fonts-noto-color-emoji, ${KERNEL_APT_PKGS[*]} installed."

    # Resolve & strictly validate kernel installed inside rootfs (one kernel for live ISO + installed system)
    local -a rootfs_kvers=()
    if [ -d "$ROOTFS_DIR/lib/modules" ]; then
        while IFS= read -r kdir; do
            [ -n "$kdir" ] && rootfs_kvers+=("$(basename "$kdir")")
        done < <(find "$ROOTFS_DIR/lib/modules" -mindepth 1 -maxdepth 1 -type d | sort -V -r)
    fi
    [ ${#rootfs_kvers[@]} -gt 0 ] || fatal "No kernel modules directory found in $ROOTFS_DIR/lib/modules after linux-image-generic install"
    if [ "$KERNEL_SPEC" != "latest" ]; then
        if [ ! -d "$ROOTFS_DIR/lib/modules/$KERNEL_SPEC" ] || [ ! -f "$ROOTFS_DIR/boot/vmlinuz-$KERNEL_SPEC" ]; then
            fatal "Kernel mismatch in pinned mode: expected KERNEL_VERSION='$KERNEL_SPEC', installed in rootfs: '${rootfs_kvers[*]}'"
        fi
        export KVER="$KERNEL_SPEC"
    else
        export KVER="${rootfs_kvers[0]}"
        info "Resolved latest rootfs apt kernel version: $KVER"
    fi

    export VMLINUZ="$ROOTFS_DIR/boot/vmlinuz-$KVER"
    [ -f "$VMLINUZ" ] || fatal "Rootfs kernel missing at $VMLINUZ"
    if file -b "$VMLINUZ" | grep -qi "ASCII\|text"; then
        fatal "$VMLINUZ appears to be a text file, not a real kernel."
    fi
    local vmlinuz_ver
    vmlinuz_ver="$(file -b "$VMLINUZ" | sed -n 's/.*version \([^ ]*\).*/\1/p')"
    [ -n "$vmlinuz_ver" ] || fatal "Could not detect kernel version from $VMLINUZ"
    [ "$vmlinuz_ver" = "$KVER" ] || fatal "Kernel version mismatch: vmlinuz reports '$vmlinuz_ver', expected '$KVER'"

    local test_mod
    test_mod="$(find "$ROOTFS_DIR/lib/modules/$KVER" -name "isofs.ko*" | head -n 1)"
    [ -n "$test_mod" ] || fatal "isofs.ko missing in rootfs modules ($ROOTFS_DIR/lib/modules/$KVER)"
    local vmag
    vmag="$(modinfo -F vermagic "$test_mod" 2>/dev/null | awk '{print $1}')"
    [ "$vmag" = "$KVER" ] || fatal "Rootfs module vermagic mismatch: $test_mod has '$vmag', expected '$KVER'"
    info "Verified rootfs kernel ($KVER) and module vermagic ($vmag)."

    local rootfs_mod_rel="/usr/lib/modules/$KVER/${test_mod#"$ROOTFS_DIR/lib/modules/$KVER/"}"
    [ -e "$ROOTFS_DIR$rootfs_mod_rel" ] || fatal "Resolved module path check missing: $rootfs_mod_rel"
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg -S "/boot/vmlinuz-$KVER" "$rootfs_mod_rel" /usr/lib/firmware/intel/sof || \
        fatal "Rootfs kernel, modules, or SOF firmware not owned by dpkg"

    mkdir -p "$KERNEL_DIR"
    cp -L "$VMLINUZ" "$KERNEL_DIR/vmlinuz"
    chmod 0644 "$KERNEL_DIR/vmlinuz"

    # Install optional multimedia codecs and Secure Boot signed bootloader packages if available
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false install -y --no-install-recommends \
            ffmpeg libavcodec-extra gstreamer1.0-libav intel-media-va-driver \
            shim-signed grub-efi-amd64-signed </dev/null || true

    # ── Firefox: Stage Wayland profile & Tinexus single-frame userChrome ────
    # Firefox profile lands in /etc/skel/.mozilla so every user inherits it
    info "Staging Firefox Wayland profile and Tinexus-themed userChrome.css..."
    local FF_PROFILE="$ROOTFS_DIR/etc/skel/.mozilla/firefox/tinexus.default"
    mkdir -p "$FF_PROFILE/chrome"

    # user.js — enable userChrome.css and configure Wayland environment
    cat > "$FF_PROFILE/user.js" << 'EOF_USERJS'
// Tinexus Firefox Profile — auto-applied on first launch
// Enable custom UI CSS
user_pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);
// Prefer Wayland (EGL) rendering
user_pref("gfx.webrender.enabled", true);
user_pref("media.ffmpeg.vaapi.enabled", true);
// Compact mode & live XDG Portal light/dark theme integration
user_pref("browser.uidensity", 1);
user_pref("browser.theme.toolbar-theme", 2);
user_pref("browser.theme.content-theme", 2);
user_pref("extensions.activeThemeID", "default-theme@mozilla.org");
user_pref("browser.tabs.inTitlebar", 1);
user_pref("browser.tabs.drawInTitlebar", true);
// Disable telemetry
user_pref("datareporting.healthreport.uploadEnabled", false);
user_pref("datareporting.policy.dataSubmissionEnabled", false);
EOF_USERJS

    # userChrome.css — Tinexus CSD window controls (Maximize, Minimize, Close) with SVG assets
    mkdir -p "$FF_PROFILE/chrome/assets"
    if [ -f "$PROJECT_DIR/data/firefox/userChrome.css" ]; then
        cp -f "$PROJECT_DIR/data/firefox/userChrome.css" "$FF_PROFILE/chrome/userChrome.css"
        chmod 0644 "$FF_PROFILE/chrome/userChrome.css"
    fi
    if [ -d "$PROJECT_DIR/data/gtk/assets" ]; then
        cp -f "$PROJECT_DIR/data/gtk/assets/"*.svg "$FF_PROFILE/chrome/assets/"
        chmod 0644 "$FF_PROFILE/chrome/assets/"*.svg
    fi

    # profiles.ini — tell Firefox to use this profile by default
    cat > "$ROOTFS_DIR/etc/skel/.mozilla/firefox/profiles.ini" << 'EOF_PROFILES'
[Profile0]
Name=tinexus
IsRelative=1
Path=tinexus.default
Default=1

[General]
StartWithLastProfile=1
Version=2
EOF_PROFILES

    # installs.ini — point default install to this profile
    cat > "$ROOTFS_DIR/etc/skel/.mozilla/firefox/installs.ini" << 'EOF_INSTALLS'
[Install]
Default=tinexus.default
Locked=1
EOF_INSTALLS

    # Firefox 162+ connects to native Wayland automatically when WAYLAND_DISPLAY is set;
    # do not overwrite /usr/share/applications/firefox.desktop (owned by firefox).
    success "Firefox Wayland profile and Tinexus userChrome.css staged into /etc/skel."

    # Pre-cache VLC and common test packages in apt cache
    info "Pre-caching all VLC deb packages inside rootfs apt archive cache..."
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false install -d -y --no-install-recommends vlc </dev/null || true

    # Build and package Tinexus .deb packages with monotonic version (clean apt upgrades)
    info "Generating Tinexus modular Debian packages..."
    rm -f "$PROJECT_DIR/build/debs"/tinexus-*.deb
    TINEXUS_BASE_VERSION="$(tr -d '[:space:]' < "$PROJECT_DIR/VERSION" 2>/dev/null || echo 0.1.0)"
    if git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --short HEAD >/dev/null 2>&1; then
        TINEXUS_DEB_VERSION="${TINEXUS_BASE_VERSION}+$(date -u +%Y%m%d).$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-list --count HEAD).g$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --short HEAD)"
    else
        TINEXUS_DEB_VERSION="$TINEXUS_BASE_VERSION"
    fi
    VERSION="$TINEXUS_DEB_VERSION" STRICT_PACKAGING=1 BUILD_FIRST=0 BIN_DIR="$RELEASE_BIN_DIR" LIB_DIR="$RELEASE_LIB_DIR" \
        TINEXUS_APT_SUITE="$TINEXUS_APT_SUITE" \
        bash "$PROJECT_DIR/tools/package_tinexus_debs.sh" "$PROJECT_DIR/build/debs"

    # Stage debs into chroot /tmp/debs and install cleanly via dpkg (no --force-overwrite)
    info "Installing Tinexus packages (${TINEXUS_DEB_VERSION}) inside chroot..."
    mkdir -p "$ROOTFS_DIR/tmp/debs"
    cp "$PROJECT_DIR/build/debs"/tinexus-*_"${TINEXUS_DEB_VERSION}"_*.deb "$ROOTFS_DIR/tmp/debs/"
    local deb_list=(
        "/tmp/debs/tinexus-core_${TINEXUS_DEB_VERSION}_amd64.deb"
        "/tmp/debs/tinexus-compositor_${TINEXUS_DEB_VERSION}_amd64.deb"
        "/tmp/debs/tinexus-desktop_${TINEXUS_DEB_VERSION}_amd64.deb"
        "/tmp/debs/tinexus-apps_${TINEXUS_DEB_VERSION}_amd64.deb"
    )
    # Only install tinexus-archive-keyring (enabling tinexus.sources) when explicitly opted in
    # with ENABLE_TINEXUS_APT=1 AND a real non-test public keyring exists.
    if [ "$ENABLE_TINEXUS_APT" = "1" ]; then
        if [ ! -f "$PROJECT_DIR/data/apt/tinexus-archive-keyring.gpg" ]; then
            fatal "ENABLE_TINEXUS_APT=1 requires data/apt/tinexus-archive-keyring.gpg (real public signing key)!"
        fi
        if [ ! -f "$ROOTFS_DIR/tmp/debs/tinexus-archive-keyring_${TINEXUS_DEB_VERSION}_all.deb" ]; then
            fatal "ENABLE_TINEXUS_APT=1 but tinexus-archive-keyring_${TINEXUS_DEB_VERSION}_all.deb was not built!"
        fi
        deb_list+=("/tmp/debs/tinexus-archive-keyring_${TINEXUS_DEB_VERSION}_all.deb")
    else
        info "Skipping tinexus-archive-keyring in ISO (ENABLE_TINEXUS_APT!=1; repo not live yet)."
    fi
    # Ensure every external Depends declared by the built .deb packages is installed BEFORE dpkg -i.
    local host_deb_list=()
    for d in "${deb_list[@]}"; do
        host_deb_list+=("$ROOTFS_DIR$d")
    done
    bash "$PROJECT_DIR/tools/check_deb_depends.sh" --install "$ROOTFS_DIR" "${host_deb_list[@]}" \
        || fatal "Failed to satisfy external Tinexus .deb dependencies before dpkg -i"
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg -i "${deb_list[@]}"
    local dpkg_audit_out
    dpkg_audit_out="$(chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg --audit 2>&1 || true)"
    [ -z "$dpkg_audit_out" ] || fatal "dpkg --audit reported issues after Tinexus .deb install: $dpkg_audit_out"
    rm -rf "$ROOTFS_DIR/tmp/debs"

    # Ensure xdg-desktop-portal, PAM, wallpapers, and Firefox system theme configuration are in place
    mkdir -p "$ROOTFS_DIR/usr/share/tinexus/wallpapers" "$ROOTFS_DIR/usr/share/backgrounds"
    rm -f "$ROOTFS_DIR/usr/share/tinexus/wallpapers/"{emerald-matrix.png,sunset-gradient.png,tinexus-default.jpg,tinexus-os-primary.jpg} \
          "$ROOTFS_DIR/usr/share/backgrounds/"{emerald-matrix.png,sunset-gradient.png,tinexus-default.jpg,tinexus-os-primary.jpg} 2>/dev/null || true
    if [ -d "$PROJECT_DIR/assets/wallpaper" ]; then
        cp -Lf "$PROJECT_DIR"/assets/wallpaper/* "$ROOTFS_DIR/usr/share/tinexus/wallpapers/" 2>/dev/null || true
        chmod 0644 "$ROOTFS_DIR/usr/share/tinexus/wallpapers/"* 2>/dev/null || true
        for wf in "$ROOTFS_DIR/usr/share/tinexus/wallpapers/"*; do
            [ -f "$wf" ] || continue
            bn="$(basename "$wf")"
            ln -sf "/usr/share/tinexus/wallpapers/$bn" "$ROOTFS_DIR/usr/share/backgrounds/$bn"
        done
        if [ -f "$ROOTFS_DIR/usr/share/tinexus/wallpapers/tinexus-glass-dark.png" ]; then
            ln -sf "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png" "$ROOTFS_DIR/usr/share/backgrounds/default.png"
        fi
    fi
    mkdir -p "$ROOTFS_DIR/etc/tinexus" "$ROOTFS_DIR/etc/skel/.config/tinexus"
    cat > "$ROOTFS_DIR/etc/tinexus/settings.toml" << 'EOF_WALLCFG'
version = 1
accent_index = 0
selected_wallpaper_idx = 0
wallpaper_path = "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
wallpaper_light_path = "/usr/share/tinexus/wallpapers/tinexus-glass-light.png"
wallpaper_dark_path = "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
theme_mode = "Dark"

[personalization]
wallpaper_path = "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
wallpaper_light_path = "/usr/share/tinexus/wallpapers/tinexus-glass-light.png"
wallpaper_dark_path = "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
wallpaper_mode = "fill"
selected_wallpaper_idx = 0

[wallpaper]
path = "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png"
mode = "fill"
EOF_WALLCFG
    cp -f "$ROOTFS_DIR/etc/tinexus/settings.toml" "$ROOTFS_DIR/etc/skel/.config/tinexus/settings.toml"
    chmod 0644 "$ROOTFS_DIR/etc/tinexus/settings.toml" "$ROOTFS_DIR/etc/skel/.config/tinexus/settings.toml"

    # Seed /etc/skel Qt5ct (Dark default matching Tinexus Glass Dark) & VLC defaults
    mkdir -p "$ROOTFS_DIR/etc/skel/.config/qt5ct/colors" "$ROOTFS_DIR/etc/skel/.config/vlc"
    cat > "$ROOTFS_DIR/etc/skel/.config/qt5ct/colors/TinexusDark.conf" << 'EOF_QT5DARK'
[ColorScheme]
active_colors=#fff0f4fc, #ff242832, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #fff0f4fc, #ffffffff, #fff0f4fc, #ff181b22, #ff1e222b, #ff0b0d11, #ff38bdf8, #ff0b111a, #ff56ccf2, #ff9b87f5, #ff222630, #ffffffff, #ff262b36, #fff0f4fc, #80f0f4fc
disabled_colors=#ff7a8499, #ff20242d, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #ff7a8499, #ffffffff, #ff7a8499, #ff161920, #ff1e222b, #ff0b0d11, #ff29526b, #ff7a8499, #ff56ccf2, #ff9b87f5, #ff20242d, #ffffffff, #ff262b36, #ff7a8499, #807a8499
inactive_colors=#ffe2e8f0, #ff242832, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #ffe2e8f0, #ffffffff, #ffe2e8f0, #ff181b22, #ff1e222b, #ff0b0d11, #ff296e94, #ffe2e8f0, #ff56ccf2, #ff9b87f5, #ff222630, #ffffffff, #ff262b36, #ffe2e8f0, #80e2e8f0
EOF_QT5DARK
    cat > "$ROOTFS_DIR/etc/skel/.config/qt5ct/colors/TinexusLight.conf" << 'EOF_QT5LIGHT'
[ColorScheme]
active_colors=#ff111827, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff111827, #ffffffff, #ff111827, #ffffffff, #fff5f7fa, #ffb6becb, #ff0284c7, #ffffffff, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff111827, #ffffffff, #ff111827, #80111827
disabled_colors=#ff9ca3af, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff9ca3af, #ffffffff, #ff9ca3af, #fff5f7fa, #fff5f7fa, #ffb6becb, #ff93c5fd, #ffffffff, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff9ca3af, #ffffffff, #ff9ca3af, #809ca3af
inactive_colors=#ff1f2937, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff1f2937, #ffffffff, #ff1f2937, #ffffffff, #fff5f7fa, #ffb6becb, #ff38bdf8, #ff0b111a, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff1f2937, #ffffffff, #ff1f2937, #801f2937
EOF_QT5LIGHT
    cat > "$ROOTFS_DIR/etc/skel/.config/qt5ct/qt5ct.conf" << 'EOF_QT5CONF'
[Appearance]
color_scheme_path=/etc/skel/.config/qt5ct/colors/TinexusDark.conf
custom_palette=true
icon_theme=Papirus-Dark
standard_dialogs=default
style=Fusion
EOF_QT5CONF
    cat > "$ROOTFS_DIR/etc/skel/.config/vlc/vlcrc" << 'EOF_VLCRC'
[qt]
qt-system-tray=0
qt-privacy-ask=0
EOF_VLCRC
    chmod 0644 "$ROOTFS_DIR/etc/skel/.config/qt5ct/qt5ct.conf" "$ROOTFS_DIR/etc/skel/.config/qt5ct/colors/"*.conf "$ROOTFS_DIR/etc/skel/.config/vlc/vlcrc"
    # Seed /etc/skel GTK3/GTK4 settings (+ GTK4 user CSS fallback) and Chromium managed policies
    if [ -d "$PROJECT_DIR/data/gtk" ]; then
        if [ -d "$PROJECT_DIR/data/gtk/gtk-3.0" ]; then
            mkdir -p "$ROOTFS_DIR/etc/skel/.config/gtk-3.0"
            cp -f "$PROJECT_DIR/data/gtk/gtk-3.0/settings.ini" "$ROOTFS_DIR/etc/skel/.config/gtk-3.0/settings.ini"
            chmod 0644 "$ROOTFS_DIR/etc/skel/.config/gtk-3.0/settings.ini"
        fi
        if [ -d "$PROJECT_DIR/data/gtk/gtk-4.0" ]; then
            mkdir -p "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/assets"
            cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/settings.ini" "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/settings.ini"
            cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk.css" "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk.css"
            cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk.css" "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk-dark.css"
            cp -f "$PROJECT_DIR/data/gtk/gtk-4.0/gtk-light.css" "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk-light.css"
            cp -f "$PROJECT_DIR/data/gtk/assets/"*.svg "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/assets/"
            chmod 0644 "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/settings.ini" \
                       "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk.css" \
                       "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk-dark.css" \
                       "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/gtk-light.css" \
                       "$ROOTFS_DIR/etc/skel/.config/gtk-4.0/assets/"*.svg
        fi
    fi
    if [ -f "$PROJECT_DIR/data/browser-policies/tinexus.json" ]; then
        for pol_dir in \
            "$ROOTFS_DIR/etc/opt/chrome/policies/managed" \
            "$ROOTFS_DIR/etc/chromium/policies/managed" \
            "$ROOTFS_DIR/etc/brave/policies/managed"; do
            mkdir -p "$pol_dir"
            cp -f "$PROJECT_DIR/data/browser-policies/tinexus.json" "$pol_dir/tinexus.json"
            chmod 0644 "$pol_dir/tinexus.json"
        done
    fi
    cat << 'EOF_HWCFG' > "$ROOTFS_DIR/etc/tinexus/hardware.toml"
[audio]
volume = 75
muted = false

[display]
brightness = 45
EOF_HWCFG
    chmod 0644 "$ROOTFS_DIR/etc/tinexus/hardware.toml"
    if [ -d "$PROJECT_DIR/assets/sounds" ]; then
        mkdir -p "$ROOTFS_DIR/usr/share/sounds/tinexus"
        cp -f "$PROJECT_DIR/assets/sounds/"*.wav "$ROOTFS_DIR/usr/share/sounds/tinexus/" 2>/dev/null || true
        chmod 0644 "$ROOTFS_DIR/usr/share/sounds/tinexus/"*.wav 2>/dev/null || true
    fi

    mkdir -p "$ROOTFS_DIR/usr/share/xdg-desktop-portal" "$ROOTFS_DIR/etc/xdg/xdg-desktop-portal-wlr"
    if [ -f "$PROJECT_DIR/assets/portals/tinexus-portals.conf" ]; then
        # Vendor portal defaults live solely in /usr/share so package upgrades take effect
        # without being shadowed by an unowned copy in /etc/xdg.
        cp -L "$PROJECT_DIR/assets/portals/tinexus-portals.conf" "$ROOTFS_DIR/usr/share/xdg-desktop-portal/tinexus-portals.conf"
        chmod 0644 "$ROOTFS_DIR/usr/share/xdg-desktop-portal/tinexus-portals.conf"
    fi
    cat << 'EOF_PORTAL_WLR' > "$ROOTFS_DIR/etc/xdg/xdg-desktop-portal-wlr/config"
[screencast]
chooser_type=dmenu
chooser_cmd=/usr/bin/tinexus-screencast-chooser
EOF_PORTAL_WLR
    chmod 0644 "$ROOTFS_DIR/etc/xdg/xdg-desktop-portal-wlr/config"
    mkdir -p "$ROOTFS_DIR/etc/pam.d"
    for pam_file in tinexus-session tinexus-lock greetd; do
        if [ -f "$PROJECT_DIR/data/pam/$pam_file" ]; then
            cp -f "$PROJECT_DIR/data/pam/$pam_file" "$ROOTFS_DIR/etc/pam.d/$pam_file"
            chmod 0644 "$ROOTFS_DIR/etc/pam.d/$pam_file"
        fi
    done
    rm -f "$ROOTFS_DIR/usr/bin/tinexus-switch-login" 2>/dev/null || true
    if [ -f "$PROJECT_DIR/data/polkit/io.tinexus.users.policy" ]; then
        mkdir -p "$ROOTFS_DIR/usr/share/polkit-1/actions"
        cp -f "$PROJECT_DIR/data/polkit/io.tinexus.users.policy" "$ROOTFS_DIR/usr/share/polkit-1/actions/io.tinexus.users.policy"
        chmod 0644 "$ROOTFS_DIR/usr/share/polkit-1/actions/io.tinexus.users.policy"
    fi
    rm -f "$ROOTFS_DIR/usr/bin/lxpolkit" "$ROOTFS_DIR/etc/xdg/autostart/lxpolkit.desktop" 2>/dev/null || true
    mkdir -p "$ROOTFS_DIR/etc/firefox" "$ROOTFS_DIR/usr/lib/firefox/browser/defaults/preferences"
    cat > "$ROOTFS_DIR/etc/firefox/firefox.js" << 'EOF_SYSFF'
pref("browser.theme.toolbar-theme", 2);
pref("browser.theme.content-theme", 2);
pref("extensions.activeThemeID", "default-theme@mozilla.org");
pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);
EOF_SYSFF
    cp -f "$ROOTFS_DIR/etc/firefox/firefox.js" "$ROOTFS_DIR/usr/lib/firefox/browser/defaults/preferences/syspref.js" 2>/dev/null || true

    # Run ldconfig and refresh gdk-pixbuf/mime/icon/font caches inside rootfs
    info "Running ldconfig and cache refreshes inside rootfs chroot..."
    if [ -f "$PROJECT_DIR/data/sysctl/99-tinexus-userns.conf" ]; then
        mkdir -p "$ROOTFS_DIR/etc/sysctl.d"
        cp -f "$PROJECT_DIR/data/sysctl/99-tinexus-userns.conf" "$ROOTFS_DIR/etc/sysctl.d/99-tinexus-userns.conf"
        chmod 0644 "$ROOTFS_DIR/etc/sysctl.d/99-tinexus-userns.conf"
    fi
    if [ -f "$ROOTFS_DIR/etc/environment" ]; then
        sed -i '/^GLYCIN_NO_SANDBOX=/d' "$ROOTFS_DIR/etc/environment" 2>/dev/null || true
    fi
    if [ -f "$PROJECT_DIR/tools/tinexus-bwrap-shim" ] && [ -x "$ROOTFS_DIR/usr/bin/bwrap" ]; then
        chroot "$ROOTFS_DIR" env -i \
            PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            /bin/bash -c '
                if [ ! -e /usr/bin/bwrap.real ] && ! dpkg-divert --list /usr/bin/bwrap | grep -q bwrap.real; then
                    dpkg-divert --local --rename --divert /usr/bin/bwrap.real --add /usr/bin/bwrap
                fi
            '
        cp -f "$PROJECT_DIR/tools/tinexus-bwrap-shim" "$ROOTFS_DIR/usr/bin/bwrap"
        chmod 0755 "$ROOTFS_DIR/usr/bin/bwrap"
    fi
    chroot "$ROOTFS_DIR" env -i \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/bash -c '
            ldconfig
            if [ -x /usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders ]; then
                /usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders --update-cache || true
            fi
            update-mime-database /usr/share/mime 2>/dev/null || true
            gtk-update-icon-cache -f -q /usr/share/icons/hicolor 2>/dev/null || true
            gtk-update-icon-cache -f -q /usr/share/icons/Papirus 2>/dev/null || true
        '

    # Rebuild fontconfig cache and fail build if required Indic or emoji fonts are missing
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        fc-cache -f </dev/null || fatal "fc-cache failed inside rootfs!"
    for lang_code in pa hi; do
        local fc_lang_out
        fc_lang_out="$(chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            fc-list ":lang=${lang_code}" </dev/null)" || fatal "fc-list :lang=${lang_code} failed inside rootfs!"
        [ -n "$fc_lang_out" ] || fatal "No font installed in rootfs covering language '${lang_code}'!"
    done
    local fc_emoji_out
    fc_emoji_out="$(chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        fc-match emoji </dev/null)" || fatal "fc-match emoji failed inside rootfs!"
    printf '%s\n' "$fc_emoji_out" | grep -qiE 'Noto[[:space:]]*Color[[:space:]]*Emoji' || \
        fatal "fc-match emoji did not resolve to Noto Color Emoji (got: $fc_emoji_out)!"
    info "Verified fontconfig cache, Indic coverage (pa, hi), and emoji match: $fc_emoji_out"

    # ── NetworkManager-only networking: strip any legacy file capabilities ────
    info "Clearing any legacy file capabilities from network binaries..."
    if command -v setcap >/dev/null 2>&1; then
        for net_bin in \
            "$ROOTFS_DIR/usr/sbin/dhclient" \
            "$ROOTFS_DIR/sbin/dhclient" \
            "$ROOTFS_DIR/usr/sbin/wpa_supplicant" \
            "$ROOTFS_DIR/sbin/wpa_supplicant" \
            "$ROOTFS_DIR/usr/sbin/ip" \
            "$ROOTFS_DIR/usr/bin/ip" \
            "$ROOTFS_DIR/sbin/ip" \
            "$ROOTFS_DIR/bin/ip" \
            "$ROOTFS_DIR/usr/sbin/iw" \
            "$ROOTFS_DIR/usr/bin/iw" \
            "$ROOTFS_DIR/usr/bin/busybox" \
            "$ROOTFS_DIR/bin/busybox"; do
            if [ -f "$net_bin" ] && [ ! -L "$net_bin" ]; then
                setcap -r "$net_bin" 2>/dev/null || true
            fi
        done
    fi
    if [ -d "$ROOTFS_DIR/var/lib/dhcp" ]; then
        chmod 0755 "$ROOTFS_DIR/var/lib/dhcp"
    fi
    success "NetworkManager-only network security configuration verified."

    # Strict check: Confirm libtinexus_common.so.0 is present in rootfs
    info "Verifying libtinexus_common.so.0 presence in rootfs..."
    if [ ! -e "$ROOTFS_DIR/usr/lib/x86_64-linux-gnu/libtinexus_common.so.0" ] && [ ! -e "$ROOTFS_DIR/usr/lib/libtinexus_common.so.0" ]; then
        fatal "CRITICAL ERROR: libtinexus_common.so.0 is missing from rootfs /usr/lib!"
    fi
    success "Verified libtinexus_common.so.0 is present in rootfs."

    # Strict check: Confirm ldconfig cache inside rootfs resolves libtinexus_common.so.0.
    # Capture output first so grep -q cannot close the pipe early and trigger SIGPIPE (141) under pipefail.
    info "Verifying ld.so.cache registration in rootfs chroot..."
    local ldconfig_cache_out
    ldconfig_cache_out="$(chroot "$ROOTFS_DIR" env -i \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        ldconfig -p)" || fatal "CRITICAL ERROR: ldconfig -p failed inside rootfs chroot!"
    grep -F "libtinexus_common.so.0" <<< "$ldconfig_cache_out" >/dev/null \
        || fatal "CRITICAL ERROR: libtinexus_common.so.0 missing from ldconfig cache!"
    success "Verified libtinexus_common.so.0 is registered in ld.so.cache."

    # Strict check: Verify Qt6 Wayland layer-shell plugin is installed
    info "Verifying Qt6 Wayland layer-shell integration plugin in rootfs..."
    if [ ! -f "$ROOTFS_DIR/usr/lib/x86_64-linux-gnu/qt6/plugins/wayland-shell-integration/liblayer-shell.so" ]; then
        fatal "CRITICAL ERROR: liblayer-shell.so is missing from rootfs Qt6 wayland-shell-integration plugins!"
    fi
    success "Verified liblayer-shell.so plugin is present in rootfs."

    # Strict check: Test ldd on EVERY Tinexus ELF binary and shared library inside target rootfs chroot
    verify_rootfs_ldd "$ROOTFS_DIR"

    # ── Systematic Automated Rootfs Verification Pass ────────────────────────
    info "Running automated assertion: Verifying EVERY file promised by ANY .deb package exists in rootfs..."
    local missing_files=0
    for deb in "$PROJECT_DIR/build/debs"/*.deb; do
        [ -f "$deb" ] || continue
        local pkg_name
        pkg_name="$(dpkg-deb -f "$deb" Package 2>/dev/null || basename "$deb")"
        if [ "$pkg_name" = "tinexus-archive-keyring" ] && [ "$ENABLE_TINEXUS_APT" != "1" ]; then
            info "Skipping rootfs payload audit for '$pkg_name' (ENABLE_TINEXUS_APT!=1; intentionally not installed)."
            continue
        fi
        info "Auditing packaged payload of '$pkg_name' ($(basename "$deb"))..."
        
        while IFS= read -r line; do
            [[ "$line" =~ ^d ]] && continue
            local raw_target
            raw_target="$(echo "$line" | awk '{print $NF}')"
            if [[ "$line" =~ \ -\>\  ]]; then
                raw_target="$(echo "$line" | sed -n 's/.* \(\.\/[^ ]*\) -> .*/\1/p')"
            fi
            local clean_target="${raw_target#./}"
            [ -n "$clean_target" ] || continue
            
            if [ ! -e "$ROOTFS_DIR/$clean_target" ] && [ ! -L "$ROOTFS_DIR/$clean_target" ]; then
                echo -e "\e[1;31m[MISSING FILE ERROR]\e[0m Package '$pkg_name' promises '/$clean_target', but it is MISSING from rootfs!" >&2
                missing_files=$((missing_files + 1))
            fi
        done < <(dpkg-deb -c "$deb")
    done

    if [ "$missing_files" -gt 0 ]; then
        fatal "Automated rootfs assertion FAILED: $missing_files packaged files are missing from rootfs!"
    fi
    success "Automated rootfs assertion PASSED: 100% of files across all .deb packages are confirmed present in rootfs."

    # Ensure appimage runner script exists
    if [ -f "$PROJECT_DIR/tools/tinexus-appimage-runner.sh" ]; then
        cp -L "$PROJECT_DIR/tools/tinexus-appimage-runner.sh" "$ROOTFS_DIR/usr/bin/tx-appimage"
        chmod 0755 "$ROOTFS_DIR/usr/bin/tx-appimage"
    fi

    # Set up live-only user 'tinexus' (UID 1000) and lock root (no default root password).
    # Calamares removeuser + users + postinstall.sh remove 'tinexus', /etc/sudoers.d/tinexus-live,
    # and serial ttyS0 autologin from installed systems.
    info "Configuring live-ISO user and locking root..."
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/bash -c "id -u tinexus >/dev/null 2>&1 || useradd -m -s /bin/bash -u 1000 tinexus; usermod -aG sudo,audio,video,input,render tinexus 2>/dev/null || true; echo 'tinexus:tinexus' | chpasswd; passwd -l root"

    # Passwordless sudo strictly for the live ISO session (removed by postinstall.sh on install)
    mkdir -p "$ROOTFS_DIR/etc/sudoers.d"
    rm -f "$ROOTFS_DIR/etc/sudoers.d/tinexus"
    echo "tinexus ALL=(ALL) NOPASSWD:ALL" > "$ROOTFS_DIR/etc/sudoers.d/tinexus-live"
    chmod 0440 "$ROOTFS_DIR/etc/sudoers.d/tinexus-live"

    # System identification & Hostname (separate from base-files' /usr/lib/os-release and /etc/lsb-release)
    # Relative symlinks keep host-side os-prober resolving the mounted target partition (KI-063, KI-101).
    if [ -f "$PROJECT_DIR/data/branding/tinexus-os-release" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib"
        cp -f "$PROJECT_DIR/data/branding/tinexus-os-release" "$ROOTFS_DIR/usr/lib/tinexus-os-release"
        chmod 0644 "$ROOTFS_DIR/usr/lib/tinexus-os-release"
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            /bin/sh -c '
                if ! dpkg-divert --list /etc/os-release 2>/dev/null | grep -Fq "to /etc/os-release.distrib"; then
                    dpkg-divert --local --rename --divert /etc/os-release.distrib --add /etc/os-release
                fi
                ln -sf ../usr/lib/tinexus-os-release /etc/os-release
            '
    fi
    if [ -f "$PROJECT_DIR/data/branding/tinexus-lsb-release" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib"
        cp -f "$PROJECT_DIR/data/branding/tinexus-lsb-release" "$ROOTFS_DIR/usr/lib/tinexus-lsb-release"
        chmod 0644 "$ROOTFS_DIR/usr/lib/tinexus-lsb-release"
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            /bin/sh -c '
                if ! dpkg-divert --list /etc/lsb-release 2>/dev/null | grep -Fq "to /etc/lsb-release.distrib"; then
                    dpkg-divert --local --rename --divert /etc/lsb-release.distrib --add /etc/lsb-release
                fi
                ln -sf ../usr/lib/tinexus-lsb-release /etc/lsb-release
            '
    fi

    tinexus_build_commit="$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --short HEAD 2>/dev/null || echo "unknown")"
    tinexus_build_branch="$(git -c safe.directory="$PROJECT_DIR" -C "$PROJECT_DIR" rev-parse --abbrev-ref HEAD 2>/dev/null || echo "unknown")"
    tinexus_build_date="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    cat > "$ROOTFS_DIR/etc/tinexus-release" << EOF_TINEXUS_REL
COMMIT=$tinexus_build_commit
BRANCH=$tinexus_build_branch
BUILD_DATE=$tinexus_build_date
KERNEL=$KVER
EOF_TINEXUS_REL
    chmod 0644 "$ROOTFS_DIR/etc/tinexus-release"
    [ -s "$ROOTFS_DIR/etc/tinexus-release" ] || fatal "Build identity file missing in rootfs: $ROOTFS_DIR/etc/tinexus-release"

    echo "tinexus-desktop" > "$ROOTFS_DIR/etc/hostname"
    cat > "$ROOTFS_DIR/etc/hosts" << 'EOF_HOSTS'
127.0.0.1 localhost
127.0.1.1 tinexus-desktop
EOF_HOSTS

    # Locale generation
    info "Generating locales..."
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/bash -c "locale-gen en_US.UTF-8 && update-locale LANG=en_US.UTF-8" || true

    # Shell profile
    cat > "$ROOTFS_DIR/etc/profile" << 'EOF_PROFILE'
export PS1='\e[01;32m\u@\h\e[00m:\e[01;34m\w\e[00m\$ '
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export QT_QPA_PLATFORM=wayland
export QT_PLUGIN_PATH=/usr/lib/x86_64-linux-gnu/qt6/plugins
export QML2_IMPORT_PATH=/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus
export QML_IMPORT_PATH=/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus
EOF_PROFILE

    # Ensure Init symlinks (standard systemd PID 1 with serviced fallback)
    mkdir -p "$ROOTFS_DIR/sbin" "$ROOTFS_DIR/bin"
    if [ -f "$ROOTFS_DIR/lib/systemd/systemd" ]; then
        ln -sf /lib/systemd/systemd "$ROOTFS_DIR/sbin/init"
        ln -sf /lib/systemd/systemd "$ROOTFS_DIR/init"
    elif [ -f "$ROOTFS_DIR/usr/lib/systemd/systemd" ]; then
        ln -sf /usr/lib/systemd/systemd "$ROOTFS_DIR/sbin/init"
        ln -sf /usr/lib/systemd/systemd "$ROOTFS_DIR/init"
    else
        ln -sf /usr/bin/tinexus-serviced "$ROOTFS_DIR/sbin/init"
        ln -sf /usr/bin/tinexus-serviced "$ROOTFS_DIR/init"
    fi

    # Stage Calamares configuration & branding
    info "Staging Calamares configuration and branding into /etc/calamares/..."
    mkdir -p "$ROOTFS_DIR/etc/calamares/modules"
    # Remove unused Ubuntu calamares-settings-ubuntu-common module configs
    rm -f \
        "$ROOTFS_DIR/etc/calamares/modules/before_bootloader_context.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_before_bootloader_kerncopy.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_fix_oem_uid.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_add386arch.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_bug-LP#1829805.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_fixconkeys_part1.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_fixconkeys_part2.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_logs.conf" \
        "$ROOTFS_DIR/etc/calamares/modules/shellprocess_rmcdrom.conf"
    if [ -d "$PROJECT_DIR/data/calamares" ]; then
        cp -r "$PROJECT_DIR/data/calamares/"* "$ROOTFS_DIR/etc/calamares/"
    fi
    if grep -Eq '^[[:space:]]*[^#].*/cdrom' "$ROOTFS_DIR/etc/calamares/modules/mount.conf" 2>/dev/null; then
        fatal "Calamares mount.conf still contains unused /cdrom bind mount!"
    fi
    if grep -Eq '^[[:space:]]*prefer_grub_d:[[:space:]]*true' "$ROOTFS_DIR/etc/calamares/modules/grubcfg.conf" 2>/dev/null; then
        fatal "Calamares grubcfg.conf has prefer_grub_d: true (writes ignored /etc/default/grub.d/00calamares)!"
    fi
    if [ -f "$PROJECT_DIR/data/grub/31_tinexus_dualboot_timeout" ]; then
        mkdir -p "$ROOTFS_DIR/etc/grub.d"
        install -m 0755 "$PROJECT_DIR/data/grub/31_tinexus_dualboot_timeout" \
            "$ROOTFS_DIR/etc/grub.d/31_tinexus_dualboot_timeout"
    else
        fatal "Missing data/grub/31_tinexus_dualboot_timeout!"
    fi
    # Stage Tinexus GRUB2 theme into rootfs BEFORE mksquashfs so installed systems receive it
    if [ -d "$PROJECT_DIR/data/grub/themes/tinexus" ]; then
        rm -rf "$ROOTFS_DIR/boot/grub/themes/tinexus"
        mkdir -p "$ROOTFS_DIR/boot/grub/themes/tinexus"
        cp -rf "$PROJECT_DIR/data/grub/themes/tinexus/"* "$ROOTFS_DIR/boot/grub/themes/tinexus/"
        [ -f "$ROOTFS_DIR/boot/grub/themes/tinexus/theme.txt" ] || \
            fatal "Failed to stage /boot/grub/themes/tinexus/theme.txt into rootfs!"
        info "Staged Tinexus GRUB theme into rootfs."
    else
        fatal "Missing data/grub/themes/tinexus/!"
    fi

    # Ensure single installer entry ("Install Tinexus OS") and live-only Desktop icon.
    # Upstream calamares.desktop is hidden via /usr/local/share/applications/calamares.desktop
    # shipped in tinexus-apps (never mutates calamares-data's file).
    if [ -f "$PROJECT_DIR/data/applications/calamares-override.desktop" ]; then
        mkdir -p "$ROOTFS_DIR/usr/local/share/applications"
        cp -f "$PROJECT_DIR/data/applications/calamares-override.desktop" "$ROOTFS_DIR/usr/local/share/applications/calamares.desktop"
        chmod 0644 "$ROOTFS_DIR/usr/local/share/applications/calamares.desktop"
    fi
    # Create live-only "Install Tinexus OS" launcher entry, Desktop shortcut, and Dock pin.
    # tinexus-apps deb intentionally does NOT ship tinexus-installer.desktop so installed
    # systems never display it in the launcher; it exists exclusively in the live image.
    mkdir -p "$ROOTFS_DIR/usr/share/applications" "$ROOTFS_DIR/home/tinexus/Desktop" "$ROOTFS_DIR/home/tinexus/.config/tinexus"
    cat > "$ROOTFS_DIR/usr/share/applications/tinexus-installer.desktop" << 'EOF_LIVE_DESKTOP'
[Desktop Entry]
Name=Install Tinexus OS
GenericName=Live System Installer
Comment=Install Tinexus OS permanently to your storage drive
Exec=/usr/bin/tinexus-installer
Icon=system-software-install
Terminal=false
Type=Application
Categories=System;Utility;Core;
StartupNotify=true
EOF_LIVE_DESKTOP
    chmod 0644 "$ROOTFS_DIR/usr/share/applications/tinexus-installer.desktop"

    if [ -x "$ROOTFS_DIR/usr/bin/tinexus-installer" ]; then
        install -m 0755 "$ROOTFS_DIR/usr/share/applications/tinexus-installer.desktop" \
            "$ROOTFS_DIR/home/tinexus/Desktop/tinexus-installer.desktop"
        # Live-only pinned Dock entry (tinexus-desktop is disabled by default, so the Dock
        # makes "Install Tinexus OS" immediately visible in the live session; removed on install).
        cat << 'EOF_LIVE_DOCK' > "$ROOTFS_DIR/home/tinexus/.config/tinexus/dock.toml"
[[pinned]]
app_id = "tinexus-terminal"
name = "Terminal"
exec = "tinexus-terminal"
icon = "terminal"
order = 0

[[pinned]]
app_id = "tinexus-files"
name = "Files"
exec = "tinexus-files"
icon = "folder"
order = 1

[[pinned]]
app_id = "tinexus-settings"
name = "Settings"
exec = "tinexus-settings-ui"
icon = "gear"
order = 2

[[pinned]]
app_id = "tinexus-monitor"
name = "Monitor"
exec = "tinexus-monitor"
icon = "barchart"
order = 3

[[pinned]]
app_id = "firefox"
name = "Firefox"
exec = "env MOZ_ENABLE_WAYLAND=1 firefox"
icon = "firefox"
order = 4

[[pinned]]
app_id = "tinexus-installer"
name = "Install Tinexus OS"
exec = "/usr/bin/tinexus-installer"
icon = "system-software-install"
order = 5
EOF_LIVE_DOCK
        chmod 0644 "$ROOTFS_DIR/home/tinexus/.config/tinexus/dock.toml"
        # Explicitly match live user UID/GID inside target chroot (never host UID).
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            chown -R tinexus:tinexus /home/tinexus
    else
        fatal "Missing executable /usr/bin/tinexus-installer in rootfs!"
    fi

    # Stage Tinexus systemd services, targets, and presets
    info "Staging Tinexus systemd services, targets, and presets..."
    mkdir -p "$ROOTFS_DIR/etc/systemd/system" "$ROOTFS_DIR/etc/systemd/logind.conf.d" "$ROOTFS_DIR/lib/systemd/system-preset" "$ROOTFS_DIR/etc/systemd/system-preset"
    if [ -d "$PROJECT_DIR/data/systemd" ]; then
        cp -rL "$PROJECT_DIR/data/systemd/"* "$ROOTFS_DIR/etc/systemd/system/"
        if [ -f "$ROOTFS_DIR/etc/systemd/system/10-tinexus-power.conf" ]; then
            mv -f "$ROOTFS_DIR/etc/systemd/system/10-tinexus-power.conf" "$ROOTFS_DIR/etc/systemd/logind.conf.d/10-tinexus-power.conf"
        fi
        if [ -f "$PROJECT_DIR/data/systemd/90-tinexus.preset" ]; then
            cp -f "$PROJECT_DIR/data/systemd/90-tinexus.preset" "$ROOTFS_DIR/lib/systemd/system-preset/"
            cp -f "$PROJECT_DIR/data/systemd/90-tinexus.preset" "$ROOTFS_DIR/etc/systemd/system-preset/" 2>/dev/null || true
        fi
    fi
    if [ -d "$PROJECT_DIR/data/systemd/sddm.service.d" ] && [ ! -f "$ROOTFS_DIR/etc/systemd/system/sddm.service.d/10-tinexus.conf" ]; then
        fatal "Required sddm drop-in missing in rootfs: $ROOTFS_DIR/etc/systemd/system/sddm.service.d/10-tinexus.conf"
    fi
    if [ -d "$PROJECT_DIR/data/systemd/greetd.service.d" ] && [ ! -f "$ROOTFS_DIR/etc/systemd/system/greetd.service.d/10-tinexus.conf" ]; then
        fatal "Required greetd drop-in missing in rootfs: $ROOTFS_DIR/etc/systemd/system/greetd.service.d/10-tinexus.conf"
    fi
    if [ -d "$PROJECT_DIR/data/udev" ]; then
        mkdir -p "$ROOTFS_DIR/etc/udev/rules.d"
        cp -f "$PROJECT_DIR/data/udev/"*.rules "$ROOTFS_DIR/etc/udev/rules.d/" 2>/dev/null || true
    fi
    if [ -f "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib/tmpfiles.d"
        cp -f "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" "$ROOTFS_DIR/usr/lib/tmpfiles.d/tinexus.conf"
        chmod 0644 "$ROOTFS_DIR/usr/lib/tmpfiles.d/tinexus.conf"
    fi
    if [ -f "$PROJECT_DIR/tools/tinexus-load-env" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib/tinexus"
        tr -d '\r' < "$PROJECT_DIR/tools/tinexus-load-env" > "$ROOTFS_DIR/usr/lib/tinexus/load-env.sh"
        chmod 0755 "$ROOTFS_DIR/usr/lib/tinexus/load-env.sh"
    fi
    if [ -f "$PROJECT_DIR/tools/tinexus-audio-recovery" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib/tinexus"
        tr -d '\r' < "$PROJECT_DIR/tools/tinexus-audio-recovery" > "$ROOTFS_DIR/usr/lib/tinexus/audio-recovery.sh"
        chmod 0755 "$ROOTFS_DIR/usr/lib/tinexus/audio-recovery.sh"
    fi
    if [ -f "$PROJECT_DIR/data/systemd-user/tinexus-audio-recovery.service" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib/systemd/user" "$ROOTFS_DIR/etc/systemd/user/default.target.wants"
        cp -f "$PROJECT_DIR/data/systemd-user/tinexus-audio-recovery.service" "$ROOTFS_DIR/usr/lib/systemd/user/tinexus-audio-recovery.service"
        chmod 0644 "$ROOTFS_DIR/usr/lib/systemd/user/tinexus-audio-recovery.service"
        ln -sf /usr/lib/systemd/user/tinexus-audio-recovery.service \
            "$ROOTFS_DIR/etc/systemd/user/default.target.wants/tinexus-audio-recovery.service"
    fi
    [ -x "$ROOTFS_DIR/usr/lib/tinexus/audio-recovery.sh" ] || \
        fatal "Missing audio recovery script in rootfs: $ROOTFS_DIR/usr/lib/tinexus/audio-recovery.sh"
    [ -f "$ROOTFS_DIR/usr/lib/systemd/user/tinexus-audio-recovery.service" ] || \
        fatal "Missing audio recovery user unit in rootfs: $ROOTFS_DIR/usr/lib/systemd/user/tinexus-audio-recovery.service"
    [ -L "$ROOTFS_DIR/etc/systemd/user/default.target.wants/tinexus-audio-recovery.service" ] || \
        fatal "Missing audio recovery user unit enablement symlink in rootfs: $ROOTFS_DIR/etc/systemd/user/default.target.wants/tinexus-audio-recovery.service"
    if [ -d "$PROJECT_DIR/data/sysctl" ] && ls "$PROJECT_DIR/data/sysctl/"*.conf >/dev/null 2>&1; then
        mkdir -p "$ROOTFS_DIR/etc/sysctl.d"
        cp -f "$PROJECT_DIR/data/sysctl/"*.conf "$ROOTFS_DIR/etc/sysctl.d/" 2>/dev/null || true
    fi
    if [ -f "$PROJECT_DIR/data/systemd/10-quiet-console.conf" ]; then
        mkdir -p "$ROOTFS_DIR/etc/systemd/system.conf.d"
        cp -f "$PROJECT_DIR/data/systemd/10-quiet-console.conf" "$ROOTFS_DIR/etc/systemd/system.conf.d/10-quiet-console.conf"
    fi
    if [ -f "$PROJECT_DIR/data/systemd/coredump.conf.d/90-tinexus.conf" ]; then
        mkdir -p "$ROOTFS_DIR/usr/lib/systemd/coredump.conf.d"
        cp -f "$PROJECT_DIR/data/systemd/coredump.conf.d/90-tinexus.conf" "$ROOTFS_DIR/usr/lib/systemd/coredump.conf.d/90-tinexus.conf"
        chmod 0644 "$ROOTFS_DIR/usr/lib/systemd/coredump.conf.d/90-tinexus.conf"
    fi
    # SDDM config (/usr/lib/sddm/sddm.conf.d/10-tinexus.conf) and theme
    # (/usr/share/sddm/themes/tinexus/) are installed solely by tinexus-core*.deb.
    if [ -f "$PROJECT_DIR/data/wayland-sessions/tinexus.desktop" ]; then
        mkdir -p "$ROOTFS_DIR/usr/share/wayland-sessions"
        cp -f "$PROJECT_DIR/data/wayland-sessions/tinexus.desktop" "$ROOTFS_DIR/usr/share/wayland-sessions/tinexus.desktop"
    fi
    [ -s "$ROOTFS_DIR/usr/lib/sddm/sddm.conf.d/10-tinexus.conf" ] || \
        fatal "Missing SDDM defaults from tinexus-core.deb: $ROOTFS_DIR/usr/lib/sddm/sddm.conf.d/10-tinexus.conf"
    [ -s "$ROOTFS_DIR/usr/share/sddm/themes/tinexus/Main.qml" ] || \
        fatal "Missing SDDM theme from tinexus-core.deb: $ROOTFS_DIR/usr/share/sddm/themes/tinexus/Main.qml"
    if [ -d "$PROJECT_DIR/data/dbus" ]; then
        mkdir -p "$ROOTFS_DIR/etc/dbus-1/system.d"
        cp -f "$PROJECT_DIR/data/dbus/"*.conf "$ROOTFS_DIR/etc/dbus-1/system.d/"
    fi
    [ -s "$ROOTFS_DIR/etc/dbus-1/system.d/io.tinexus.shell.Supervisor.conf" ] || \
        fatal "Missing D-Bus system policy in rootfs: $ROOTFS_DIR/etc/dbus-1/system.d/io.tinexus.shell.Supervisor.conf"
    [ -s "$ROOTFS_DIR/etc/dbus-1/system.d/tinexus-logind.conf" ] || \
        fatal "Missing D-Bus system policy in rootfs: $ROOTFS_DIR/etc/dbus-1/system.d/tinexus-logind.conf"

    # Configure serial autologin on ttyS0 for headless diagnostics and mask getty@tty1 so GUI owns tty1 cleanly
    info "Configuring serial autologin on ttyS0 and masking getty@tty1..."
    rm -rf "$ROOTFS_DIR/etc/systemd/system/getty@tty1.service.d"

    mkdir -p "$ROOTFS_DIR/etc/systemd/system/serial-getty@ttyS0.service.d"
    cat << 'EOF_TTYS0' > "$ROOTFS_DIR/etc/systemd/system/serial-getty@ttyS0.service.d/autologin.conf"
[Service]
ExecStart=
ExecStart=-/sbin/agetty -o '-p -f -- \\u' --autologin tinexus --noclear --keep-baud 115200,38400,9600 %I $TERM
EOF_TTYS0

    mkdir -p "$ROOTFS_DIR/etc/NetworkManager/conf.d" "$ROOTFS_DIR/etc/modules-load.d" "$ROOTFS_DIR/etc/tinexus" "$ROOTFS_DIR/var/lib/systemd/linger"
    cat << 'EOF_NM' > "$ROOTFS_DIR/etc/NetworkManager/conf.d/10-tinexus-wifi.conf"
[main]
plugins=keyfile

[device]
wifi.backend=wpa_supplicant
EOF_NM
    cat << 'EOF_NM_MANAGED' > "$ROOTFS_DIR/etc/NetworkManager/conf.d/10-tinexus-managed.conf"
[keyfile]
unmanaged-devices=none
EOF_NM_MANAGED
    printf 'usbnet\ncdc_ether\ncdc_ncm\ncdc_eem\nrndis_host\nipheth\n' > "$ROOTFS_DIR/etc/modules-load.d/tinexus-usbnet.conf"
    printf 'tinexus\n' > "$ROOTFS_DIR/etc/tinexus/session-user"
    chmod 0644 "$ROOTFS_DIR/etc/tinexus/session-user"
    touch "$ROOTFS_DIR/var/lib/systemd/linger/tinexus"

    info "Ensuring device access groups and enabling Tinexus session units in systemd..."
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        groupadd -r -f seat 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        groupadd -r -f netdev 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        usermod -aG audio,video,input,render,seat,sudo,adm,systemd-journal,netdev tinexus 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/bash -c "id sddm >/dev/null 2>&1 && usermod -aG video,input,render,seat sddm || true" 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl preset sddm.service tinexus-hardware-env.service 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl enable NetworkManager.service bluetooth.service usbmuxd.service power-profiles-daemon.service sddm.service tinexus-hardware-env.service plymouth-reboot.service plymouth-poweroff.service plymouth-halt.service 2>/dev/null || true
    # Configure chrony WITHOUT rtcsync/rtcfile so Linux kernel 11-minute RTC writeback
    # (CONFIG_RTC_SYSTOHC -> sync_cmos_clock when STA_UNSYNC is cleared) NEVER overwrites
    # the user's hardware clock on live USB or dual-boot local-time RTC machines.
    if [ -f "$ROOTFS_DIR/etc/chrony/chrony.conf" ]; then
        sed -i -E 's/^[[:space:]]*(rtcsync|rtcfile)\b/# disabled by tinexus (no RTC writeback): \1/' \
            "$ROOTFS_DIR/etc/chrony/chrony.conf"
    fi
    if grep -Eq '^[[:space:]]*(rtcsync|rtcfile)\b' "$ROOTFS_DIR/etc/chrony/chrony.conf" 2>/dev/null; then
        fatal "chrony.conf still contains active rtcsync/rtcfile directive!"
    fi
    if [ -d "$ROOTFS_DIR/etc/chrony/conf.d" ] && grep -Eqr '^[[:space:]]*(rtcsync|rtcfile)\b' "$ROOTFS_DIR/etc/chrony/conf.d" 2>/dev/null; then
        fatal "chrony/conf.d still contains active rtcsync/rtcfile directive!"
    fi
    if [ -f "$PROJECT_DIR/tools/tinexus-rtc-policy" ]; then
        install -m 0755 "$PROJECT_DIR/tools/tinexus-rtc-policy" "$ROOTFS_DIR/usr/bin/tinexus-rtc-policy"
    else
        fatal "Missing tools/tinexus-rtc-policy!"
    fi
    if [ -f "$PROJECT_DIR/tools/tinexus-installer-preflight" ]; then
        install -m 0755 "$PROJECT_DIR/tools/tinexus-installer-preflight" "$ROOTFS_DIR/usr/bin/tinexus-installer-preflight"
    else
        fatal "Missing tools/tinexus-installer-preflight!"
    fi
    # Guard /usr/sbin/ntfsresize against libkpmcore13's unconditional --force (KI-060)
    if [ -f "$PROJECT_DIR/tools/tinexus-ntfsresize-guard" ]; then
        if [ -x "$ROOTFS_DIR/usr/sbin/ntfsresize" ] && ! grep -q 'tinexus-ntfsresize-guard' "$ROOTFS_DIR/usr/sbin/ntfsresize" 2>/dev/null; then
            chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
                dpkg-divert --local --rename --divert /usr/sbin/ntfsresize.distrib --add /usr/sbin/ntfsresize </dev/null
        fi
        [ -x "$ROOTFS_DIR/usr/sbin/ntfsresize.distrib" ] || \
            fatal "Missing diverted /usr/sbin/ntfsresize.distrib!"
        install -m 0755 "$PROJECT_DIR/tools/tinexus-ntfsresize-guard" "$ROOTFS_DIR/usr/sbin/ntfsresize"
        info "Installed ntfsresize safety guard (strips --force, blocks dirty/hibernated/BitLocker NTFS resize)."
    else
        fatal "Missing tools/tinexus-ntfsresize-guard!"
    fi
    # Guard /usr/sbin/grub-install so existing EFI/BOOT/BOOTX64.EFI is never overwritten
    if [ -f "$PROJECT_DIR/tools/tinexus-grub-install-guard" ]; then
        if [ -x "$ROOTFS_DIR/usr/sbin/grub-install" ] && ! grep -q 'tinexus-grub-install-guard' "$ROOTFS_DIR/usr/sbin/grub-install" 2>/dev/null; then
            chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
                dpkg-divert --local --rename --divert /usr/sbin/grub-install.distrib --add /usr/sbin/grub-install </dev/null
        fi
        [ -x "$ROOTFS_DIR/usr/sbin/grub-install.distrib" ] || \
            fatal "Missing diverted /usr/sbin/grub-install.distrib!"
        install -m 0755 "$PROJECT_DIR/tools/tinexus-grub-install-guard" "$ROOTFS_DIR/usr/sbin/grub-install"
        info "Installed grub-install guard (preserves existing EFI/BOOT/BOOTX64.EFI across installs and updates)."
    else
        fatal "Missing tools/tinexus-grub-install-guard!"
    fi
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl enable chrony.service </dev/null || \
        fatal "Failed to enable chrony.service in rootfs!"
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl is-enabled chrony.service </dev/null | grep -qx 'enabled' || \
        fatal "chrony.service is not enabled in rootfs!"
    [ -f "$ROOTFS_DIR/usr/lib/systemd/ntp-units.d/50-chrony.list" ] || \
        fatal "Missing /usr/lib/systemd/ntp-units.d/50-chrony.list (timedate1 SetNTP would not manage chrony)!"
    grep -qx 'chrony.service' "$ROOTFS_DIR/usr/lib/systemd/ntp-units.d/50-chrony.list" || \
        fatal "50-chrony.list does not list chrony.service!"
    info "Verified chrony.service enabled (rtcsync/rtcfile disabled; ntp-units.d wired to timedate1) and tinexus-rtc-policy staged."
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl disable wpa_supplicant.service systemd-networkd.service greetd.service seatd.service tinexus-session.target tinexus-session-prep.service tinexus-comp.service tinexus-serviced.service tinexus-shell.service tinexus-dock.service 2>/dev/null || true
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        systemctl mask NetworkManager-wait-online.service systemd-networkd-wait-online.service getty@tty1.service getty@tty.service console-getty.service 2>/dev/null || true

    # Audio priority config (auto-detect dsp_driver=0 for universal hardware compatibility)
    mkdir -p "$ROOTFS_DIR/etc/modprobe.d"
    cat << 'EOF_SOF' > "$ROOTFS_DIR/etc/modprobe.d/sof-priority.conf"
options snd-intel-dspcfg dsp_driver=0
softdep snd_hda_intel pre: snd_sof_pci_intel_cnl snd_sof_pci_intel_icl snd_sof_pci_intel_tgl snd_sof_pci_intel_mtl snd_sof_intel_hda_generic
softdep snd_sof_intel_hda_generic pre: snd_soc_hdac_hda snd_soc_skl_hda_dsp
EOF_SOF

    # Stage Tinexus Plymouth shutdown/restart theme + boot-ownership drop-in before dracut
    if [ -d "$PROJECT_DIR/data/plymouth/themes/tinexus" ]; then
        mkdir -p "$ROOTFS_DIR/usr/share/plymouth/themes/tinexus"
        cp -L "$PROJECT_DIR/data/plymouth/themes/tinexus/"* "$ROOTFS_DIR/usr/share/plymouth/themes/tinexus/"
        chmod 0644 "$ROOTFS_DIR/usr/share/plymouth/themes/tinexus/"*
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth \
                /usr/share/plymouth/themes/tinexus/tinexus.plymouth 200 2>/dev/null || true
        chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            update-alternatives --set default.plymouth \
                /usr/share/plymouth/themes/tinexus/tinexus.plymouth 2>/dev/null || true
    fi

    # Finalize target rootfs /boot kernel, modules, and generic dracut initramfs (single apt-owned kernel)
    info "Generating generic target initramfs via dracut (--no-hostonly) for kernel $KVER..."
    chmod 0644 "$ROOTFS_DIR/boot/vmlinuz-$KVER"
    ln -sf "vmlinuz-$KVER" "$ROOTFS_DIR/boot/vmlinuz"
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        depmod -a "$KVER" </dev/null || fatal "depmod failed inside rootfs for kernel $KVER"
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dracut --force --no-hostonly --kver "$KVER" "/boot/initrd.img-$KVER" </dev/null || \
        fatal "dracut failed to generate generic target initramfs for $KVER"
    [ -s "$ROOTFS_DIR/boot/initrd.img-$KVER" ] || fatal "Generated target initrd missing: $ROOTFS_DIR/boot/initrd.img-$KVER"
    chmod 0644 "$ROOTFS_DIR/boot/initrd.img-$KVER"
    ln -sf "initrd.img-$KVER" "$ROOTFS_DIR/boot/initrd.img"

    info "Verifying storage drivers inside generated target dracut initrd (/boot/initrd.img-$KVER)..."
    local lsinit_out
    lsinit_out="$(chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        lsinitrd "/boot/initrd.img-$KVER" </dev/null 2>/dev/null || true)"
    for drv in nvme ahci usb-storage; do
        grep -E -q "(^|/)${drv}\.ko(\.zst|\.xz|\.gz)?$" <<< "$lsinit_out" || \
            fatal "Target dracut initrd missing storage driver '$drv'!"
    done
    grep -E "(^|/)(nvme|ahci|usb-storage)\.ko(\.zst|\.xz|\.gz)?$" <<< "$lsinit_out" || true
    info "Verified storage drivers (nvme, ahci, usb-storage) present in /boot/initrd.img-$KVER."

    # Clean apt archive cache before squashfs assembly
    chroot "$ROOTFS_DIR" env -i \
        DEBIAN_FRONTEND=noninteractive \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        apt-get -o Dpkg::Use-Pty=false clean </dev/null
    rm -rf "$ROOTFS_DIR/var/cache/apt/archives"/*.deb "$ROOTFS_DIR/var/cache/apt/archives/partial"/*

    # Guard against accidentally shipping tinexus.sources or a test keyring before repo launch
    if [ "$ENABLE_TINEXUS_APT" != "1" ]; then
        if [ -f "$ROOTFS_DIR/etc/apt/sources.list.d/tinexus.sources" ] || [ -f "$ROOTFS_DIR/etc/apt/sources.list.d/tinexus.list" ]; then
            fatal "tinexus.sources/list found in rootfs while ENABLE_TINEXUS_APT!=1!"
        fi
    else
        if [ ! -f "$ROOTFS_DIR/usr/share/keyrings/tinexus-archive-keyring.gpg" ]; then
            fatal "ENABLE_TINEXUS_APT=1 but /usr/share/keyrings/tinexus-archive-keyring.gpg is missing in rootfs!"
        fi
        kr_uids_iso="$(gpg --show-keys --with-colons "$ROOTFS_DIR/usr/share/keyrings/tinexus-archive-keyring.gpg" 2>/dev/null | awk -F: '/^uid:/ {print $10}')"
        [ -n "$kr_uids_iso" ] || fatal "Invalid public keyring in rootfs /usr/share/keyrings/tinexus-archive-keyring.gpg!"
        if printf '%s\n' "$kr_uids_iso" | grep -qiE 'throwaway|untrusted|example\.invalid|example\.com|localhost|dummy|fake|temp|test[- ]key'; then
            fatal "REFUSING to ship test/throwaway GPG key in ISO: $kr_uids_iso"
        fi
    fi

    # Fail build if any private signing key material leaked into rootfs
    for key_dir in "$ROOTFS_DIR/etc/apt" "$ROOTFS_DIR/usr/share/keyrings" "$ROOTFS_DIR/etc/tinexus" "$ROOTFS_DIR/root/.gnupg" "$ROOTFS_DIR/home"; do
        [ -d "$key_dir" ] || continue
        if grep -rlaE 'PRIVATE KEY BLOCK' "$key_dir" 2>/dev/null | grep -q .; then
            fatal "Private key material detected inside rootfs under $key_dir!"
        fi
        if find "$key_dir" \( -name 'secring*.gpg' -o -name 'private-keys-v1.d' \) 2>/dev/null | grep -q .; then
            fatal "GnuPG secret keyring detected inside rootfs under $key_dir!"
        fi
    done

    # Clean up policy-rc.d, remove build-host /etc/resolv.conf copy, and unmount virtual filesystems
    rm -f "$ROOTFS_DIR/usr/sbin/policy-rc.d"
    rm -f "$ROOTFS_DIR/etc/resolv.conf"
    if [ -e "$ROOTFS_DIR/etc/resolv.conf" ] || [ -L "$ROOTFS_DIR/etc/resolv.conf" ]; then
        fatal "Build-host /etc/resolv.conf was not removed from rootfs!"
    fi
    info "Removed build-host /etc/resolv.conf from rootfs (managed by NetworkManager at runtime)."

    # Clear build-time machine-id and link /var/lib/dbus/machine-id -> /etc/machine-id
    # so every live boot (systemd) and installed system (Calamares machineid module)
    # generates its own unique ID.
    mkdir -p "$ROOTFS_DIR/var/lib/dbus"
    rm -f "$ROOTFS_DIR/etc/machine-id" "$ROOTFS_DIR/var/lib/dbus/machine-id"
    : > "$ROOTFS_DIR/etc/machine-id"
    chmod 0444 "$ROOTFS_DIR/etc/machine-id"
    ln -sf /etc/machine-id "$ROOTFS_DIR/var/lib/dbus/machine-id"
    if [ ! -f "$ROOTFS_DIR/etc/machine-id" ] || [ -s "$ROOTFS_DIR/etc/machine-id" ]; then
        fatal "/etc/machine-id is missing or non-empty in rootfs!"
    fi
    if [ "$(readlink "$ROOTFS_DIR/var/lib/dbus/machine-id" 2>/dev/null)" != "/etc/machine-id" ]; then
        fatal "/var/lib/dbus/machine-id is not a symlink to /etc/machine-id!"
    fi
    info "Cleared /etc/machine-id and linked /var/lib/dbus/machine-id -> /etc/machine-id."
    local rem_debs
    rem_debs="$(find "$ROOTFS_DIR/var/cache/apt/archives" -maxdepth 1 -name '*.deb' 2>/dev/null | wc -l)"
    info "Cleaned rootfs apt archive cache (remaining .debs: $rem_debs)."

    # Precompile AppArmor binary policy cache strictly using the TARGET ISO kernel's
    # feature ABI (never a mismatched host/WSL kernel). AppArmor remains enabled.
    local aa_target_kver aa_features_src="" aa_features_tmp="" aa_cache_dir=""
    aa_target_kver="$(basename "$(find "$ROOTFS_DIR/lib/modules" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -n 1)" 2>/dev/null || true)"
    if [ -n "${APPARMOR_FEATURES_FILE:-}" ]; then
        [ -f "$APPARMOR_FEATURES_FILE" ] || fatal "APPARMOR_FEATURES_FILE not found: $APPARMOR_FEATURES_FILE"
        aa_features_src="$APPARMOR_FEATURES_FILE"
        info "Using explicit AppArmor features file: $aa_features_src"
    elif [ -n "$aa_target_kver" ] && [ -f "$PROJECT_DIR/data/apparmor/features-${aa_target_kver}" ]; then
        aa_features_src="$PROJECT_DIR/data/apparmor/features-${aa_target_kver}"
        info "Using repo AppArmor features file for $aa_target_kver: $aa_features_src"
    elif [ -n "$aa_target_kver" ] && [ "$(uname -r)" = "$aa_target_kver" ] \
         && [ -d /sys/kernel/security/apparmor/features ] \
         && ! grep -qiE 'microsoft|wsl' /proc/sys/kernel/osrelease 2>/dev/null \
         && command -v aa-features-abi >/dev/null 2>&1; then
        mkdir -p "$WORK_DIR"
        aa_features_tmp="$WORK_DIR/apparmor-features-${aa_target_kver}"
        aa-features-abi -x --write="$aa_features_tmp"
        aa_features_src="$aa_features_tmp"
        info "Extracted AppArmor features from matching target kernel ($aa_target_kver)."
    else
        warn "Skipping AppArmor cache precompile: host kernel ($(uname -r)) does not match target ISO kernel (${aa_target_kver:-unknown}) and no APPARMOR_FEATURES_FILE was supplied. AppArmor remains enabled and will compile on first boot."
    fi

    if [ -n "$aa_features_src" ] && [ -x "$ROOTFS_DIR/sbin/apparmor_parser" ]; then
        cp -f "$aa_features_src" "$ROOTFS_DIR/tmp/tinexus-aa-features"
        rm -rf "$ROOTFS_DIR/var/cache/apparmor"/*
        mkdir -m 0700 -p "$ROOTFS_DIR/var/cache/apparmor"
        info "Precompiling AppArmor cache for target kernel ${aa_target_kver:-unknown}..."
        chroot "$ROOTFS_DIR" env -i \
            PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            /sbin/apparmor_parser \
                --features-file=/tmp/tinexus-aa-features \
                --cache-loc=/var/cache/apparmor \
                --base=/etc/apparmor.d \
                -Q -W -T -r -- /etc/apparmor.d
        aa_cache_dir="$(chroot "$ROOTFS_DIR" env -i \
            PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
            /sbin/apparmor_parser \
                --features-file=/tmp/tinexus-aa-features \
                --cache-loc=/var/cache/apparmor \
                --print-cache-dir)"
        rm -f "$ROOTFS_DIR/tmp/tinexus-aa-features"
        [ -n "$aa_cache_dir" ] && [ -f "$ROOTFS_DIR$aa_cache_dir/.features" ] || fatal "AppArmor cache precompile produced no .features file in $aa_cache_dir!"
        local aa_count
        aa_count="$(find "$ROOTFS_DIR$aa_cache_dir" -maxdepth 1 -type f ! -name '.*' | wc -l)"
        [ "$aa_count" -gt 0 ] || fatal "AppArmor cache precompile produced 0 compiled profiles in $aa_cache_dir!"
        info "Precompiled $aa_count AppArmor profiles into $aa_cache_dir."
    fi

    # Run all ConditionNeedsUpdate tasks at build time so Live ISO boot skips them cleanly.
    info "Running build-time ldconfig, hwdb, journal catalog, and sysusers updates..."
    chroot "$ROOTFS_DIR" env -i \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/bash -c '
            set -euo pipefail
            ldconfig
            if command -v systemd-hwdb >/dev/null 2>&1; then
                systemd-hwdb update
            fi
            if command -v journalctl >/dev/null 2>&1; then
                journalctl --update-catalog
            fi
            if command -v systemd-sysusers >/dev/null 2>&1; then
                systemd-sysusers
            fi
        '

    info "Unmounting chroot virtual filesystems..."
    umount -lf "$ROOTFS_DIR/dev/pts" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/dev" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/sys" 2>/dev/null || true
    umount -lf "$ROOTFS_DIR/proc" 2>/dev/null || true

    # Write /etc/.updated and /var/.updated at the very end, strictly >= 1s newer than /usr mtime,
    # so systemd ConditionNeedsUpdate units (ldconfig, hwdb, journal catalog, sysusers) are skipped
    # on Live boot. Must stay immediately before mksquashfs after all /usr, /etc, and /var writes.
    local usr_mtime now_epoch stamp_epoch stamp_file
    usr_mtime="$(stat -c %Y "$ROOTFS_DIR/usr")"
    now_epoch="$(date +%s)"
    stamp_epoch="$((usr_mtime + 2))"
    if [ "$now_epoch" -gt "$stamp_epoch" ]; then
        stamp_epoch="$now_epoch"
    fi
    for stamp_file in "$ROOTFS_DIR/etc/.updated" "$ROOTFS_DIR/var/.updated"; do
        printf '%s\n' "# This file was created by Tinexus ISO build (mirrors systemd-update-done)." \
                      "TIMESTAMP_NSEC=${stamp_epoch}000000000" > "$stamp_file"
        chmod 0644 "$stamp_file"
        touch -d "@${stamp_epoch}" "$stamp_file"
        local actual_mtime
        actual_mtime="$(stat -c %Y "$stamp_file")"
        if [ "$actual_mtime" -lt "$((usr_mtime + 1))" ]; then
            fatal "$stamp_file mtime ($actual_mtime) is not at least 1s newer than /usr ($usr_mtime)!"
        fi
    done
    info "Stamped /etc/.updated and /var/.updated (stamp=$stamp_epoch, /usr=$usr_mtime)."

    info "Compressing rootfs with mksquashfs..."
    mkdir -p "$ISO_TREE/live"
    export SQUASHFS_OUT="$ISO_TREE/live/rootfs.squashfs"
    mksquashfs "$ROOTFS_DIR" "$SQUASHFS_OUT" -comp xz -b 1048576 -noappend -quiet
    if ! file -b "$SQUASHFS_OUT" | grep -qi "Squashfs"; then fatal "SquashFS generation failed."; fi
    success "SquashFS rootfs created: $(du -sh "$SQUASHFS_OUT" | cut -f1)"
}

# ── Initramfs Generation ──────────────────────────────────────────────────────
build_initramfs() {
    info "Preparing Initramfs..."
    mkdir -p "$ISO_TREE/boot" "$WORK_DIR"
    local supplied_initrd="$KERNEL_DIR/initramfs.img"
    export INITRAMFS_OUT="$ISO_TREE/boot/initramfs.img"

    info "Building minimal Tinexus cpio initramfs..."
    local init_staging="$WORK_DIR/initramfs_staging"
    mkdir -p "$init_staging"/{bin,sbin,dev,proc,sys,mnt,newroot,live,tmp}

    # Stage tinexus-splash and logo strictly from RELEASE_BIN_DIR (no stale fallback)
    SPLASH_BIN="$RELEASE_BIN_DIR/tinexus-splash"
    [ -f "$SPLASH_BIN" ] || fatal "tinexus-splash missing from $RELEASE_BIN_DIR (no fallback allowed)"
    if [ -n "$SPLASH_BIN" ]; then
        cp -L "$SPLASH_BIN" "$init_staging/bin/tinexus-splash"
        (ldd "$SPLASH_BIN" 2>/dev/null || true) | sed -n 's/.*=> \(.*\) (0x.*/\1/p' | while read -r lib; do
            [ -f "$lib" ] && { mkdir -p "$init_staging$(dirname "$lib")"; cp -L "$lib" "$init_staging$lib" 2>/dev/null || true; }
        done
        (ldd "$SPLASH_BIN" 2>/dev/null || true) | sed -n 's/^[[:space:]]*\(\/.*\) (0x.*/\1/p' | while read -r ld_loader; do
            [ -f "$ld_loader" ] && { mkdir -p "$init_staging$(dirname "$ld_loader")"; cp -L "$ld_loader" "$init_staging$ld_loader" 2>/dev/null || true; }
        done
        success "tinexus-splash staged from $SPLASH_BIN"
    else
        warn "tinexus-splash binary not found!"
    fi
    if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" ]; then
        cp -L "$PROJECT_DIR/assets/logo/tinexus-logo.png" "$init_staging/tinexus-logo.png"
    fi

    local bb_bin="$(command -v busybox || command -v sh || echo /bin/sh)"
    cp -L "$bb_bin" "$init_staging/bin/busybox"
    for cmd in sh cat ls mkdir rmdir mount umount mdev switch_root sleep usleep chroot grep dmesg clear head tail uname df seq basename dirname sed awk ln rm cp mv chmod chown tr cut wc find readlink stat touch lsmod insmod kill ps sync poweroff reboot losetup sort uniq setsid cttyhack; do
        ln -sf busybox "$init_staging/bin/$cmd" || true
    done

    (ldd "$bb_bin" 2>/dev/null || true) | sed -n 's/.*=> \(.*\) (0x.*/\1/p' | while read -r lib; do
        [ -f "$lib" ] && { mkdir -p "$init_staging$(dirname "$lib")"; cp -L "$lib" "$init_staging$lib" 2>/dev/null || true; }
    done
    (ldd "$bb_bin" 2>/dev/null || true) | sed -n 's/^[[:space:]]*\(\/.*\) (0x.*/\1/p' | while read -r ld_loader; do
        [ -f "$ld_loader" ] && { mkdir -p "$init_staging$(dirname "$ld_loader")"; cp -L "$ld_loader" "$init_staging$ld_loader" 2>/dev/null || true; }
    done

    # Stage blkid for dynamic filesystem label detection
    if [ -f "/usr/sbin/blkid" ]; then
        cp -L "/usr/sbin/blkid" "$init_staging/bin/"
        ldd "/usr/sbin/blkid" 2>/dev/null | sed -n 's/.*=> \(.*\) (0x.*/\1/p' | while read -r lib; do
            [ -f "$lib" ] && { mkdir -p "$init_staging$(dirname "$lib")"; cp -L "$lib" "$init_staging$lib" 2>/dev/null || true; }
        done
        ldd "/usr/sbin/blkid" 2>/dev/null | sed -n 's/^[[:space:]]*\(\/.*\) (0x.*/\1/p' | while read -r ld_loader; do
            [ -f "$ld_loader" ] && { mkdir -p "$init_staging$(dirname "$ld_loader")"; cp -L "$ld_loader" "$init_staging$ld_loader" 2>/dev/null || true; }
        done
    fi

    # Stage kmod/modprobe for automatic module dependency resolution
    if [ -f "/usr/bin/kmod" ]; then
        cp -L "/usr/bin/kmod" "$init_staging/bin/"
        mkdir -p "$init_staging/sbin" "$init_staging/bin"
        ln -sf ../bin/kmod "$init_staging/sbin/modprobe"
        ln -sf kmod "$init_staging/bin/modprobe"
        ln -sf ../bin/kmod "$init_staging/sbin/depmod"
        ln -sf kmod "$init_staging/bin/depmod"
        ldd "/usr/bin/kmod" 2>/dev/null | sed -n 's/.*=> \(.*\) (0x.*/\1/p' | while read -r lib; do
            [ -f "$lib" ] && { mkdir -p "$init_staging$(dirname "$lib")"; cp -L "$lib" "$init_staging$lib" 2>/dev/null || true; }
        done
        ldd "/usr/bin/kmod" 2>/dev/null | sed -n 's/^[[:space:]]*\(\/.*\) (0x.*/\1/p' | while read -r ld_loader; do
            [ -f "$ld_loader" ] && { mkdir -p "$init_staging$(dirname "$ld_loader")"; cp -L "$ld_loader" "$init_staging$ld_loader" 2>/dev/null || true; }
        done
    fi

    # Stage modprobe priority configuration in initramfs (auto-detect dsp_driver=0)
    info "Staging audio driver priority configuration into initramfs (/etc/modprobe.d/sof-priority.conf)..."
    mkdir -p "$init_staging/etc/modprobe.d"
    cat << 'EOF' > "$init_staging/etc/modprobe.d/sof-priority.conf"
# Universal DSP driver configuration for Intel hardware platforms (0=auto-detect)
options snd-intel-dspcfg dsp_driver=0

# Ensure SOF drivers are loaded and preferred before snd_hda_intel on Intel DSP platforms
softdep snd_hda_intel pre: snd_sof_pci_intel_cnl snd_sof_pci_intel_icl snd_sof_pci_intel_tgl snd_sof_pci_intel_mtl snd_sof_intel_hda_generic

# Ensure generic ASoC HDA bridge and DSP machine driver are available with SOF
softdep snd_sof_intel_hda_generic pre: snd_soc_hdac_hda snd_soc_skl_hda_dsp
EOF

    # Stage full universal GPU firmware (Intel i915/xe, AMD amdgpu/radeon) into initramfs
    # so early kernel request_firmware() succeeds across all supported GPU generations.
    if [ -d "$ROOTFS_DIR/lib/firmware" ]; then
        for fw_dir in i915 xe amdgpu radeon; do
            if [ -d "$ROOTFS_DIR/lib/firmware/$fw_dir" ]; then
                mkdir -p "$init_staging/lib/firmware/$fw_dir"
                cp -rL "$ROOTFS_DIR/lib/firmware/$fw_dir/." "$init_staging/lib/firmware/$fw_dir/" 2>/dev/null \
                    || cp -a "$ROOTFS_DIR/lib/firmware/$fw_dir/." "$init_staging/lib/firmware/$fw_dir/"
            fi
        done
        if command -v zstd >/dev/null 2>&1; then
            find "$init_staging/lib/firmware" -type f -name "*.zst" -exec zstd -d -f --rm {} + 2>/dev/null || true
        else
            warn "zstd not found on host; compressed .zst GPU firmware inside initramfs may not load during early boot."
        fi
        success "Staged universal GPU firmware into initramfs: i915=$(find "$init_staging/lib/firmware/i915" -type f 2>/dev/null | wc -l), xe=$(find "$init_staging/lib/firmware/xe" -type f 2>/dev/null | wc -l), amdgpu=$(find "$init_staging/lib/firmware/amdgpu" -type f 2>/dev/null | wc -l), radeon=$(find "$init_staging/lib/firmware/radeon" -type f 2>/dev/null | wc -l)."
    fi

    mkdir -p "$init_staging/lib/modules/$KVER" "$init_staging/lib/modules" "$init_staging/etc"
    if [ -d "$ROOTFS_DIR/lib/modules/$KVER" ] && [ -f "$ROOTFS_DIR/lib/modules/$KVER/modules.dep" ]; then
        local -a BASE_INITRD_MODULES=(
            isofs udf nls_utf8 nls_iso8859-1 nls_cp437 nls_ascii
            ahci libahci nvme nvme-core nvme-auth nvme-keyring hkdf
            uas usb-storage xhci-pci xhci-hcd ehci-pci ehci-hcd
            virtio virtio_ring virtio_pci virtio_pci_modern_dev virtio_blk virtio_scsi
            overlay virtio_input evdev hid hid-generic usbhid
            "pinctrl-*" intel-lpss intel-lpss-pci
            i2c-core i2c-algo-bit i2c-designware-core i2c-designware-pci i2c-designware-platform
            i2c-hid i2c-hid-acpi hid-multitouch psmouse
        )
        local -a GPU_TOPLEVEL_MODULES=(
            i915 xe amdgpu radeon virtio_dma_buf virtio-gpu bochs
        )
        stage_modules_from_closure "$ROOTFS_DIR/lib/modules/$KVER" "$init_staging" "$KVER" "$ROOTFS_DIR" "" "${BASE_INITRD_MODULES[@]}"
        stage_modules_from_closure "$ROOTFS_DIR/lib/modules/$KVER" "$init_staging" "$KVER" "$ROOTFS_DIR" "$init_staging/etc/gpu-modules.order" "${GPU_TOPLEVEL_MODULES[@]}"
        cp "$ROOTFS_DIR/lib/modules/$KVER"/modules.order "$init_staging/lib/modules/$KVER/" 2>/dev/null || true
        cp "$ROOTFS_DIR/lib/modules/$KVER"/modules.builtin* "$init_staging/lib/modules/$KVER/" 2>/dev/null || true
        if [ -f "/usr/sbin/depmod" ]; then
            /usr/sbin/depmod -b "$init_staging" "$KVER" 2>/dev/null || true
        fi
    fi

    cat > "$init_staging/init" << 'EOINIT'
#!/bin/sh
# ── Tinexus OS Early Boot Initramfs Script ─────────────────────────────────────
# Mount essential virtual filesystems
/bin/mount -t proc proc /proc 2>/dev/null
/bin/mount -t sysfs sysfs /sys 2>/dev/null
/bin/mount -t devtmpfs devtmpfs /dev 2>/dev/null || /bin/mdev -s 2>/dev/null

# Parse debug / shell break flags BEFORE binding any stdio to /dev/console
IS_DEBUG=0
CMDLINE=""
if [ -f /proc/cmdline ]; then
    CMDLINE=$(cat /proc/cmdline)
    case "$CMDLINE" in
        *tinexus.debug*|*rd.break*|*break*|*single*)
            IS_DEBUG=1
            ;;
    esac
fi

mkdir -p /run/initramfs
if [ "$IS_DEBUG" = "1" ]; then
    if [ -c /dev/console ]; then
        exec </dev/console >/dev/console 2>&1
    fi
else
    exec >/run/initramfs/init.log 2>&1
    echo "0 0 0 0" > /proc/sys/kernel/printk 2>/dev/null || true
    printf '\033[?25l\033[?1c\033[30;40m\033[2J\033[H' > /dev/tty0 2>/dev/null || true
    printf '\033[?25l\033[?1c\033[30;40m\033[2J\033[H' > /dev/tty1 2>/dev/null || true
    printf '\033[?25l\033[?1c\033[30;40m\033[2J\033[H' > /dev/tty2 2>/dev/null || true
fi

log_step() {
    echo ">>> [TINEXUS-STEP] $1" >> /run/initramfs/init.log
    if [ "$IS_DEBUG" = "1" ]; then
        echo ">>> [TINEXUS-STEP] $1"
        echo "<6>>>> [TINEXUS-STEP] $1" > /dev/kmsg 2>/dev/null || true
    fi
}

log_step "STEP 1: Initramfs mounted /proc, /sys, /dev successfully."
if [ "$IS_DEBUG" = "1" ]; then
    log_step "DEBUG MODE ACTIVE (detected in cmdline: $CMDLINE)"
fi
echo 15 > /tmp/splash_progress 2>/dev/null || true

# Start splash at t ≈ 0s on simpledrm/efifb immediately after /proc, /sys, /dev mount
if [ "$IS_DEBUG" != "1" ] && [ -x /bin/tinexus-splash ]; then
    /bin/tinexus-splash &
fi

log_step "STEP 2: Loading hardware drivers in strict dependency order..."

KVER="$(uname -r 2>/dev/null || echo '')"

load_mod() {
    local m="$1"
    # Try modprobe first
    modprobe -d / "$m" 2>/dev/null
    if [ $? -eq 0 ]; then
        return 0
    fi
    # Direct insmod fallback
    for p in "/lib/modules/$KVER" /lib/modules; do
        if [ -f "$p/$m.ko" ]; then
            insmod "$p/$m.ko" 2>/dev/null && return 0
        fi
    done
    return 1
}

# 1. Storage & bus controllers (with sub-dependencies and NLS charsets)
# Universal: USB xHCI/EHCI, SCSI, SATA AHCI, NVMe, VirtIO, NLS charsets, ISOFS, UDF, OverlayFS
for m in virtio virtio_ring virtio_pci virtio_pci_modern_dev virtio_blk virtio_scsi \
         xhci-hcd xhci-pci ehci-hcd ehci-pci libahci ahci \
         nls_cp437 nls_iso8859-1 nls_utf8 nls_ascii isofs udf \
         hkdf nvme-keyring nvme-auth nvme-core nvme usb-storage uas overlay; do
    load_mod "$m" || true
done

# 2. Universal input & platform device coldplug via sysfs MODALIAS autoloading
log_step "Autoloading input and platform bus drivers via sysfs MODALIAS..."
find /sys/devices -name modalias 2>/dev/null | while read -r mfile; do
    [ -f "$mfile" ] || continue
    alias="$(cat "$mfile" 2>/dev/null)"
    [ -n "$alias" ] && modprobe -b -q "$alias" 2>/dev/null || true
done

# Fallback direct load for standard input & HID drivers
for m in psmouse hid hid-generic usbhid evdev i2c-hid i2c-hid-acpi hid-multitouch virtio_input; do
    load_mod "$m" || true
done

# 3. Graphics display drivers (dependency-ordered closure from /etc/gpu-modules.order)
if [ -f /etc/gpu-modules.order ]; then
    while IFS= read -r m || [ -n "$m" ]; do
        [ -n "$m" ] || continue
        load_mod "$m" || true
    done < /etc/gpu-modules.order
else
    for m in i915 xe amdgpu radeon virtio_dma_buf virtio-gpu bochs; do
        load_mod "$m" || true
    done
fi

# 4. Wait briefly only if block devices haven't enumerated yet
for _w in 1 2 3 4 5 6 7 8; do
    ls /sys/block/sd* /sys/block/nvme* /sys/block/sr* /sys/block/vd* >/dev/null 2>&1 && break
    usleep 100000 2>/dev/null || sleep 1
done
/bin/mdev -s 2>/dev/null

log_step "STEP 3: Hardware drivers loaded. Verifying DRI / DRM subsystem..."
if [ -d /dev/dri ]; then
    log_step "Found /dev/dri directory with nodes:"
    for node in /dev/dri/*; do
        [ -e "$node" ] && log_step "  - $node"
    done
else
    log_step "WARNING: /dev/dri directory not found after driver load!"
fi

if [ -d /sys/class/drm ]; then
    log_step "Found /sys/class/drm entries:"
    for conn in /sys/class/drm/*; do
        [ -e "$conn" ] || continue
        cname=$(basename "$conn")
        if [ -f "$conn/status" ]; then
            cstat=$(cat "$conn/status" 2>/dev/null || echo "unknown")
            log_step "  - $cname (status: $cstat)"
        else
            log_step "  - $cname"
        fi
    done
else
    log_step "WARNING: /sys/class/drm not found!"
fi

log_step "STEP 4: Scanning for Live CD / USB media..."
echo 25 > /tmp/splash_progress 2>/dev/null || true

# Parse kernel command line parameters for hints
TARGET_LABEL="TINEXUS_LIVE"
TARGET_UUID=""
SQUASH_PATH="live/rootfs.squashfs"

if [ -n "$CMDLINE" ]; then
    for param in $CMDLINE; do
        case "$param" in
            root=live:CDLABEL=*)
                TARGET_LABEL="${param#root=live:CDLABEL=}"
                ;;
            root=live:LABEL=*)
                TARGET_LABEL="${param#root=live:LABEL=}"
                ;;
            root=live:UUID=*)
                TARGET_UUID="${param#root=live:UUID=}"
                ;;
            root=LABEL=*)
                TARGET_LABEL="${param#root=LABEL=}"
                ;;
            root=UUID=*)
                TARGET_UUID="${param#root=UUID=}"
                ;;
            rd.live.dir=*)
                LIVE_DIR="${param#rd.live.dir=}"
                LIVE_DIR="${LIVE_DIR#/}"
                ;;
            rd.live.squashimg=*)
                SQUASH_IMG="${param#rd.live.squashimg=}"
                ;;
        esac
    done
    if [ -n "$LIVE_DIR" ] && [ -n "$SQUASH_IMG" ]; then
        SQUASH_PATH="$LIVE_DIR/$SQUASH_IMG"
    fi
fi

mkdir -p /dev/disk/by-label /dev/disk/by-uuid /mnt

ROOT_DEV=""

# Function to mount a candidate block device smartly based on detected filesystem type
try_mount_candidate() {
    local cand="$1"
    local fstype="$2"
    [ -b "$cand" ] || return 1

    # Determine filesystem mount options based on detected fstype
    local opts_list=""
    case "$fstype" in
        iso9660) opts_list="-t iso9660 -o ro;-o ro" ;;
        vfat|fat|msdos) opts_list="-t vfat -o ro;-o ro" ;;
        udf) opts_list="-t udf -o ro;-o ro" ;;
        ext*|btrfs|xfs) opts_list="-o ro" ;;
        *) opts_list="-t iso9660 -o ro;-o ro;-t vfat -o ro" ;;
    esac

    local old_ifs="$IFS"
    IFS=";"
    for mopts in $opts_list; do
        IFS="$old_ifs"
        if /bin/mount $mopts "$cand" /mnt 2>/dev/null; then
            # Verify authoritative squashfs path or fallback path
            if [ -f "/mnt/$SQUASH_PATH" ] && [ -s "/mnt/$SQUASH_PATH" ]; then
                log_step "SUCCESS: Found $SQUASH_PATH on $cand (mount $mopts)"
                ROOT_DEV="$cand"
                IFS="$old_ifs"
                return 0
            elif [ -f "/mnt/rootfs.squashfs" ] && [ -s "/mnt/rootfs.squashfs" ]; then
                log_step "SUCCESS: Found rootfs.squashfs on $cand (mount $mopts)"
                SQUASH_PATH="rootfs.squashfs"
                ROOT_DEV="$cand"
                IFS="$old_ifs"
                return 0
            fi
            /bin/umount /mnt 2>/dev/null || true
        fi
        IFS=";"
    done
    IFS="$old_ifs"
    return 1
}

# Exhaustive retry loop (up to 20 attempts, 1s interval)
for attempt in $(seq 1 20); do
    echo $((20 + attempt * 3)) > /tmp/splash_progress 2>/dev/null
    /bin/mdev -s 2>/dev/null

    # Collect all candidate block devices from /sys/block/
    PRIORITY_CANDIDATES=""
    OTHER_CANDIDATES=""

    for b in /sys/block/*; do
        [ -e "$b" ] || continue
        devname=$(basename "$b")
        case "$devname" in
            loop*|ram*|zram*) continue ;;
        esac

        # Check whole device first, then any numbered/partition sub-devices
        for cand in "/dev/$devname" "/dev/${devname}"p* "/dev/${devname}"[0-9]*; do
            [ -b "$cand" ] || continue

            # Probe block device details with blkid
            CAND_TYPE=""
            CAND_LABEL=""
            CAND_UUID=""
            if [ -x /bin/blkid ]; then
                BLK_OUT=$(/bin/blkid "$cand" 2>/dev/null || true)
                if [ -n "$BLK_OUT" ]; then
                    CAND_TYPE=$(echo "$BLK_OUT" | sed -n 's/.*TYPE="\([^"]*\)".*/\1/p')
                    CAND_LABEL=$(echo "$BLK_OUT" | sed -n 's/.*LABEL="\([^"]*\)".*/\1/p')
                    CAND_UUID=$(echo "$BLK_OUT" | sed -n 's/.*UUID="\([^"]*\)".*/\1/p')

                    # Create dynamic by-label and by-uuid symlinks
                    [ -n "$CAND_LABEL" ] && ln -sf "$cand" "/dev/disk/by-label/$CAND_LABEL" 2>/dev/null || true
                    [ -n "$CAND_UUID" ] && ln -sf "$cand" "/dev/disk/by-uuid/$CAND_UUID" 2>/dev/null || true
                fi
            fi

            # Check if this candidate matches target label or target UUID
            is_priority=0
            if [ -n "$TARGET_LABEL" ] && [ "$CAND_LABEL" = "$TARGET_LABEL" ]; then
                is_priority=1
            elif [ -n "$TARGET_UUID" ] && [ "$CAND_UUID" = "$TARGET_UUID" ]; then
                is_priority=1
            fi

            if [ "$is_priority" = "1" ]; then
                PRIORITY_CANDIDATES="$PRIORITY_CANDIDATES $cand|$CAND_TYPE"
            else
                OTHER_CANDIDATES="$OTHER_CANDIDATES $cand|$CAND_TYPE"
            fi
        done
    done

    # Test priority candidates first (label / UUID match)
    for entry in $PRIORITY_CANDIDATES; do
        cand="${entry%%|*}"
        fstype="${entry#*|}"
        if try_mount_candidate "$cand" "$fstype"; then
            break 2
        fi
    done

    # Then test all other block device candidates
    for entry in $OTHER_CANDIDATES; do
        cand="${entry%%|*}"
        fstype="${entry#*|}"
        if try_mount_candidate "$cand" "$fstype"; then
            break 2
        fi
    done

    usleep 200000 2>/dev/null || sleep 1
done

if [ -z "$ROOT_DEV" ] || [ ! -f "/mnt/$SQUASH_PATH" ]; then
    log_step "================================================================"
    log_step "FATAL: $SQUASH_PATH not found on any storage device after 20s!"
    log_step "================================================================"
    log_step "--- DIAGNOSTIC SUMMARY FOR BOOT FAILURE TRIAGE ---"
    log_step "Kernel release (uname -r): $(uname -r 2>/dev/null)"
    log_step "Kernel cmdline: $CMDLINE"
    log_step "1. Detected block devices in /proc/partitions:"
    cat /proc/partitions > /dev/console 2>&1 || true
    log_step "2. Detected USB devices in /sys/bus/usb/devices/:"
    ls -la /sys/bus/usb/devices/ > /dev/console 2>&1 || true
    log_step "3. blkid output across all block nodes:"
    /bin/blkid /dev/sd* /dev/sr* /dev/nvme* /dev/vd* 2>/dev/null > /dev/console 2>&1 || true
    log_step "4. Loaded kernel modules:"
    cat /proc/modules > /dev/console 2>&1 || true
    log_step "================================================================"
    log_step "Dropping to emergency recovery shell on /dev/console..."
    exec /bin/sh </dev/console >/dev/console 2>&1
fi

log_step "STEP 5: Storage media located on $ROOT_DEV (mount path: /mnt/$SQUASH_PATH)."
mkdir -p /newroot

log_step "STEP 6: Setting up writable OverlayFS (RAM tmpfs + SquashFS lowerdir)..."
mkdir -p /rofs /cow /newroot
/bin/mount -t squashfs -o ro "/mnt/$SQUASH_PATH" /rofs
MNT_STATUS=$?
if [ $MNT_STATUS -ne 0 ]; then
    log_step "FATAL: mount -t squashfs /mnt/$SQUASH_PATH failed with exit code $MNT_STATUS!"
    exec /bin/sh </dev/console >/dev/console 2>&1
fi

# Mount dynamic tmpfs for copy-on-write upper and work directories (up to 4GB dynamic RAM ceiling)
/bin/mount -t tmpfs -o size=4G,mode=0755 tmpfs /cow
mkdir -p /cow/upper /cow/work

# Mount OverlayFS uniting read-only SquashFS and writable tmpfs into /newroot
/bin/mount -t overlay overlay -o lowerdir=/rofs,upperdir=/cow/upper,workdir=/cow/work /newroot
OVERLAY_STATUS=$?
if [ $OVERLAY_STATUS -ne 0 ]; then
    log_step "WARNING: OverlayFS mount failed ($OVERLAY_STATUS)! Falling back to direct SquashFS read-only mount..."
    /bin/mount -t squashfs -o ro "/mnt/$SQUASH_PATH" /newroot
else
    log_step "STEP 7: Writable OverlayFS mounted successfully on /newroot."
    df -h /newroot >> /run/initramfs/init.log 2>&1 || true
fi

log_step "STEP 8: Mounting virtual filesystems into /newroot..."
/bin/mount -t devtmpfs devtmpfs /newroot/dev 2>/dev/null || true
mkdir -p /newroot/dev/shm /newroot/dev/pts
/bin/mount -t tmpfs tmpfs /newroot/dev/shm 2>/dev/null || true
/bin/mount -t devpts devpts /newroot/dev/pts 2>/dev/null || true
/bin/mount -t proc proc /newroot/proc 2>/dev/null || true
/bin/mount -t sysfs sysfs /newroot/sys 2>/dev/null || true
/bin/mount -t tmpfs -o mode=0755,nosuid,nodev tmpfs /newroot/run 2>/dev/null || true
/bin/mount -t tmpfs tmpfs /newroot/tmp 2>/dev/null || true

# Preserve initramfs /run/tinexus-splash/splash.pid (0700/0600) across switch_root
# so sddm/greetd root ExecStartPre (--stop-existing) can find and stop it cleanly.
if [ -d /run/tinexus-splash ] && [ -f /run/tinexus-splash/splash.pid ]; then
    mkdir -m 0700 -p /newroot/run/tinexus-splash
    cp -pf /run/tinexus-splash/splash.pid /newroot/run/tinexus-splash/splash.pid 2>/dev/null || true
    chmod 0700 /newroot/run/tinexus-splash 2>/dev/null || true
    chmod 0600 /newroot/run/tinexus-splash/splash.pid 2>/dev/null || true
    log_step "STEP 8.2: Preserved /run/tinexus-splash/splash.pid across switch_root."
fi

# Preserve the mounted live medium (USB or DVD/ISO) across switch_root inside /run/live/medium
# so Calamares unpackfs can read /run/live/medium/live/rootfs.squashfs.
mkdir -p /newroot/run/live/medium
if /bin/mount --move /mnt /newroot/run/live/medium 2>/dev/null; then
    log_step "STEP 8.5: Moved live medium /mnt -> /newroot/run/live/medium."
elif /bin/mount --bind /mnt /newroot/run/live/medium 2>/dev/null; then
    log_step "STEP 8.5: Bound live medium /mnt -> /newroot/run/live/medium."
else
    log_step "ERROR: Failed to expose live medium at /newroot/run/live/medium!"
fi

log_step "STEP 9: Setting up live session directories (/home/tinexus, /root)..."
mkdir -p /newroot/home/tinexus/Desktop /newroot/home/tinexus/Pictures /newroot/home/tinexus/.config
chown -R 1000:1000 /newroot/home/tinexus 2>/dev/null || true
mkdir -p /newroot/root

log_step "STEP 10: Verifying /newroot/usr/bin/tinexus-serviced and dynamic environment..."
if [ ! -f /newroot/usr/bin/tinexus-serviced ]; then
    log_step "FATAL: /newroot/usr/bin/tinexus-serviced DOES NOT EXIST!"
    ls -la /newroot/usr/bin/ > /dev/console 2>&1 || true
    exec /bin/sh </dev/console >/dev/console 2>&1
fi
if [ ! -x /newroot/usr/bin/tinexus-serviced ]; then
    log_step "WARNING: Setting chmod 0755 on /newroot/usr/bin/tinexus-serviced..."
    chmod 0755 /newroot/usr/bin/tinexus-serviced
fi

chroot_test=$(chroot /newroot /bin/sh -c "echo OK" 2>&1)
log_step "Chroot environment check into /newroot: $chroot_test"

# If debug was requested, drop to interactive shell before switch_root
if [ "$IS_DEBUG" = "1" ]; then
    log_step "================================================================"
    log_step "DEBUG SHELL ACTIVATED (triggered by kernel cmdline)"
    log_step "System state: SquashFS mounted at /newroot, USB at /mnt"
    log_step "Type 'exit' to resume boot and proceed to switch_root."
    log_step "================================================================"
    /bin/sh </dev/console >/dev/console 2>&1
    log_step "Debug shell exited. Resuming switch_root handoff..."
fi

log_step "STEP 11: ABOUT TO EXECUTE switch_root into init system..."
echo 100 > /tmp/splash_progress 2>/dev/null

INIT_EXEC="/sbin/init"
if [ ! -x "/newroot$INIT_EXEC" ]; then
    if [ -x "/newroot/lib/systemd/systemd" ]; then
        INIT_EXEC="/lib/systemd/systemd"
    elif [ -x "/newroot/usr/lib/systemd/systemd" ]; then
        INIT_EXEC="/usr/lib/systemd/systemd"
    elif [ -x "/newroot/bin/systemd" ]; then
        INIT_EXEC="/bin/systemd"
    fi
fi
if [ "$IS_DEBUG" != "1" ]; then
    echo "0 0 0 0" > /proc/sys/kernel/printk 2>/dev/null || true
    # Hide cursor only — do NOT clear tty0/tty1 with ESC[2J, which erases the splash
    # logo and #191816 backdrop while tinexus-splash is still painting only the spinner.
    printf '\033[?25l\033[?1c' > /dev/tty0 2>/dev/null || true
    printf '\033[?25l\033[?1c' > /dev/tty1 2>/dev/null || true
fi
log_step "Executing switch_root -c /dev/console /newroot $INIT_EXEC..."
exec switch_root -c /dev/console /newroot "$INIT_EXEC"

# Fallback: if switch_root returns or fails
log_step "FATAL: switch_root failed or returned unexpectedly! Exit code: $?"
log_step "Dropping to emergency fallback shell on /dev/console..."
exec /bin/sh </dev/console >/dev/console 2>&1
EOINIT
    chmod 0755 "$init_staging/init"
    (cd "$init_staging" && find . | cpio -o -H newc 2>/dev/null | gzip -9 > "$INITRAMFS_OUT")
    gzip -dc "$INITRAMFS_OUT" | cpio -i --to-stdout init 2>/dev/null | grep -q 'mount --move /mnt /newroot/run/live/medium' || \
        fatal "Generated initramfs init is missing /run/live/medium mount handoff!"
    info "Verified /run/live/medium mount handoff present inside $INITRAMFS_OUT."
    success "Initramfs ready: $(du -sh "$INITRAMFS_OUT" | cut -f1)"

    cp -L "$VMLINUZ" "$ISO_TREE/boot/vmlinuz"
    chmod 0644 "$ISO_TREE/boot/vmlinuz"
    success "Kernel staged: $(du -sh "$ISO_TREE/boot/vmlinuz" | cut -f1)"
}

# ── GRUB Configurations ───────────────────────────────────────────────────────
generate_grub_config() {
    mkdir -p "$ISO_TREE/boot/grub/fonts" "$ISO_TREE/boot/grub/themes/tinexus" "$ISO_TREE/boot/grub/x86_64-efi"
    
    # Stage unicode font for gfxterm graphical rendering
    local font_src=""
    for candidate in /usr/share/grub/unicode.pf2 /boot/grub/unicode.pf2 /boot/grub/fonts/unicode.pf2 "$ROOTFS_DIR/usr/share/grub/unicode.pf2"; do
        if [ -f "$candidate" ]; then
            font_src="$candidate"
            break
        fi
    done
    if [ -n "$font_src" ]; then
        cp -L "$font_src" "$ISO_TREE/boot/grub/fonts/unicode.pf2"
        mkdir -p "$ROOTFS_DIR/boot/grub/fonts"
        cp -L "$font_src" "$ROOTFS_DIR/boot/grub/fonts/unicode.pf2"
        info "Staged unicode.pf2 font ($font_src) for gfxterm."
    else
        warn "unicode.pf2 not found! GRUB gfxterm box borders may render as ???."
    fi

    # Stage sleek dark Tinexus GRUB2 theme assets & Inter .pf2 fonts into the live ISO tree
    if [ -d "$PROJECT_DIR/data/grub/themes/tinexus" ]; then
        rm -rf "$ISO_TREE/boot/grub/themes/tinexus"
        mkdir -p "$ISO_TREE/boot/grub/themes/tinexus"
        cp -rf "$PROJECT_DIR/data/grub/themes/tinexus/"* "$ISO_TREE/boot/grub/themes/tinexus/"
        cp -f "$PROJECT_DIR/data/grub/themes/tinexus/LICENSE.txt" "$ISO_TREE/boot/grub/themes/tinexus/LICENSE.txt"
        info "Staged Tinexus GRUB theme into live ISO tree."
    fi

    cat > "$ISO_TREE/boot/grub/grub.cfg" << 'EOGRUB'
set default=0
set timeout=2

# Modern graphical high-definition display configuration
set gfxmode=1920x1080,1366x768,auto
set gfxpayload=keep
insmod all_video
insmod gfxterm
insmod gfxterm_background
insmod gfxmenu
insmod png
insmod jpeg
insmod tga
insmod bitmap
insmod bitmap_scale
insmod gettext
insmod font

loadfont ($root)/boot/grub/fonts/unicode.pf2
loadfont ($root)/boot/grub/themes/tinexus/inter_13.pf2
loadfont ($root)/boot/grub/themes/tinexus/inter_14.pf2
loadfont ($root)/boot/grub/themes/tinexus/inter_18.pf2
loadfont ($root)/boot/grub/themes/tinexus/inter_b18.pf2
loadfont ($root)/boot/grub/themes/tinexus/inter_b24.pf2

terminal_output gfxterm
set theme=($root)/boot/grub/themes/tinexus/theme.txt

# Fallback obsidian palette
set menu_color_normal=light-gray/black
set menu_color_highlight=white/black
set color_normal=light-gray/black
set color_highlight=white/black

menuentry "Tinexus OS Live (Wayland Desktop)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs quiet splash plymouth.enable=0 loglevel=0 rd.udev.log_level=0 udev.log_level=0 rd.systemd.show_status=false systemd.show_status=false systemd.log_level=err systemd.log_target=journal vt.global_cursor_default=0 logo.nologo fbcon=nodefer
    initrd  /boot/initramfs.img
}

menuentry "Tinexus OS Live (Safe Graphics / nomodeset)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs nomodeset quiet splash plymouth.enable=0 loglevel=0 rd.udev.log_level=0 udev.log_level=0 rd.systemd.show_status=false systemd.show_status=false systemd.log_level=err systemd.log_target=journal vt.global_cursor_default=0 logo.nologo fbcon=nodefer
    initrd  /boot/initramfs.img
}

menuentry "Tinexus OS Live (Debug Console & Shell Break)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs tinexus.debug=1 console=ttyS0,115200n8 console=tty0
    initrd  /boot/initramfs.img
}
EOGRUB

    export EMBEDDED_CFG="$WORK_DIR/grub_embedded.cfg"
    cat > "$EMBEDDED_CFG" << 'EOEMBEDDED'
search --no-floppy --set=root --label TINEXUS_LIVE
set prefix=($root)/boot/grub
configfile $prefix/grub.cfg
EOEMBEDDED
}

# Resolve a path strictly inside a rootfs directory (handles absolute and relative
# symlinks such as /usr/lib/shim/shimx64.efi.signed -> /etc/alternatives/...
# without ever escaping to the build host filesystem).
resolve_rootfs_file() {
    local rootfs="${1%/}"
    local cur="$2"
    local hops=0
    while [ "$hops" -lt 16 ]; do
        case "$cur" in
            /*) ;;
            *) cur="/$cur" ;;
        esac
        cur="$(realpath -ms -- "$cur")" || return 1
        local host_path="${rootfs}${cur}"
        if [ -L "$host_path" ]; then
            local target
            target="$(readlink -- "$host_path")" || return 1
            case "$target" in
                /*) cur="$target" ;;
                *)  cur="$(dirname -- "$cur")/$target" ;;
            esac
            hops=$((hops + 1))
            continue
        fi
        if [ -f "$host_path" ]; then
            printf '%s\n' "$host_path"
            return 0
        fi
        return 1
    done
    return 1
}

# ── GRUB EFI Generation ───────────────────────────────────────────────────────
build_grub_efi_x64() {
    info "Verifying & Building GRUB EFI image (BOOTX64.EFI)..."
    mkdir -p "$ISO_TREE/EFI/BOOT"

    # Stage Secure Boot signed shim & grub strictly resolving symlinks inside ROOTFS_DIR first
    # (fallback to host signed binaries only if rootfs does not carry them).
    local staged_signed=0
    local shim_src=""
    local grub_src=""
    local mm_src=""

    if shim_src="$(resolve_rootfs_file "$ROOTFS_DIR" "/usr/lib/shim/shimx64.efi.signed")"; then
        grub_src="$(resolve_rootfs_file "$ROOTFS_DIR" "/usr/lib/grub/x86_64-efi-signed/grubx64.efi.signed" || true)"
        mm_src="$(resolve_rootfs_file "$ROOTFS_DIR" "/usr/lib/shim/mmx64.efi.signed" || true)"
    fi
    if [ -z "$shim_src" ] || [ -z "$grub_src" ]; then
        if [ -f "/usr/lib/shim/shimx64.efi.signed" ] && [ -f "/usr/lib/grub/x86_64-efi-signed/grubx64.efi.signed" ]; then
            shim_src="/usr/lib/shim/shimx64.efi.signed"
            grub_src="/usr/lib/grub/x86_64-efi-signed/grubx64.efi.signed"
            [ -f "/usr/lib/shim/mmx64.efi.signed" ] && mm_src="/usr/lib/shim/mmx64.efi.signed" || mm_src=""
        fi
    fi

    if [ -n "$shim_src" ] && [ -n "$grub_src" ]; then
        info "Staging signed Secure Boot binaries ($shim_src -> BOOTX64.EFI, $grub_src -> grubx64.efi)..."
        cp -L "$shim_src" "$ISO_TREE/EFI/BOOT/BOOTX64.EFI"
        cp -L "$grub_src" "$ISO_TREE/EFI/BOOT/grubx64.efi"
        [ -n "$mm_src" ] && cp -L "$mm_src" "$ISO_TREE/EFI/BOOT/mmx64.efi" || true
        # Ubuntu's signed grubx64.efi embeds prefix /EFI/ubuntu (no custom -c config),
        # so stage the TINEXUS_LIVE search stub in both EFI/ubuntu and EFI/BOOT.
        mkdir -p "$ISO_TREE/EFI/ubuntu"
        cp -f "$EMBEDDED_CFG" "$ISO_TREE/EFI/ubuntu/grub.cfg"
        cp -f "$EMBEDDED_CFG" "$ISO_TREE/EFI/BOOT/grub.cfg"
        staged_signed=1
    fi

    if [ "$staged_signed" -eq 0 ]; then
        warn "Signed Secure Boot shim/grub not found inside rootfs or host; falling back to unsigned grub-mkimage."
        info "Generating standalone GRUB EFI binary via grub-mkimage..."
        # Explicit dual-tree module check for EFI
        local req_efi_mods=(gfxterm all_video gettext efi_gop font)
        for mod in "${req_efi_mods[@]}"; do
            [ -f "$GRUB_EFI_MODS/${mod}.mod" ] || fatal "Required GRUB EFI module missing: $GRUB_EFI_MODS/${mod}.mod"
        done

        local efi_modules=(
            part_gpt part_msdos fat exfat iso9660
            normal boot linux linux16 configfile
            search search_fs_uuid search_fs_file search_label
            gfxterm gfxterm_background gfxmenu png jpeg tga bitmap bitmap_scale
            all_video video_fb video efi_gop font gettext
            echo test true ls cat reboot halt
        )

        mkdir -p "$ISO_TREE/boot/grub/x86_64-efi"
        for mod in "${efi_modules[@]}"; do
            [ -f "$GRUB_EFI_MODS/${mod}.mod" ] && cp "$GRUB_EFI_MODS/${mod}.mod" "$ISO_TREE/boot/grub/x86_64-efi/" || true
        done

        grub-mkimage -O x86_64-efi \
            -d "$GRUB_EFI_MODS" \
            -p /boot/grub \
            -c "$EMBEDDED_CFG" \
            -o "$ISO_TREE/EFI/BOOT/BOOTX64.EFI" \
            "${efi_modules[@]}"
    fi

    if ! file -b "$ISO_TREE/EFI/BOOT/BOOTX64.EFI" | grep -qi "PE32\|EFI"; then
        fatal "BOOTX64.EFI is not a valid PE32+ EFI binary."
    fi
    success "BOOTX64.EFI generated with full graphical modules embedded."
}

# ── GRUB BIOS Generation ──────────────────────────────────────────────────────
build_grub_bios() {
    info "Verifying & Building GRUB BIOS image (eltorito.img)..."
    mkdir -p "$ISO_TREE/boot/grub/i386-pc"

    # Explicit dual-tree module check for BIOS
    local req_bios_mods=(gfxterm all_video gettext vbe vga font)
    for mod in "${req_bios_mods[@]}"; do
        [ -f "$GRUB_BIOS_MODS/${mod}.mod" ] || fatal "Required GRUB BIOS module missing: $GRUB_BIOS_MODS/${mod}.mod"
    done

    local bios_modules=(
        biosdisk iso9660 normal linux search search_label search_fs_uuid
        configfile echo test reboot halt gfxterm gfxterm_background gfxmenu
        png jpeg tga bitmap bitmap_scale all_video video video_fb vbe vga font gettext
    )

    grub-mkimage -O i386-pc \
        -d "$GRUB_BIOS_MODS" \
        -p /boot/grub \
        -c "$EMBEDDED_CFG" \
        -o "$WORK_DIR/core.img" \
        "${bios_modules[@]}"

    local cdboot="$GRUB_BIOS_MODS/cdboot.img"
    [ -f "$cdboot" ] || fatal "cdboot.img missing from $GRUB_BIOS_MODS"
    cat "$cdboot" "$WORK_DIR/core.img" > "$ISO_TREE/boot/grub/i386-pc/eltorito.img"
    
    export BIOS_BOOT_IMG="$GRUB_BIOS_MODS/boot_hybrid.img"
    [ -f "$BIOS_BOOT_IMG" ] || fatal "boot_hybrid.img missing from $GRUB_BIOS_MODS"
    
    for mod in "${bios_modules[@]}"; do
        [ -f "$GRUB_BIOS_MODS/${mod}.mod" ] && cp "$GRUB_BIOS_MODS/${mod}.mod" "$ISO_TREE/boot/grub/i386-pc/" || true
    done
    success "BIOS eltorito.img and hybrid MBR staged with full graphical modules."
}

# ── EFI System Partition ──────────────────────────────────────────────────────
build_esp() {
    info "Building EFI System Partition (esp.img)..."
    export ESP_IMG="$WORK_DIR/esp.img"
    mkdir -p "$WORK_DIR"
    # Keep ESP image <= 31 MiB (16 MiB = 32768 x 512-byte sectors) so El Torito's
    # 16-bit sector-count field never wraps to 0 (32 MiB = 65536 wraps to 0 and
    # breaks UEFI DVD boot on VirtualBox OVMF — KI-054).
    dd if=/dev/zero of="$ESP_IMG" bs=1M count=16 status=none
    mkfs.vfat -n "TINEXUS_EFI" "$ESP_IMG" >/dev/null
    mmd -i "$ESP_IMG" ::/EFI
    mmd -i "$ESP_IMG" ::/EFI/BOOT
    mcopy -i "$ESP_IMG" "$ISO_TREE/EFI/BOOT/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
    [ -f "$ISO_TREE/EFI/BOOT/grubx64.efi" ] && mcopy -i "$ESP_IMG" "$ISO_TREE/EFI/BOOT/grubx64.efi" ::/EFI/BOOT/grubx64.efi || true
    [ -f "$ISO_TREE/EFI/BOOT/mmx64.efi" ] && mcopy -i "$ESP_IMG" "$ISO_TREE/EFI/BOOT/mmx64.efi" ::/EFI/BOOT/mmx64.efi || true
    if [ -f "$ISO_TREE/EFI/BOOT/grub.cfg" ]; then
        mcopy -i "$ESP_IMG" "$ISO_TREE/EFI/BOOT/grub.cfg" ::/EFI/BOOT/grub.cfg
    fi
    if [ -f "$ISO_TREE/EFI/ubuntu/grub.cfg" ]; then
        mmd -i "$ESP_IMG" ::/EFI/ubuntu
        mcopy -i "$ESP_IMG" "$ISO_TREE/EFI/ubuntu/grub.cfg" ::/EFI/ubuntu/grub.cfg
    fi
    success "EFI System Partition created."
}

# ── ISO Assembly ──────────────────────────────────────────────────────────────
assemble_iso() {
    info "Assembling Hybrid ISO with xorriso..."
    mkdir -p "$BUILD_DIR"
    
    xorriso -as mkisofs \
        -r \
        -V "TINEXUS_LIVE" \
        -J \
        -joliet-long \
        -b boot/grub/i386-pc/eltorito.img \
        -no-emul-boot \
        -boot-load-size 4 \
        -boot-info-table \
        -isohybrid-mbr "$BIOS_BOOT_IMG" \
        -eltorito-alt-boot \
        -append_partition 2 28732ac11ff8d211ba4b00a0c93ec93b "$ESP_IMG" \
        -appended_part_as_gpt \
        -c /boot.catalog \
        -e '--interval:appended_partition_2:all::' \
        -no-emul-boot \
        -o "$OUTPUT_ISO" \
        "$ISO_TREE"

    success "ISO Assembled: $OUTPUT_ISO"
}

# ── Validation Framework ──────────────────────────────────────────────────────
validate_iso() {
    info "Running Strict ISO Validation..."

    [ -f "$OUTPUT_ISO" ] || fatal "ISO file missing."
    file -b "$OUTPUT_ISO" | grep -qi "ISO 9660\|CD-ROM" || fatal "Not a valid ISO 9660 file."
    
    local eltorito_report
    eltorito_report=$(xorriso -indev "$OUTPUT_ISO" -report_el_torito plain 2>&1)
    
    echo "$eltorito_report" | grep -q "80x86\|0x00" || fatal "BIOS boot entry missing from El Torito catalog."
    echo "$eltorito_report" | grep -q "UEFI" || fatal "UEFI boot entry missing from El Torito catalog."
    # Fail if El Torito UEFI load size wrapped to 0 (KI-054)
    if echo "$eltorito_report" | grep -qE 'EFI image start and size:.*,[[:space:]]*0[[:space:]]*\*[[:space:]]*512'; then
        fatal "El Torito UEFI image size is 0 * 512 (overflows 16-bit sector count; breaks UEFI DVD boot — KI-054)!"
    fi
    local uefi_ldsiz
    uefi_ldsiz="$(echo "$eltorito_report" | awk '/El Torito boot img.*UEFI/ {print $12; exit}')"
    if [ -z "$uefi_ldsiz" ] || [ "$uefi_ldsiz" -le 0 ] 2>/dev/null; then
        fatal "El Torito UEFI boot image load size is invalid ('${uefi_ldsiz:-empty}')!"
    fi
    info "Verified El Torito UEFI load size: $uefi_ldsiz x 512-byte sectors."

    [ -s "$ISO_TREE/boot/grub/i386-pc/eltorito.img" ] || fatal "eltorito.img is empty."
    [ -f "$ISO_TREE/EFI/BOOT/BOOTX64.EFI" ] || fatal "BOOTX64.EFI missing."
    if [ -f "$ISO_TREE/EFI/BOOT/grubx64.efi" ]; then
        [ -s "$ISO_TREE/EFI/ubuntu/grub.cfg" ] || fatal "Signed grubx64.efi staged but EFI/ubuntu/grub.cfg is missing (would drop to grub> prompt)!"
        [ -s "$ISO_TREE/EFI/BOOT/grub.cfg" ] || fatal "Signed grubx64.efi staged but EFI/BOOT/grub.cfg is missing!"
        if [ -f "${ESP_IMG:-}" ]; then
            mtype -i "$ESP_IMG" ::/EFI/ubuntu/grub.cfg 2>/dev/null | grep -q "TINEXUS_LIVE" \
                || fatal "esp.img is missing ::/EFI/ubuntu/grub.cfg pointing to TINEXUS_LIVE!"
            mtype -i "$ESP_IMG" ::/EFI/BOOT/grub.cfg 2>/dev/null | grep -q "TINEXUS_LIVE" \
                || fatal "esp.img is missing ::/EFI/BOOT/grub.cfg pointing to TINEXUS_LIVE!"
        fi
    fi
    [ -f "$ISO_TREE/live/rootfs.squashfs" ] || fatal "rootfs.squashfs missing."
    [ -f "$ISO_TREE/boot/initramfs.img" ] || fatal "initramfs missing."
    [ -f "$ISO_TREE/boot/vmlinuz" ] || fatal "vmlinuz missing."
    [ -f "$ISO_TREE/boot/grub/grub.cfg" ] || fatal "grub.cfg missing."
    [ -f "$ROOTFS_DIR/usr/share/tinexus/settings-ui/qml/MainWindow.qml" ] || fatal "MainWindow.qml missing from rootfs."
    [ -e "$ROOTFS_DIR/usr/lib/x86_64-linux-gnu/libtinexus_common.so.0" ] || [ -e "$ROOTFS_DIR/usr/lib/libtinexus_common.so.0" ] || fatal "CRITICAL ERROR: libtinexus_common.so.0 missing from rootfs in validate_iso!"

    # Validate ISO vmlinuz version synchronization with rootfs modules
    local actual_iso_kver
    actual_iso_kver="$(file -b "$ISO_TREE/boot/vmlinuz" | sed -n 's/.*version \([^ ]*\).*/\1/p')"
    [ -n "$actual_iso_kver" ] || fatal "Could not extract kernel version from $ISO_TREE/boot/vmlinuz"
    [ "$actual_iso_kver" = "$KVER" ] || fatal "CRITICAL ERROR: Staged ISO vmlinuz version ($actual_iso_kver) does not match build KVER ($KVER)!"
    [ -d "$ROOTFS_DIR/lib/modules/$actual_iso_kver" ] || fatal "CRITICAL ERROR: rootfs/lib/modules/$actual_iso_kver does NOT exist for kernel $actual_iso_kver!"
    info "Verified ISO vmlinuz version ($actual_iso_kver) matches rootfs modules."

    # Verify ISO volume label
    local vol_id
    vol_id="$(blkid -s LABEL -o value "$OUTPUT_ISO" 2>/dev/null || true)"
    if [ -z "$vol_id" ]; then
        vol_id=$(xorriso -indev "$OUTPUT_ISO" -pvd_info 2>&1 | grep -i "Volume Id" | head -n 1 | awk -F"'" '{print $2}' || true)
    fi
    info "Detected ISO Volume Label: '$vol_id'"
    [ "$vol_id" = "TINEXUS_LIVE" ] || warn "Volume label is '$vol_id' (expected TINEXUS_LIVE)"

    # Verify kernel module vermagic inside the generated initramfs
    info "Verifying initramfs kernel module vermagic against kernel ($KVER)..."
    local test_vmag_dir="$WORK_DIR/vmag_check"
    mkdir -p "$test_vmag_dir"
    (cd "$test_vmag_dir" && gzip -dc "$ISO_TREE/boot/initramfs.img" | cpio -idmv "lib/modules/*" >/dev/null 2>&1) || true
    local sample_mod
    sample_mod="$(find "$test_vmag_dir" -name "isofs.ko*" | head -n 1)"
    if [ -n "$sample_mod" ]; then
        local ivmag
        ivmag="$(modinfo -F vermagic "$sample_mod" 2>/dev/null | awk '{print $1}')"
        info "Initramfs isofs module vermagic: $ivmag"
        [ "$ivmag" = "$KVER" ] || fatal "CRITICAL ERROR: Initramfs module vermagic ($ivmag) does not match kernel ($KVER)!"
    else
        warn "isofs.ko not found in initramfs for verification."
    fi
    # Verify universal GPU firmware coverage inside the generated initramfs
    info "Verifying universal GPU firmware inside initramfs..."
    local test_fw_dir="$WORK_DIR/fw_check"
    mkdir -p "$test_fw_dir"
    (cd "$test_fw_dir" && gzip -dc "$ISO_TREE/boot/initramfs.img" | cpio -idmv "lib/firmware/*" >/dev/null 2>&1) || true
    for fw_dir in i915 xe amdgpu radeon; do
        if [ -d "$ROOTFS_DIR/lib/firmware/$fw_dir" ]; then
            local src_cnt dst_cnt
            src_cnt="$(find "$ROOTFS_DIR/lib/firmware/$fw_dir" -type f 2>/dev/null | wc -l)"
            dst_cnt="$(find "$test_fw_dir/lib/firmware/$fw_dir" -type f 2>/dev/null | wc -l)"
            if [ "$src_cnt" -gt 0 ] && [ "$dst_cnt" -eq 0 ]; then
                fatal "CRITICAL ERROR: Initramfs missing universal GPU firmware for $fw_dir (rootfs has $src_cnt files)!"
            fi
        fi
    done
    for req_fw in lib/firmware/i915/adlp_guc_70.bin lib/firmware/i915/adlp_dmc.bin; do
        [ -f "$test_fw_dir/$req_fw" ] && [ -s "$test_fw_dir/$req_fw" ] \
            || fatal "CRITICAL ERROR: Required raw firmware '$req_fw' is missing or empty inside initramfs!"
        [ ! -e "$test_fw_dir/${req_fw}.zst" ] \
            || fatal "CRITICAL ERROR: Compressed '${req_fw}.zst' found inside initramfs; expected raw .bin only!"
    done
    local leftover_zst
    leftover_zst="$(find "$test_fw_dir/lib/firmware" -type f -name "*.zst" 2>/dev/null | wc -l)"
    if [ "$leftover_zst" -gt 0 ]; then
        warn "Found $leftover_zst compressed .zst firmware blobs inside initramfs (early kernel request_firmware expects raw blobs)."
    fi
    success "Verified universal GPU firmware staged in initramfs (incl. raw i915/adlp_guc_70.bin & i915/adlp_dmc.bin): i915=$(find "$test_fw_dir/lib/firmware/i915" -type f 2>/dev/null | wc -l), xe=$(find "$test_fw_dir/lib/firmware/xe" -type f 2>/dev/null | wc -l), amdgpu=$(find "$test_fw_dir/lib/firmware/amdgpu" -type f 2>/dev/null | wc -l), radeon=$(find "$test_fw_dir/lib/firmware/radeon" -type f 2>/dev/null | wc -l)."

    # Verify PackageKit is installed at >= 1.3.4-3ubuntu1 (CVE-2026-41651 fix) so App Installer can install .deb files
    info "Verifying PackageKit installation and version in rootfs..."
    local pk_status pk_ver
    pk_status="$(chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg-query -W -f='${Status}\t${Version}\n' packagekit 2>/dev/null || true)"
    printf '%s\n' "$pk_status" | grep -qE '^install ok installed[[:space:]]+' || \
        fatal "CRITICAL ERROR: packagekit is not installed in rootfs (required for .deb installs in App Installer)!"
    pk_ver="$(printf '%s\n' "$pk_status" | awk -F'\t' '{print $2; exit}')"
    chroot "$ROOTFS_DIR" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        dpkg --compare-versions "$pk_ver" ge "1.3.4-3ubuntu1" || \
        fatal "CRITICAL ERROR: Installed packagekit ($pk_ver) is older than 1.3.4-3ubuntu1 (CVE-2026-41651 fix)!"
    [ -x "$ROOTFS_DIR/usr/libexec/packagekitd" ] || \
        fatal "CRITICAL ERROR: /usr/libexec/packagekitd is missing or not executable in rootfs!"
    success "Verified packagekit $pk_ver installed in rootfs (>= 1.3.4-3ubuntu1)."

    # Verify audio driver modprobe priority configuration
    info "Verifying audio driver modprobe.d priority configuration in rootfs..."
    [ -f "$ROOTFS_DIR/etc/modprobe.d/sof-priority.conf" ] || fatal "CRITICAL ERROR: $ROOTFS_DIR/etc/modprobe.d/sof-priority.conf is missing!"
    grep -q "dsp_driver=0" "$ROOTFS_DIR/etc/modprobe.d/sof-priority.conf" || fatal "CRITICAL ERROR: dsp_driver=0 missing in rootfs sof-priority.conf!"
    success "Verified /etc/modprobe.d/sof-priority.conf is correctly staged with dsp_driver=0 (universal auto-detect)."

    (cd "$BUILD_DIR" && sha256sum "$(basename "$OUTPUT_ISO")" > "$(basename "$OUTPUT_ISO").sha256")
    
    success "All checks passed! The ISO is a true BIOS+UEFI Hybrid with matching kernel/module vermagic."
    info "SHA256: $(cat "$BUILD_DIR/$(basename "$OUTPUT_ISO").sha256")"
}

# ── QEMU Smoke Test ───────────────────────────────────────────────────────────
run_smoke_test() {
    info "Launching QEMU BIOS Smoke Test..."
    qemu-system-x86_64 -m 2G -cdrom "$OUTPUT_ISO" -boot d -vga virtio &
    local qemu_pid=$!
    info "QEMU running with PID $qemu_pid. Close window to exit."
    wait $qemu_pid || true
}

verify_rootfs_ldd() {
    local target_rootfs="${1:-$ROOTFS_DIR}"
    info "Verifying shared library resolution (ldd) for EVERY binary and lib inside $target_rootfs..."
    local checked=0
    local candidates=()
    while IFS= read -r -d '' f; do
        candidates+=("$f")
    done < <(find "$target_rootfs/usr/bin" -maxdepth 1 \( -type f -o -type l \) -name "tinexus-*" -print0 2>/dev/null; \
             find "$target_rootfs/usr/lib" "$target_rootfs/usr/lib/x86_64-linux-gnu" -maxdepth 1 \( -type f -o -type l \) -name "libtinexus*.so*" -print0 2>/dev/null)

    [ ${#candidates[@]} -gt 0 ] || fatal "CRITICAL ERROR: No tinexus-* binaries or libtinexus* libraries found in $target_rootfs!"

    for host_path in "${candidates[@]}"; do
        [ -L "$host_path" ] && continue
        [ -f "$host_path" ] || continue
        local magic
        magic="$(od -An -tx1 -N4 "$host_path" 2>/dev/null | tr -d ' \n')"
        [ "$magic" = "7f454c46" ] || continue

        local chroot_path="${host_path#$target_rootfs}"
        local ldd_out
        if ! ldd_out=$(chroot "$target_rootfs" env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin ldd "$chroot_path" 2>&1); then
            fatal "CRITICAL ERROR: ldd failed on $chroot_path:\n$ldd_out"
        fi
        if echo "$ldd_out" | grep -q "not found"; then
            fatal "CRITICAL ERROR: Unresolved shared library in $chroot_path:\n$ldd_out"
        fi
        checked=$((checked + 1))
        info "ldd OK: $chroot_path"
    done
    [ "$checked" -gt 0 ] || fatal "CRITICAL ERROR: Zero ELF binaries/libs verified in $target_rootfs!"
    success "Verified ldd cleanly on all $checked ELF binaries and shared libraries inside $target_rootfs!"
}

# ── Main ──────────────────────────────────────────────────────────────────────
echo -e "\n\e[1;36m======================================================================\e[0m"
echo -e "\e[1;36m  Tinexus OS — Production Hybrid ISO Builder\e[0m"
echo -e "\e[1;36m======================================================================\e[0m\n"

verify_env
build_release_binaries
build_rootfs
build_initramfs
generate_grub_config
build_grub_efi_x64
build_grub_bios
build_esp
assemble_iso
validate_iso

if [ $SMOKE_TEST -eq 1 ]; then
    run_smoke_test
fi
