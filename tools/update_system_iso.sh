#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus Platform — Fast Incremental ISO Updater
# Injects compiled binaries & updated QML assets into live squashfs without full recompile
# ==============================================================================
set -euo pipefail

hwclock -s 2>/dev/null || true

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$PROJECT_DIR" log -1 --format=%ct 2>/dev/null || date -u +%s)}"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
ORIG_ISO="${ORIG_ISO:-$BUILD_DIR/Tinexus-x86_64.iso}"
OUT_ISO="${OUT_ISO:-$BUILD_DIR/Tinexus-x86_64.iso}"
NEW_ISO="${NEW_ISO:-$BUILD_DIR/Tinexus-x86_64-updated.iso}"
INITRAMFS_IMG="${INITRAMFS_IMG:-$BUILD_DIR/kernel/initramfs.img}"

if [ ! -f "$ORIG_ISO" ]; then
    echo "[ERROR] Base ISO not found at '$ORIG_ISO'." >&2
    echo "        When building from a fresh clone, set ORIG_ISO=/path/to/base/Tinexus-x86_64.iso." >&2
    exit 1
fi
mkdir -p "$BUILD_DIR"

echo "[INFO] Ensuring mounts (PROJECT_DIR=$PROJECT_DIR, ORIG_ISO=$ORIG_ISO)..."
ORIG_ISO="$ORIG_ISO" bash "$SCRIPT_DIR/ensure_mounts.sh"

VAR_TMP_AVAIL_MB=$(df -Pm /var/tmp 2>/dev/null | awk 'NR==2 {print $4}' || echo 0)
if [ "${VAR_TMP_AVAIL_MB:-0}" -ge 5120 ]; then
    NEW_SQUASHFS="/var/tmp/rootfs.squashfs"
elif mountpoint -q /mnt/workdisk; then
    NEW_SQUASHFS="/mnt/workdisk/rootfs.squashfs"
else
    NEW_SQUASHFS="/dev/shm/rootfs.squashfs"
fi

echo "[INFO] Resolving Release/RelWithDebInfo build directory (no Debug binaries allowed)..."
RELEASE_OUT_DIR=""
for cand_build in "$BUILD_DIR/release" "$BUILD_DIR/relwithdebinfo" "$BUILD_DIR/release_iso"; do
    if [ -f "$cand_build/CMakeCache.txt" ] && grep -Eq '^CMAKE_BUILD_TYPE:(STRING|UNINITIALIZED)=(Release|RelWithDebInfo)$' "$cand_build/CMakeCache.txt"; then
        if ls "$cand_build/lib"/libtinexus_common.so* >/dev/null 2>&1; then
            RELEASE_OUT_DIR="$cand_build"
            break
        fi
    fi
done
if [ -z "$RELEASE_OUT_DIR" ]; then
    echo "[FATAL] No Release or RelWithDebInfo build directory found under $BUILD_DIR/{release,relwithdebinfo,release_iso}." >&2
    echo "        Configure and build first: cmake --preset release -DTINEXUS_BUILD_QT_APPS=ON && cmake --build build/release -j\$(nproc)" >&2
    exit 1
fi
RESOLVED_BUILD_TYPE="$(sed -n 's/^CMAKE_BUILD_TYPE:[^=]*=//p' "$RELEASE_OUT_DIR/CMakeCache.txt" | head -n 1)"
echo "[INFO] Using binaries/libs from $RELEASE_OUT_DIR (CMAKE_BUILD_TYPE=$RESOLVED_BUILD_TYPE)"

echo "[INFO] Installing updated binaries into rootfs..."
CORE_BINARIES=(
    "tinexus-settings"
    "tinexus-settings-ui"
    "tinexus-user-admin"
    "tinexus-session"
    "tinexus-notifications"
    "tinexus-clipd"
    "tinexus-searchd"
    "tinexus-screenshot"
    "tinexus-screencast-chooser"
    "tinexus-shell"
    "tinexus-polkit-agent"
    "tinexus-comp"
    "tinexus-dock"
    "tinexus-launcher"
    "tinexus-wallpaper"
    "tinexus-hardware-probe"
    "tinexus-lock"
    "tinexus-terminal"
    "tinexus-serviced"
    "tinexus-ipcd"
    "tinexus-files"
    "tinexus-desktop"
    "tinexus-monitor"
    "tinexus-about"
    "tinexus-splash"
    "tinexus-edit"
    "tinexus-photos"
    "tinexus-calc"
)

for stale_b in tinexus-store tinexus-app-installer tinexus-clipboard tinexus-drm-info tinexus-iso tinexus-pkg tinexus-displayd tinexus-login tinexus-liveusb tinexus-release tinexus-indexerd tinexus-switch-login; do
    rm -f "/mnt/rootfs/usr/bin/$stale_b" 2>/dev/null || true
done
rm -f /mnt/rootfs/usr/share/applications/tinexus-store.desktop /mnt/rootfs/usr/share/applications/tinexus-app-installer.desktop 2>/dev/null || true

for b in "${CORE_BINARIES[@]}"; do
    SRC_BIN="$RELEASE_OUT_DIR/bin/$b"
    if [ ! -f "$SRC_BIN" ]; then
        echo "[FATAL] Required Release binary missing: $SRC_BIN" >&2
        exit 1
    fi
    echo "[INFO] Syncing $b -> /mnt/rootfs/usr/bin/$b"
    rm -f "/mnt/rootfs/usr/bin/$b"
    cp -f "$SRC_BIN" "/mnt/rootfs/usr/bin/$b"
    chmod 755 "/mnt/rootfs/usr/bin/$b"
    chroot /mnt/rootfs /usr/bin/strip "/usr/bin/$b" 2>/dev/null || true
done

LIB_SRC_DIR="$RELEASE_OUT_DIR/lib"
if ! ls "$LIB_SRC_DIR"/libtinexus_common.so* >/dev/null 2>&1; then
    echo "[FATAL] libtinexus_common.so* missing in $LIB_SRC_DIR" >&2
    exit 1
fi
echo "[INFO] Syncing libtinexus_common.so* from $LIB_SRC_DIR -> /mnt/rootfs/usr/lib/"
cp -av "$LIB_SRC_DIR"/libtinexus_common.so* /mnt/rootfs/usr/lib/x86_64-linux-gnu/ 2>/dev/null || true
cp -av "$LIB_SRC_DIR"/libtinexus_common.so* /mnt/rootfs/usr/lib/ 2>/dev/null || true
chroot /mnt/rootfs /sbin/ldconfig 2>/dev/null || true
if [ -e /mnt/rootfs/usr/lib/x86_64-linux-gnu/libxcb-xfixes.so.0.0.0 ]; then
    ln -sf libxcb-xfixes.so.0.0.0 /mnt/rootfs/usr/lib/x86_64-linux-gnu/libxcb-xfixes.so.0
fi

echo "[INFO] Syncing updated QML files into rootfs..."
QML_MODULES=("shell" "settings-ui" "about" "dock" "launcher" "lock" "polkit-agent" "screencast-chooser" "wallpaper" "files" "monitor" "terminal" "editor" "photos" "calc" "common")
for m in "${QML_MODULES[@]}"; do
    if [ -d "$PROJECT_DIR/src/$m/qml" ]; then
        mkdir -p "/mnt/rootfs/usr/share/tinexus/$m/qml"
        rm -f "/mnt/rootfs/usr/share/tinexus/$m/qml/"{LiquidGlass,MacTrafficLights,MacSwitch,MacSlider,MacButton,MacCard,MacComboBox,MacSettingRow,MacSquircleIcon,AuraNotch}.qml 2>/dev/null || true
        if [ "$m" = "settings-ui" ]; then
            rm -f "/mnt/rootfs/usr/share/tinexus/$m/qml/TinexusSlider.qml" 2>/dev/null || true
            rm -f "/mnt/rootfs/usr/share/tinexus-$m/qml/TinexusSlider.qml" 2>/dev/null || true
        fi
        cp -rf "$PROJECT_DIR/src/$m/qml/"* "/mnt/rootfs/usr/share/tinexus/$m/qml/"
        # Sync legacy compatibility path for non-settings modules (settings-ui resolves ../../common/qml strictly from /usr/share/tinexus/settings-ui/qml)
        if [ "$m" != "settings-ui" ]; then
            mkdir -p "/mnt/rootfs/usr/share/tinexus-$m/qml" 2>/dev/null || true
            rm -f "/mnt/rootfs/usr/share/tinexus-$m/qml/"{LiquidGlass,MacTrafficLights,MacSwitch,MacSlider,MacButton,MacCard,MacComboBox,MacSettingRow,MacSquircleIcon,AuraNotch}.qml 2>/dev/null || true
            cp -rf "$PROJECT_DIR/src/$m/qml/"* "/mnt/rootfs/usr/share/tinexus-$m/qml/" 2>/dev/null || true
        fi
    fi
done

if [ -d "$PROJECT_DIR"/assets/wallpaper ]; then
    echo "[INFO] Pruning legacy static wallpapers and syncing dynamic pairs -> /mnt/rootfs/usr/share/tinexus/wallpapers/..."
    mkdir -p /mnt/rootfs/usr/share/tinexus/wallpapers /mnt/rootfs/usr/share/backgrounds
    rm -f /mnt/rootfs/usr/share/tinexus/wallpapers/{emerald-matrix.png,sunset-gradient.png,tinexus-default.jpg,tinexus-os-primary.jpg,LICENSE.txt} \
          /mnt/rootfs/usr/share/backgrounds/{emerald-matrix.png,sunset-gradient.png,tinexus-default.jpg,tinexus-os-primary.jpg,LICENSE.txt} 2>/dev/null || true
    cp -Lf "$PROJECT_DIR"/assets/wallpaper/*.png "$PROJECT_DIR"/assets/wallpaper/*.jpg "$PROJECT_DIR"/assets/wallpaper/*.jpeg "$PROJECT_DIR"/assets/wallpaper/*.webp /mnt/rootfs/usr/share/tinexus/wallpapers/ 2>/dev/null || true
    chmod 0644 /mnt/rootfs/usr/share/tinexus/wallpapers/* 2>/dev/null || true
    for wf in /mnt/rootfs/usr/share/tinexus/wallpapers/*; do
        [ -f "$wf" ] || continue
        bn="$(basename "$wf")"
        rm -f "/mnt/rootfs/usr/share/backgrounds/$bn"
        ln -sf "/usr/share/tinexus/wallpapers/$bn" "/mnt/rootfs/usr/share/backgrounds/$bn"
    done
    if [ -f /mnt/rootfs/usr/share/tinexus/wallpapers/tinexus-glass-dark.png ]; then
        ln -sf /usr/share/tinexus/wallpapers/tinexus-glass-dark.png /mnt/rootfs/usr/share/backgrounds/default.png
    fi
fi

# Seed /etc/tinexus/settings.toml & live user config with paired Dynamic "Tinexus Glass" default
mkdir -p /mnt/rootfs/etc/tinexus /mnt/rootfs/etc/skel/.config/tinexus /mnt/rootfs/home/tinexus/.config/tinexus
cat > /mnt/rootfs/etc/tinexus/settings.toml << 'EOF_WALLCFG'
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
cp -f /mnt/rootfs/etc/tinexus/settings.toml /mnt/rootfs/etc/skel/.config/tinexus/settings.toml
if [ ! -f /mnt/rootfs/home/tinexus/.config/tinexus/settings.toml ] || grep -qE 'emerald-matrix\.png|sunset-gradient\.png|tinexus-default\.jpg|tinexus-os-primary\.jpg|tinexus-lake-' /mnt/rootfs/home/tinexus/.config/tinexus/settings.toml 2>/dev/null; then
    cp -f /mnt/rootfs/etc/tinexus/settings.toml /mnt/rootfs/home/tinexus/.config/tinexus/settings.toml
    chroot /mnt/rootfs chown -R 1000:1000 /home/tinexus/.config 2>/dev/null || true
fi

# Seed /etc/tinexus/release for Settings -> Software Update & OS identification
REL_VERSION="$(tr -d '[:space:]' < "$PROJECT_DIR"/VERSION 2>/dev/null || echo 0.1.0)"
mkdir -p /mnt/rootfs/etc/tinexus
cat > /mnt/rootfs/etc/tinexus/release << EOF_REL
NAME="Tinexus OS"
VERSION="${REL_VERSION}"
CODENAME="Aura"
CHANNEL="stable"
EOF_REL
chmod 0644 /mnt/rootfs/etc/tinexus/release

# Keep NOPASSWD sudo strictly under /etc/sudoers.d/tinexus-live (removed on install) and lock root password
rm -f /mnt/rootfs/etc/sudoers.d/tinexus 2>/dev/null || true
if [ -d /mnt/rootfs/etc/sudoers.d ]; then
    echo "tinexus ALL=(ALL) NOPASSWD:ALL" > /mnt/rootfs/etc/sudoers.d/tinexus-live
    chmod 0440 /mnt/rootfs/etc/sudoers.d/tinexus-live
fi
chroot /mnt/rootfs /usr/bin/passwd -l root >/dev/null 2>&1 || true

# Seed clean boot hardware defaults (Volume 75% unmuted, Brightness 45%) and purge any stale per-user hardware.toml baked into live rootfs
cat > /mnt/rootfs/etc/tinexus/hardware.toml << 'EOF_HWCFG'
[audio]
volume = 75
muted = false

[display]
brightness = 45
EOF_HWCFG
chmod 0644 /mnt/rootfs/etc/tinexus/hardware.toml
rm -f /mnt/rootfs/home/tinexus/.config/tinexus/hardware.toml /mnt/rootfs/etc/skel/.config/tinexus/hardware.toml /mnt/rootfs/root/.config/tinexus/hardware.toml 2>/dev/null || true

# Sync system sound chimes (volume + USB device plug/unplug)
if [ -d "$PROJECT_DIR"/assets/sounds ]; then
    mkdir -p /mnt/rootfs/usr/share/sounds/tinexus
    cp -f "$PROJECT_DIR"/assets/sounds/*.wav /mnt/rootfs/usr/share/sounds/tinexus/ 2>/dev/null || true
    chmod 0644 /mnt/rootfs/usr/share/sounds/tinexus/*.wav 2>/dev/null || true
fi

# Sync canonical Tinexus logo into /usr/share/tinexus before root cleanup
if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" ]; then
    mkdir -p /mnt/rootfs/usr/share/tinexus /mnt/rootfs/usr/share/pixmaps /mnt/rootfs/usr/share/icons/hicolor/32x32/apps
    cp -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" /mnt/rootfs/usr/share/tinexus/tinexus-logo.png
    cp -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" /mnt/rootfs/usr/share/pixmaps/tinexus-logo.png
    if [ -f "$PROJECT_DIR/assets/logo/tinexus-logo-32.png" ]; then
        cp -f "$PROJECT_DIR/assets/logo/tinexus-logo-32.png" /mnt/rootfs/usr/share/icons/hicolor/32x32/apps/tinexus-logo.png
        chmod 0644 /mnt/rootfs/usr/share/icons/hicolor/32x32/apps/tinexus-logo.png
    fi
    chmod 0644 /mnt/rootfs/usr/share/tinexus/tinexus-logo.png /mnt/rootfs/usr/share/pixmaps/tinexus-logo.png
fi

# Remove broken legacy settings-ui QML paths so ../../common/qml always resolves to /usr/share/tinexus/common/qml
rm -rf /mnt/rootfs/usr/share/tinexus-settings /mnt/rootfs/usr/share/tinexus-settings-ui 2>/dev/null || true

# Sanitize /etc/profile and /etc/environment to remove stale TINEXUS_SETTINGS_QML and ensure /usr/share/tinexus is in QML import paths
cat > /mnt/rootfs/etc/profile << 'EOF_PROFILE'
export PS1='\e[01;32m\u@\h\e[00m:\e[01;34m\w\e[00m\$ '
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export QT_QPA_PLATFORM="wayland;xcb"
export QT_QPA_PLATFORMTHEME=qt5ct
EOF_PROFILE
chmod 0644 /mnt/rootfs/etc/profile
sed -i '/^TINEXUS_SETTINGS_QML=/d' /mnt/rootfs/etc/environment 2>/dev/null || true

# Seed /etc/skel, /root, and /home/tinexus with qt5ct + VLC defaults
mkdir -p /mnt/rootfs/etc/skel/.config/qt5ct/colors /mnt/rootfs/etc/skel/.config/vlc
cat > /mnt/rootfs/etc/skel/.config/qt5ct/colors/TinexusDark.conf << 'EOF_QT5DARK'
[ColorScheme]
active_colors=#fff0f4fc, #ff242832, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #fff0f4fc, #ffffffff, #fff0f4fc, #ff181b22, #ff1e222b, #ff0b0d11, #ff38bdf8, #ff0b111a, #ff56ccf2, #ff9b87f5, #ff222630, #ffffffff, #ff262b36, #fff0f4fc, #80f0f4fc
disabled_colors=#ff7a8499, #ff20242d, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #ff7a8499, #ffffffff, #ff7a8499, #ff161920, #ff1e222b, #ff0b0d11, #ff29526b, #ff7a8499, #ff56ccf2, #ff9b87f5, #ff20242d, #ffffffff, #ff262b36, #ff7a8499, #807a8499
inactive_colors=#ffe2e8f0, #ff242832, #ff3e4556, #ff2c313d, #ff12141a, #ff1b1e26, #ffe2e8f0, #ffffffff, #ffe2e8f0, #ff181b22, #ff1e222b, #ff0b0d11, #ff296e94, #ffe2e8f0, #ff56ccf2, #ff9b87f5, #ff222630, #ffffffff, #ff262b36, #ffe2e8f0, #80e2e8f0
EOF_QT5DARK
cat > /mnt/rootfs/etc/skel/.config/qt5ct/colors/TinexusLight.conf << 'EOF_QT5LIGHT'
[ColorScheme]
active_colors=#ff111827, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff111827, #ffffffff, #ff111827, #ffffffff, #fff5f7fa, #ffb6becb, #ff0284c7, #ffffffff, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff111827, #ffffffff, #ff111827, #80111827
disabled_colors=#ff9ca3af, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff9ca3af, #ffffffff, #ff9ca3af, #fff5f7fa, #fff5f7fa, #ffb6becb, #ff93c5fd, #ffffffff, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff9ca3af, #ffffffff, #ff9ca3af, #809ca3af
inactive_colors=#ff1f2937, #ffeef1f6, #ffffffff, #ffdde2eb, #ff9ca3af, #ffc4cbd6, #ff1f2937, #ffffffff, #ff1f2937, #ffffffff, #fff5f7fa, #ffb6becb, #ff38bdf8, #ff0b111a, #ff0284c7, #ff6d28d9, #fff0f3f8, #ff1f2937, #ffffffff, #ff1f2937, #801f2937
EOF_QT5LIGHT
cat > /mnt/rootfs/etc/skel/.config/qt5ct/qt5ct.conf << 'EOF_QT5CONF'
[Appearance]
color_scheme_path=/etc/skel/.config/qt5ct/colors/TinexusDark.conf
custom_palette=true
icon_theme=Papirus-Dark
standard_dialogs=default
style=Fusion
EOF_QT5CONF
cat > /mnt/rootfs/etc/skel/.config/vlc/vlcrc << 'EOF_VLCRC'
[qt]
qt-system-tray=0
qt-privacy-ask=0
EOF_VLCRC
chmod 0644 /mnt/rootfs/etc/skel/.config/qt5ct/qt5ct.conf /mnt/rootfs/etc/skel/.config/qt5ct/colors/*.conf /mnt/rootfs/etc/skel/.config/vlc/vlcrc
for uhome in /mnt/rootfs/root /mnt/rootfs/home/tinexus; do
    if [ -d "$uhome" ]; then
        mkdir -p "$uhome/.config/qt5ct/colors" "$uhome/.config/vlc"
        cp -f /mnt/rootfs/etc/skel/.config/qt5ct/colors/*.conf "$uhome/.config/qt5ct/colors/"
        sed "s|/etc/skel/|${uhome#/mnt/rootfs}/|g" /mnt/rootfs/etc/skel/.config/qt5ct/qt5ct.conf > "$uhome/.config/qt5ct/qt5ct.conf"
        cp -f /mnt/rootfs/etc/skel/.config/vlc/vlcrc "$uhome/.config/vlc/vlcrc"
        chmod 0644 "$uhome/.config/qt5ct/qt5ct.conf" "$uhome/.config/qt5ct/colors/"*.conf "$uhome/.config/vlc/vlcrc"
    fi
done
[ -d /mnt/rootfs/home/tinexus ] && chroot /mnt/rootfs chown -R 1000:1000 /home/tinexus/.config 2>/dev/null || true

# Sync branding (/usr/lib/tinexus-{os,lsb}-release + diverted /etc/{os,lsb}-release), /etc/tinexus-release, Calamares grubcfg, and compositor unit
if [ -f "$PROJECT_DIR/data/branding/tinexus-os-release" ]; then
    mkdir -p /mnt/rootfs/usr/lib
    tr -d '\r' < "$PROJECT_DIR/data/branding/tinexus-os-release" > /mnt/rootfs/usr/lib/tinexus-os-release
    chmod 0644 /mnt/rootfs/usr/lib/tinexus-os-release
    chroot /mnt/rootfs env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        /bin/sh -c '
            if ! dpkg-divert --list /etc/os-release 2>/dev/null | grep -Fq "to /etc/os-release.distrib"; then
                dpkg-divert --local --rename --divert /etc/os-release.distrib --add /etc/os-release
            fi
            ln -sf ../usr/lib/tinexus-os-release /etc/os-release
        '
fi
if [ -f "$PROJECT_DIR/data/branding/tinexus-lsb-release" ]; then
    mkdir -p /mnt/rootfs/usr/lib
    tr -d '\r' < "$PROJECT_DIR/data/branding/tinexus-lsb-release" > /mnt/rootfs/usr/lib/tinexus-lsb-release
    chmod 0644 /mnt/rootfs/usr/lib/tinexus-lsb-release
    chroot /mnt/rootfs env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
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
tinexus_build_kernel=""
if [ -f /mnt/isomnt/boot/vmlinuz ]; then
    tinexus_build_kernel="$(file -b /mnt/isomnt/boot/vmlinuz 2>/dev/null | sed -n 's/.*version \([^ ]*\).*/\1/p' || true)"
fi
if [ -z "$tinexus_build_kernel" ] && [ -d /mnt/rootfs/lib/modules ]; then
    tinexus_build_kernel="$(find /mnt/rootfs/lib/modules -mindepth 1 -maxdepth 1 -type d -printf '%f\n' 2>/dev/null | sort -V -r | head -n 1 || true)"
fi
tinexus_build_kernel="${tinexus_build_kernel:-unknown}"
cat > /mnt/rootfs/etc/tinexus-release << EOF_TINEXUS_REL
COMMIT=$tinexus_build_commit
BRANCH=$tinexus_build_branch
BUILD_DATE=$tinexus_build_date
KERNEL=$tinexus_build_kernel
EOF_TINEXUS_REL
chmod 0644 /mnt/rootfs/etc/tinexus-release
[ -s /mnt/rootfs/etc/tinexus-release ] || { echo "[FATAL] Build identity file missing in rootfs: /mnt/rootfs/etc/tinexus-release" >&2; exit 1; }

if [ -d "$PROJECT_DIR"/data/calamares ]; then
    mkdir -p /mnt/rootfs/etc/calamares
    cp -rf "$PROJECT_DIR"/data/calamares/* /mnt/rootfs/etc/calamares/
    if [ -f "$PROJECT_DIR"/data/calamares/scripts/tinexus-installer ]; then
        tr -d '\r' < "$PROJECT_DIR"/data/calamares/scripts/tinexus-installer > /mnt/rootfs/usr/bin/tinexus-installer
        chmod 0755 /mnt/rootfs/usr/bin/tinexus-installer
    fi
fi
for idesk in /mnt/rootfs/usr/share/applications/tinexus-installer.desktop /mnt/rootfs/home/tinexus/Desktop/tinexus-installer.desktop /mnt/rootfs/etc/skel/Desktop/tinexus-installer.desktop; do
    if [ -f "$idesk" ]; then
        sed -i 's|^Exec=.*|Exec=/usr/bin/tinexus-installer|' "$idesk"
    fi
done
if [ -f /mnt/rootfs/etc/default/grub ]; then
    sed -i 's/^#*GRUB_DISABLE_OS_PROBER=.*/GRUB_DISABLE_OS_PROBER=false/;s/^GRUB_TIMEOUT_STYLE=.*/GRUB_TIMEOUT_STYLE=menu/;s/^GRUB_TIMEOUT=.*/GRUB_TIMEOUT=5/' /mnt/rootfs/etc/default/grub 2>/dev/null || true
    grep -q '^GRUB_DISABLE_OS_PROBER=' /mnt/rootfs/etc/default/grub 2>/dev/null || printf '\nGRUB_DISABLE_OS_PROBER=false\n' >> /mnt/rootfs/etc/default/grub
fi
for svc_u in tinexus-comp.service tinexus-session-prep.service tinexus-hardware-env.service tinexus-splash.service tinexus-serviced.service tinexus-desktop.service tinexus-session.target; do
    if [ -f "$PROJECT_DIR/data/systemd/$svc_u" ]; then
        cp -f "$PROJECT_DIR/data/systemd/$svc_u" "/mnt/rootfs/lib/systemd/system/$svc_u" 2>/dev/null || true
        cp -f "$PROJECT_DIR/data/systemd/$svc_u" "/mnt/rootfs/etc/systemd/system/$svc_u" 2>/dev/null || true
    fi
done
if [ -f "$PROJECT_DIR"/data/systemd/90-tinexus.preset ]; then
    mkdir -p /mnt/rootfs/lib/systemd/system-preset /mnt/rootfs/etc/systemd/system-preset
    cp -f "$PROJECT_DIR"/data/systemd/90-tinexus.preset /mnt/rootfs/lib/systemd/system-preset/90-tinexus.preset 2>/dev/null || true
    cp -f "$PROJECT_DIR"/data/systemd/90-tinexus.preset /mnt/rootfs/etc/systemd/system-preset/90-tinexus.preset 2>/dev/null || true
fi
if [ -f "$PROJECT_DIR"/data/systemd/10-tinexus-power.conf ]; then
    mkdir -p /mnt/rootfs/etc/systemd/logind.conf.d
    cp -f "$PROJECT_DIR"/data/systemd/10-tinexus-power.conf /mnt/rootfs/etc/systemd/logind.conf.d/10-tinexus-power.conf
fi
if [ -f "$PROJECT_DIR"/data/udev/90-tinexus-power.rules ]; then
    mkdir -p /mnt/rootfs/etc/udev/rules.d
    cp -f "$PROJECT_DIR"/data/udev/90-tinexus-power.rules /mnt/rootfs/etc/udev/rules.d/90-tinexus-power.rules
fi
if [ -f "$PROJECT_DIR"/data/dbus/io.tinexus.shell.Supervisor.conf ]; then
    mkdir -p /mnt/rootfs/etc/dbus-1/system.d
    cp -f "$PROJECT_DIR"/data/dbus/io.tinexus.shell.Supervisor.conf /mnt/rootfs/etc/dbus-1/system.d/io.tinexus.shell.Supervisor.conf
fi
mkdir -p /mnt/rootfs/etc/pam.d
for pam_file in tinexus-session tinexus-lock greetd; do
    if [ -f "$PROJECT_DIR/data/pam/$pam_file" ]; then
        cp -f "$PROJECT_DIR/data/pam/$pam_file" "/mnt/rootfs/etc/pam.d/$pam_file"
        chmod 0644 "/mnt/rootfs/etc/pam.d/$pam_file"
    fi
done
rm -f /mnt/rootfs/usr/bin/lxpolkit /mnt/rootfs/etc/xdg/autostart/lxpolkit.desktop 2>/dev/null || true
if [ -f "$PROJECT_DIR"/tools/tinexus-session-prep ]; then
    cp -f "$PROJECT_DIR"/tools/tinexus-session-prep /mnt/rootfs/usr/bin/tinexus-session-prep
    chmod 0755 /mnt/rootfs/usr/bin/tinexus-session-prep
fi
if [ -f "$PROJECT_DIR/tools/tinexus-load-env" ]; then
    mkdir -p /mnt/rootfs/usr/lib/tinexus
    tr -d '\r' < "$PROJECT_DIR/tools/tinexus-load-env" > /mnt/rootfs/usr/lib/tinexus/load-env.sh
    chmod 0755 /mnt/rootfs/usr/lib/tinexus/load-env.sh
fi
if [ -f "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" ]; then
    mkdir -p /mnt/rootfs/usr/lib/tmpfiles.d
    tr -d '\r' < "$PROJECT_DIR/data/tmpfiles.d/tinexus.conf" > /mnt/rootfs/usr/lib/tmpfiles.d/tinexus.conf
    chmod 0644 /mnt/rootfs/usr/lib/tmpfiles.d/tinexus.conf
fi
for sess_bin in tinexus-greeter-comp tinexus-greeter-start tinexus-session-start; do
    if [ -f "$PROJECT_DIR/tools/$sess_bin" ]; then
        tr -d '\r' < "$PROJECT_DIR/tools/$sess_bin" > "/mnt/rootfs/usr/bin/$sess_bin"
        chmod 0755 "/mnt/rootfs/usr/bin/$sess_bin"
    fi
done
rm -f /mnt/rootfs/usr/share/icons/hicolor/scalable/apps/tinexus-settings.svg \
      /mnt/rootfs/usr/share/pixmaps/tinexus-settings.svg \
      /mnt/rootfs/usr/share/tinexus/tinexus-settings.svg 2>/dev/null || true
if ls "$PROJECT_DIR"/assets/icons/tinexus-*.png >/dev/null 2>&1; then
    mkdir -p /mnt/rootfs/usr/share/tinexus/icons /mnt/rootfs/usr/share/pixmaps
    cp -f "$PROJECT_DIR"/assets/icons/tinexus-*.png /mnt/rootfs/usr/share/tinexus/icons/
    cp -f "$PROJECT_DIR"/assets/icons/tinexus-*.png /mnt/rootfs/usr/share/pixmaps/
    chmod 0644 /mnt/rootfs/usr/share/tinexus/icons/tinexus-*.png /mnt/rootfs/usr/share/pixmaps/tinexus-*.png
fi
for isz in 256x256 128x128 64x64 48x48; do
    if [ -d "$PROJECT_DIR/assets/icons/apps/$isz" ]; then
        mkdir -p "/mnt/rootfs/usr/share/icons/hicolor/$isz/apps"
        cp -f "$PROJECT_DIR/assets/icons/apps/$isz/"*.png "/mnt/rootfs/usr/share/icons/hicolor/$isz/apps/" 2>/dev/null || true
        chmod 0644 "/mnt/rootfs/usr/share/icons/hicolor/$isz/apps/"tinexus-*.png 2>/dev/null || true
    fi
done
if [ -d "$PROJECT_DIR"/assets/icons/status ]; then
    mkdir -p /mnt/rootfs/usr/share/tinexus/icons/status
    cp -f "$PROJECT_DIR"/assets/icons/status/*.svg /mnt/rootfs/usr/share/tinexus/icons/status/ 2>/dev/null || true
    chmod 0644 /mnt/rootfs/usr/share/tinexus/icons/status/*.svg 2>/dev/null || true
fi
if [ -d "$PROJECT_DIR"/assets/icons/tinexus-file-icons ]; then
    rm -rf /mnt/rootfs/usr/share/tinexus/icons/tinexus-file-icons
    mkdir -p /mnt/rootfs/usr/share/tinexus/icons/tinexus-file-icons
    cp -rf "$PROJECT_DIR"/assets/icons/tinexus-file-icons/* /mnt/rootfs/usr/share/tinexus/icons/tinexus-file-icons/ 2>/dev/null || true
    find /mnt/rootfs/usr/share/tinexus/icons/tinexus-file-icons -type d -exec chmod 0755 {} + 2>/dev/null || true
    find /mnt/rootfs/usr/share/tinexus/icons/tinexus-file-icons -type f -exec chmod 0644 {} + 2>/dev/null || true
fi
if [ -d "$PROJECT_DIR"/assets/icons/tinexus-monitor-icons ]; then
    rm -rf /mnt/rootfs/usr/share/tinexus/icons/tinexus-monitor-icons
    mkdir -p /mnt/rootfs/usr/share/tinexus/icons/tinexus-monitor-icons
    cp -rf "$PROJECT_DIR"/assets/icons/tinexus-monitor-icons/* /mnt/rootfs/usr/share/tinexus/icons/tinexus-monitor-icons/ 2>/dev/null || true
    find /mnt/rootfs/usr/share/tinexus/icons/tinexus-monitor-icons -type d -exec chmod 0755 {} + 2>/dev/null || true
    find /mnt/rootfs/usr/share/tinexus/icons/tinexus-monitor-icons -type f -exec chmod 0644 {} + 2>/dev/null || true
fi
mkdir -p /mnt/rootfs/usr/share/applications
for df in tinexus-settings.desktop tinexus-edit.desktop tinexus-photos.desktop tinexus-calc.desktop tinexus-files.desktop tinexus-monitor.desktop tinexus-about.desktop; do
    if [ -f "$PROJECT_DIR/data/applications/$df" ]; then
        cp -f "$PROJECT_DIR/data/applications/$df" "/mnt/rootfs/usr/share/applications/$df"
        chmod 0644 "/mnt/rootfs/usr/share/applications/$df"
    fi
done
if [ -f "$PROJECT_DIR"/data/applications/mimeapps.list ]; then
    mkdir -p /mnt/rootfs/etc/xdg /mnt/rootfs/usr/share/applications
    cp -f "$PROJECT_DIR"/data/applications/mimeapps.list /mnt/rootfs/etc/xdg/mimeapps.list
    cp -f "$PROJECT_DIR"/data/applications/mimeapps.list /mnt/rootfs/usr/share/applications/defaults.list
    chmod 0644 /mnt/rootfs/etc/xdg/mimeapps.list /mnt/rootfs/usr/share/applications/defaults.list
fi
for qapp in tinexus-edit tinexus-photos tinexus-calc; do
    if [ -d "$PROJECT_DIR"/src/common/qml ]; then
        mkdir -p "/mnt/rootfs/usr/share/$qapp/qml" 2>/dev/null || true
        cp -rf "$PROJECT_DIR"/src/common/qml/* "/mnt/rootfs/usr/share/$qapp/qml/" 2>/dev/null || true
    fi
done
# Ensure license-clean open-source archive tools (7zip DFSG-free, unzip, zip) without proprietary unrar
if ! chroot /mnt/rootfs which 7z >/dev/null 2>&1 || ! chroot /mnt/rootfs which unzip >/dev/null 2>&1 || ! chroot /mnt/rootfs which zip >/dev/null 2>&1; then
    chroot /mnt/rootfs /usr/bin/apt-get update -o Acquire::Check-Valid-Until=false 2>/dev/null || true
    chroot /mnt/rootfs /usr/bin/apt-get install -y --no-install-recommends 7zip unzip zip 2>/dev/null || true
fi
# Storage, filesystem, MTP phone support (GVfs), Calamares installer tools (rsync, efibootmgr, btrfs-progs), OS keyring, and SDDM packages
if ! chroot /mnt/rootfs dpkg -s udisks2 >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s gvfs-backends >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s gvfs-fuse >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s rsync >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s efibootmgr >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s btrfs-progs >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s gnome-keyring >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s qtwayland5 >/dev/null 2>&1 || \
   ! chroot /mnt/rootfs dpkg -s qt5ct >/dev/null 2>&1; then
    chroot /mnt/rootfs /usr/bin/apt-get update -o Acquire::Check-Valid-Until=false 2>/dev/null || true
    chroot /mnt/rootfs /usr/bin/apt-get install -y --no-install-recommends \
        udisks2 udiskie exfatprogs ntfs-3g \
        rsync efibootmgr btrfs-progs \
        gvfs gvfs-backends gvfs-fuse mtp-tools \
        gnome-keyring libpam-gnome-keyring \
        qtwayland5 qt5ct \
        2>/dev/null || true
fi
chroot /mnt/rootfs which rsync >/dev/null 2>&1 || { echo "[FATAL] rsync missing inside rootfs (required by Calamares unpackfs)"; exit 1; }
chroot /mnt/rootfs which efibootmgr >/dev/null 2>&1 || { echo "[FATAL] efibootmgr missing inside rootfs (required by Calamares UEFI bootloader)"; exit 1; }
if ! chroot /mnt/rootfs dpkg -s sddm >/dev/null 2>&1; then
    if ls "$PROJECT_DIR"/tools/debs/sddm*.deb >/dev/null 2>&1 || ls "$PROJECT_DIR"/build/debs/sddm*.deb >/dev/null 2>&1; then
        mkdir -p /mnt/rootfs/tmp/offline_debs
        cp -f "$PROJECT_DIR"/tools/debs/sddm*.deb "$PROJECT_DIR"/build/debs/sddm*.deb /mnt/rootfs/tmp/offline_debs/ 2>/dev/null || true
        chroot /mnt/rootfs /bin/bash -c 'dpkg -i /tmp/offline_debs/sddm*.deb || apt-get install -f -y --no-install-recommends' || true
        rm -rf /mnt/rootfs/tmp/offline_debs
    else
        echo "[INFO] Installing sddm via apt-get update..."
        chroot /mnt/rootfs /usr/bin/apt-get update -o Acquire::Check-Valid-Until=false || true
        chroot /mnt/rootfs /usr/bin/apt-get install -y --no-install-recommends sddm || true
    fi
fi
[ -x /mnt/rootfs/usr/bin/sddm ] || { echo "[FATAL] /usr/bin/sddm missing after install (check apt network or tools/debs/sddm*.deb offline fallback)"; exit 1; }
# Ensure every external runtime Depends package declared in tools/package_tinexus_debs.sh (incl. fonts-noto-cjk) is installed.
bash "$PROJECT_DIR/tools/check_deb_depends.sh" --install --from-script "$PROJECT_DIR/tools/package_tinexus_debs.sh" /mnt/rootfs \
    || { echo "[FATAL] Missing external Tinexus Depends package(s) in rootfs"; exit 1; }
if [ -f "$PROJECT_DIR"/data/sddm/tinexus.conf ]; then
    mkdir -p /mnt/rootfs/etc/sddm.conf.d
    tr -d '\r' < "$PROJECT_DIR"/data/sddm/tinexus.conf > /mnt/rootfs/etc/sddm.conf.d/tinexus.conf
    chmod 0644 /mnt/rootfs/etc/sddm.conf.d/tinexus.conf
fi
if [ -f "$PROJECT_DIR"/data/wayland-sessions/tinexus.desktop ]; then
    mkdir -p /mnt/rootfs/usr/share/wayland-sessions
    tr -d '\r' < "$PROJECT_DIR"/data/wayland-sessions/tinexus.desktop > /mnt/rootfs/usr/share/wayland-sessions/tinexus.desktop
    chmod 0644 /mnt/rootfs/usr/share/wayland-sessions/tinexus.desktop
fi
if [ -d "$PROJECT_DIR"/data/sddm/theme ]; then
    mkdir -p /mnt/rootfs/usr/share/sddm/themes/tinexus
    for f in metadata.desktop theme.conf Main.qml; do
        [ -f "$PROJECT_DIR/data/sddm/theme/$f" ] && tr -d '\r' < "$PROJECT_DIR/data/sddm/theme/$f" > "/mnt/rootfs/usr/share/sddm/themes/tinexus/$f"
    done
    if [ -f "$PROJECT_DIR"/assets/wallpaper/tinexus-glass-dark.png ]; then
        cp -f "$PROJECT_DIR"/assets/wallpaper/tinexus-glass-dark.png /mnt/rootfs/usr/share/sddm/themes/tinexus/background.png
    fi
    chmod 0644 /mnt/rootfs/usr/share/sddm/themes/tinexus/*
fi
if [ -f "$PROJECT_DIR"/data/systemd/sddm.service.d/10-tinexus.conf ]; then
    mkdir -p /mnt/rootfs/etc/systemd/system/sddm.service.d
    tr -d '\r' < "$PROJECT_DIR"/data/systemd/sddm.service.d/10-tinexus.conf > /mnt/rootfs/etc/systemd/system/sddm.service.d/10-tinexus.conf
    chmod 0644 /mnt/rootfs/etc/systemd/system/sddm.service.d/10-tinexus.conf
fi
if [ -d "$PROJECT_DIR"/data/plymouth/themes/tinexus ]; then
    mkdir -p /mnt/rootfs/usr/share/plymouth/themes/tinexus
    cp -f "$PROJECT_DIR"/data/plymouth/themes/tinexus/* /mnt/rootfs/usr/share/plymouth/themes/tinexus/
    chmod 0644 /mnt/rootfs/usr/share/plymouth/themes/tinexus/*
    chroot /mnt/rootfs update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth \
        /usr/share/plymouth/themes/tinexus/tinexus.plymouth 200 2>/dev/null || true
    chroot /mnt/rootfs update-alternatives --set default.plymouth \
        /usr/share/plymouth/themes/tinexus/tinexus.plymouth 2>/dev/null || true
fi
chroot /mnt/rootfs systemctl enable plymouth-reboot.service plymouth-poweroff.service plymouth-halt.service 2>/dev/null || true
chroot /mnt/rootfs /usr/bin/update-desktop-database /usr/share/applications 2>/dev/null || true
if [ -f "$PROJECT_DIR"/data/sysctl/99-tinexus-userns.conf ]; then
    mkdir -p /mnt/rootfs/etc/sysctl.d
    tr -d '\r' < "$PROJECT_DIR"/data/sysctl/99-tinexus-userns.conf > /mnt/rootfs/etc/sysctl.d/99-tinexus-userns.conf
    chmod 0644 /mnt/rootfs/etc/sysctl.d/99-tinexus-userns.conf
fi
rm -f /mnt/rootfs/etc/sysctl.d/20-quiet-printk.conf 2>/dev/null || true
if [ -f "$PROJECT_DIR"/data/sysctl/90-quiet-printk.conf ]; then
    mkdir -p /mnt/rootfs/etc/sysctl.d
    tr -d '\r' < "$PROJECT_DIR"/data/sysctl/90-quiet-printk.conf > /mnt/rootfs/etc/sysctl.d/90-quiet-printk.conf
    chmod 0644 /mnt/rootfs/etc/sysctl.d/90-quiet-printk.conf
fi
if [ -x /mnt/rootfs/usr/bin/sddm-greeter-qt6 ] && [ ! -e /mnt/rootfs/usr/bin/sddm-greeter ]; then
    ln -sf sddm-greeter-qt6 /mnt/rootfs/usr/bin/sddm-greeter
fi
if [ -f "$PROJECT_DIR"/data/systemd/10-quiet-console.conf ]; then
    mkdir -p /mnt/rootfs/etc/systemd/system.conf.d
    tr -d '\r' < "$PROJECT_DIR"/data/systemd/10-quiet-console.conf > /mnt/rootfs/etc/systemd/system.conf.d/10-quiet-console.conf
    chmod 0644 /mnt/rootfs/etc/systemd/system.conf.d/10-quiet-console.conf
fi
if [ -f "$PROJECT_DIR"/data/systemd/coredump.conf.d/90-tinexus.conf ]; then
    mkdir -p /mnt/rootfs/usr/lib/systemd/coredump.conf.d
    tr -d '\r' < "$PROJECT_DIR"/data/systemd/coredump.conf.d/90-tinexus.conf > /mnt/rootfs/usr/lib/systemd/coredump.conf.d/90-tinexus.conf
    chmod 0644 /mnt/rootfs/usr/lib/systemd/coredump.conf.d/90-tinexus.conf
fi
if [ -f /mnt/rootfs/etc/environment ]; then
    sed -i '/^GLYCIN_NO_SANDBOX=/d' /mnt/rootfs/etc/environment 2>/dev/null || true
fi
for raw_bin in /usr/sbin/dhclient /usr/sbin/wpa_supplicant /usr/sbin/ip /usr/bin/ip /usr/sbin/iw /usr/bin/busybox; do
    if [ -f "/mnt/rootfs$raw_bin" ] && [ ! -L "/mnt/rootfs$raw_bin" ]; then
        chroot /mnt/rootfs setcap -r "$raw_bin" 2>/dev/null || true
    fi
done
if [ -d /mnt/rootfs/var/lib/dhcp ]; then
    chmod 0755 /mnt/rootfs/var/lib/dhcp
fi
rm -f /mnt/rootfs/etc/tmpfiles.d/wpa_supplicant.conf
if [ -f "$PROJECT_DIR"/tools/tinexus-bwrap-shim ] && [ -x /mnt/rootfs/usr/bin/bwrap ]; then
    chroot /mnt/rootfs /bin/bash -c '
        if [ ! -e /usr/bin/bwrap.real ] && ! dpkg-divert --list /usr/bin/bwrap | grep -q bwrap.real; then
            dpkg-divert --local --rename --divert /usr/bin/bwrap.real --add /usr/bin/bwrap
        fi
    '
    cp -f "$PROJECT_DIR"/tools/tinexus-bwrap-shim /mnt/rootfs/usr/bin/bwrap
    chmod 0755 /mnt/rootfs/usr/bin/bwrap
fi
chroot /mnt/rootfs /bin/bash -c '
    if [ -x /usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders ]; then
        /usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders --update-cache || true
    fi
    update-mime-database /usr/share/mime 2>/dev/null || true
    gtk-update-icon-cache -f -q /usr/share/icons/hicolor 2>/dev/null || true
    gtk-update-icon-cache -f -q /usr/share/icons/Papirus 2>/dev/null || true
    fc-cache -f 2>/dev/null || true
'
mkdir -p /mnt/rootfs/etc/NetworkManager/conf.d /mnt/rootfs/etc/modules-load.d
cat > /mnt/rootfs/etc/NetworkManager/conf.d/10-tinexus-managed.conf << 'EOF_NM_MAN'
[keyfile]
unmanaged-devices=none
EOF_NM_MAN
printf 'usbnet\ncdc_ether\ncdc_ncm\ncdc_eem\nrndis_host\nipheth\n' > /mnt/rootfs/etc/modules-load.d/tinexus-usbnet.conf
if [ -d "$PROJECT_DIR"/data/polkit ]; then
    mkdir -p /mnt/rootfs/etc/polkit-1/rules.d
    for prule in "$PROJECT_DIR"/data/polkit/*.rules; do
        [ -f "$prule" ] || continue
        tr -d '\r' < "$prule" > "/mnt/rootfs/etc/polkit-1/rules.d/$(basename "$prule")"
        chmod 0644 "/mnt/rootfs/etc/polkit-1/rules.d/$(basename "$prule")"
    done
fi
if [ -f "$PROJECT_DIR"/data/polkit/io.tinexus.users.policy ]; then
    mkdir -p /mnt/rootfs/usr/share/polkit-1/actions
    cp -f "$PROJECT_DIR"/data/polkit/io.tinexus.users.policy /mnt/rootfs/usr/share/polkit-1/actions/io.tinexus.users.policy
    chmod 0644 /mnt/rootfs/usr/share/polkit-1/actions/io.tinexus.users.policy
fi
if [ -f "$PROJECT_DIR"/assets/portals/tinexus-portals.conf ]; then
    # Vendor portal defaults live solely in /usr/share so package upgrades take effect
    # without being shadowed by an unowned copy in /etc/xdg.
    mkdir -p /mnt/rootfs/usr/share/xdg-desktop-portal
    cp -f "$PROJECT_DIR"/assets/portals/tinexus-portals.conf /mnt/rootfs/usr/share/xdg-desktop-portal/tinexus-portals.conf
    chmod 0644 /mnt/rootfs/usr/share/xdg-desktop-portal/tinexus-portals.conf
fi
mkdir -p /mnt/rootfs/etc/xdg/xdg-desktop-portal-wlr
cat > /mnt/rootfs/etc/xdg/xdg-desktop-portal-wlr/config << 'EOF_PORTAL_WLR'
[screencast]
chooser_type=dmenu
chooser_cmd=/usr/bin/tinexus-screencast-chooser
EOF_PORTAL_WLR
chmod 0644 /mnt/rootfs/etc/xdg/xdg-desktop-portal-wlr/config
# Allow Firefox to follow live XDG Portal color-scheme (Dark <-> Light)
mkdir -p /mnt/rootfs/etc/firefox /mnt/rootfs/usr/lib/firefox/browser/defaults/preferences
cat > /mnt/rootfs/etc/firefox/firefox.js << 'EOF_SYSFF'
pref("browser.theme.toolbar-theme", 2);
pref("browser.theme.content-theme", 2);
pref("extensions.activeThemeID", "default-theme@mozilla.org");
pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);
EOF_SYSFF
cp -f /mnt/rootfs/etc/firefox/firefox.js /mnt/rootfs/usr/lib/firefox/browser/defaults/preferences/syspref.js 2>/dev/null || true
for ff_userjs in /mnt/rootfs/etc/skel/.mozilla/firefox/tinexus.default/user.js /mnt/rootfs/root/.mozilla/firefox/tinexus.default/user.js /mnt/rootfs/home/tinexus/.mozilla/firefox/tinexus.default/user.js; do
    if [ -f "$ff_userjs" ]; then
        sed -i '/ui\.systemUsesDarkTheme/d;/browser\.in-content\.dark-mode/d' "$ff_userjs" 2>/dev/null || true
        sed -i 's/user_pref("browser\.theme\.toolbar-theme", 0);/user_pref("browser.theme.toolbar-theme", 2);/g;s/user_pref("browser\.theme\.content-theme", 0);/user_pref("browser.theme.content-theme", 2);/g;s/firefox-compact-dark@mozilla\.org/default-theme@mozilla.org/g' "$ff_userjs" 2>/dev/null || true
    fi
done
if [ -d "$PROJECT_DIR"/data/grub/themes/tinexus ]; then
    rm -rf /mnt/rootfs/boot/grub/themes/tinexus
    mkdir -p /mnt/rootfs/boot/grub/themes/tinexus
    cp -rf "$PROJECT_DIR"/data/grub/themes/tinexus/* /mnt/rootfs/boot/grub/themes/tinexus/
fi

echo "[INFO] Preparing graphical GRUB EFI/BIOS images, modules, and ESP..."
GRUB_STAGING="/tmp/tinexus_grub_staging"
rm -rf "$GRUB_STAGING"
mkdir -p "$GRUB_STAGING/x86_64-efi" "$GRUB_STAGING/i386-pc"

cat > /mnt/rootfs/tmp/grub_embedded.cfg << 'EOEMBEDDED'
search --no-floppy --set=root --label TINEXUS_LIVE
set prefix=($root)/boot/grub
configfile $prefix/grub.cfg
EOEMBEDDED

EFI_MODULES=(
    part_gpt part_msdos fat exfat iso9660
    normal boot linux linux16 configfile
    search search_fs_uuid search_fs_file search_label
    gfxterm gfxterm_background gfxmenu png jpeg tga bitmap bitmap_scale
    all_video video_fb video efi_gop font gettext
    echo test true ls cat reboot halt
)
BIOS_MODULES=(
    biosdisk iso9660 normal linux search search_label search_fs_uuid
    configfile echo test reboot halt gfxterm gfxterm_background gfxmenu
    png jpeg tga bitmap bitmap_scale all_video video video_fb vbe vga font gettext
)

chroot /mnt/rootfs /usr/bin/grub-mkimage -O x86_64-efi \
    -d /usr/lib/grub/x86_64-efi \
    -p /boot/grub \
    -c /tmp/grub_embedded.cfg \
    -o /tmp/BOOTX64.EFI \
    "${EFI_MODULES[@]}"
cp -f /mnt/rootfs/tmp/BOOTX64.EFI "$GRUB_STAGING/BOOTX64.EFI"

chroot /mnt/rootfs /usr/bin/grub-mkimage -O i386-pc \
    -d /usr/lib/grub/i386-pc \
    -p /boot/grub \
    -c /tmp/grub_embedded.cfg \
    -o /tmp/core.img \
    "${BIOS_MODULES[@]}"
cat /mnt/rootfs/usr/lib/grub/i386-pc/cdboot.img /mnt/rootfs/tmp/core.img > "$GRUB_STAGING/eltorito.img"
cp -f "$GRUB_STAGING/eltorito.img" "$GRUB_STAGING/i386-pc/eltorito.img"

for mod in "${EFI_MODULES[@]}"; do
    [ -f "/mnt/rootfs/usr/lib/grub/x86_64-efi/${mod}.mod" ] && cp -f "/mnt/rootfs/usr/lib/grub/x86_64-efi/${mod}.mod" "$GRUB_STAGING/x86_64-efi/" || true
done
for mod in "${BIOS_MODULES[@]}"; do
    [ -f "/mnt/rootfs/usr/lib/grub/i386-pc/${mod}.mod" ] && cp -f "/mnt/rootfs/usr/lib/grub/i386-pc/${mod}.mod" "$GRUB_STAGING/i386-pc/" || true
done
cp -f /mnt/rootfs/usr/lib/grub/i386-pc/boot_hybrid.img "$GRUB_STAGING/boot_hybrid.img"

ESP_IMG="$GRUB_STAGING/esp.img"
# Keep ESP at 16 MiB (32768 x 512-byte sectors) so El Torito's 16-bit Ldsiz never overflows to 0 (KI-054).
dd if=/dev/zero of=/mnt/rootfs/tmp/esp_update.img bs=1M count=16 status=none
chroot /mnt/rootfs /usr/sbin/mkfs.vfat -n "TINEXUS_EFI" /tmp/esp_update.img >/dev/null
mv -f /mnt/rootfs/tmp/esp_update.img "$ESP_IMG"
mkdir -p "$GRUB_STAGING/esp_mnt"
mount -o loop,rw "$ESP_IMG" "$GRUB_STAGING/esp_mnt"
mkdir -p "$GRUB_STAGING/esp_mnt/EFI/BOOT"
cp -f "$GRUB_STAGING/BOOTX64.EFI" "$GRUB_STAGING/esp_mnt/EFI/BOOT/BOOTX64.EFI"
sync
umount "$GRUB_STAGING/esp_mnt"
rm -f /mnt/rootfs/tmp/BOOTX64.EFI /mnt/rootfs/tmp/core.img /mnt/rootfs/tmp/grub_embedded.cfg

# Ensure sddm (DisplayServer=wayland) + systemd-logind presets, sddm device groups, and retire greetd/seatd/legacy unit chain
echo "[INFO] Ensuring SDDM Wayland + logind presets and device permissions..."
if [ -f "$PROJECT_DIR/data/systemd/90-tinexus.preset" ]; then
    mkdir -p /mnt/rootfs/etc/systemd/system-preset /mnt/rootfs/lib/systemd/system-preset
    tr -d '\r' < "$PROJECT_DIR"/data/systemd/90-tinexus.preset > /mnt/rootfs/etc/systemd/system-preset/90-tinexus.preset
    tr -d '\r' < "$PROJECT_DIR"/data/systemd/90-tinexus.preset > /mnt/rootfs/lib/systemd/system-preset/90-tinexus.preset
fi
chroot /mnt/rootfs /bin/bash -c "
    groupadd -r -f seat 2>/dev/null || true
    usermod -aG video,input,render,seat tinexus 2>/dev/null || true
    if id sddm >/dev/null 2>&1; then
        usermod -aG video,input,render,seat sddm 2>/dev/null || true
    fi
    systemctl disable greetd.service 2>/dev/null || true
    systemctl disable seatd.service 2>/dev/null || true
    systemctl disable tinexus-session.target 2>/dev/null || true
    systemctl disable tinexus-session-prep.service 2>/dev/null || true
    systemctl disable tinexus-comp.service 2>/dev/null || true
    systemctl disable tinexus-serviced.service 2>/dev/null || true
    systemctl disable tinexus-shell.service 2>/dev/null || true
    systemctl disable tinexus-dock.service 2>/dev/null || true
    systemctl disable getty@tty1.service 2>/dev/null || true
    systemctl enable tinexus-hardware-env.service 2>/dev/null || true
    systemctl enable sddm.service 2>/dev/null || true
    mkdir -p /etc/X11
    echo '/usr/bin/sddm' > /etc/X11/default-display-manager
    if [ -f /usr/lib/systemd/system/sddm.service ]; then
        ln -sf /usr/lib/systemd/system/sddm.service /etc/systemd/system/display-manager.service
    elif [ -f /lib/systemd/system/sddm.service ]; then
        ln -sf /lib/systemd/system/sddm.service /etc/systemd/system/display-manager.service
    fi
    systemctl enable usbmuxd.service 2>/dev/null || true
    systemctl enable power-profiles-daemon.service 2>/dev/null || true
    systemctl mask NetworkManager-wait-online.service 2>/dev/null || true
    systemctl mask systemd-networkd-wait-online.service 2>/dev/null || true
"

echo "[INFO] Verifying rootfs binaries..."
ls -lh /mnt/rootfs/usr/bin/tinexus-settings \
       /mnt/rootfs/usr/bin/tinexus-settings-ui \
       /mnt/rootfs/usr/bin/tinexus-session \
       /mnt/rootfs/usr/bin/tinexus-notifications \
       /mnt/rootfs/usr/bin/tinexus-clipd \
       /mnt/rootfs/usr/bin/tinexus-searchd \
       /mnt/rootfs/usr/bin/tinexus-screenshot \
       /mnt/rootfs/usr/bin/tinexus-shell \
       /mnt/rootfs/usr/bin/tinexus-dock \
       /mnt/rootfs/usr/bin/tinexus-launcher \
       /mnt/rootfs/usr/bin/tinexus-comp \
       /mnt/rootfs/usr/bin/tinexus-edit \
       /mnt/rootfs/usr/bin/tinexus-photos \
       /mnt/rootfs/usr/bin/tinexus-calc \
       /mnt/rootfs/usr/bin/tinexus-files \
       /mnt/rootfs/usr/bin/tinexus-desktop

echo "[INFO] Running pre-pack security verification inside mounted rootfs..."
chroot /mnt/rootfs /bin/bash -c '
    echo "=== pre-pack: tinexus-switch-login ==="
    if ls -la /usr/bin/tinexus-switch-login 2>&1; then
        echo "[FATAL] /usr/bin/tinexus-switch-login still exists in rootfs!" >&2
        exit 1
    fi
    echo "=== pre-pack: getcap -r /usr ==="
    caps_out="$(getcap -r /usr 2>/dev/null || true)"
    printf "%s\n" "$caps_out"
    if printf "%s\n" "$caps_out" | grep -qE "/(ip|iw|dhclient|wpa_supplicant|busybox)([[:space:]]|$)"; then
        echo "[FATAL] Unexpected file capabilities on network/busybox binaries!" >&2
        exit 1
    fi
    echo "=== pre-pack: /etc/pam.d/tinexus-session ==="
    cat /etc/pam.d/tinexus-session
    if grep -q "pam_permit" /etc/pam.d/tinexus-session; then
        echo "[FATAL] pam_permit found in /etc/pam.d/tinexus-session!" >&2
        exit 1
    fi
    echo "=== pre-pack: sysctl userns/apparmor ==="
    ls /etc/sysctl.d /usr/lib/sysctl.d 2>/dev/null | grep -i -E "userns|apparmor" || echo "(none)"
    echo "=== pre-pack: /etc/polkit-1/rules.d/50-tinexus-network.rules ==="
    cat /etc/polkit-1/rules.d/50-tinexus-network.rules
    if grep -q "settings.modify.system" /etc/polkit-1/rules.d/50-tinexus-network.rules; then
        echo "[FATAL] settings.modify.system present in 50-tinexus-network.rules!" >&2
        exit 1
    fi
    echo "=== pre-pack: GLYCIN_NO_SANDBOX in /etc/environment ==="
    if grep -n GLYCIN_NO_SANDBOX /etc/environment 2>/dev/null; then
        echo "[FATAL] GLYCIN_NO_SANDBOX found in /etc/environment!" >&2
        exit 1
    else
        echo "(empty)"
    fi
    echo "=== pre-pack: load-env.sh and tmpfiles.d/tinexus.conf ==="
    ls -la /usr/lib/tinexus/load-env.sh /usr/lib/tmpfiles.d/tinexus.conf
'

echo "[INFO] Unmounting chroot bind mounts before squashfs..."
umount -l /mnt/rootfs/mnt/rootfs/workspace 2>/dev/null || true
umount -l /mnt/rootfs/mnt/rootfs/proc 2>/dev/null || true
umount -l /mnt/rootfs/mnt/rootfs/sys 2>/dev/null || true
umount -l /mnt/rootfs/mnt/rootfs/dev 2>/dev/null || true
umount -l /mnt/rootfs/mnt/rootfs 2>/dev/null || true
umount -l /mnt/rootfs/mnt/squashfs 2>/dev/null || true
umount -l /mnt/rootfs/mnt/isomnt 2>/dev/null || true
umount -l /mnt/rootfs/mnt/workdisk 2>/dev/null || true
umount -l /mnt/rootfs/mnt/* 2>/dev/null || true
umount -l /mnt/rootfs/workspace 2>/dev/null || true
rmdir /mnt/rootfs/workspace 2>/dev/null || true
umount -l /mnt/rootfs/dev/pts 2>/dev/null || true
umount -l /mnt/rootfs/dev 2>/dev/null || true
umount -l /mnt/rootfs/proc 2>/dev/null || true
umount -l /mnt/rootfs/sys 2>/dev/null || true
umount -l /mnt/rootfs/tmp 2>/dev/null || true

rm -rf /mnt/rootfs/mnt/* /mnt/rootfs/tmp/* /mnt/rootfs/tmp/.[!.]* /mnt/rootfs/tmp/..?* /mnt/rootfs/var/tmp/* \
       /mnt/rootfs/root/.bash_history /mnt/rootfs/root/.cache/test-* \
       /mnt/rootfs/root/.local/share/Trash/files/* /mnt/rootfs/root/.local/share/Trash/info/* \
       /mnt/rootfs/home/tinexus/.local/share/Trash/files/* /mnt/rootfs/home/tinexus/.local/share/Trash/info/* 2>/dev/null || true

# Verify /usr/share/tinexus/tinexus-logo.png exists with matching SHA-256 before removing any stale /tinexus-logo.png
LOGO_SRC="$PROJECT_DIR/assets/logo/tinexus-logo.png"
LOGO_DEST="/mnt/rootfs/usr/share/tinexus/tinexus-logo.png"
if [ ! -f "$LOGO_DEST" ]; then
    echo "[FATAL] Canonical logo missing at $LOGO_DEST" >&2
    exit 1
fi
SHA_DEST="$(sha256sum "$LOGO_DEST" | awk '{print $1}')"
if [ -f "$LOGO_SRC" ]; then
    SHA_SRC="$(sha256sum "$LOGO_SRC" | awk '{print $1}')"
    if [ "$SHA_SRC" != "$SHA_DEST" ]; then
        echo "[FATAL] Logo SHA-256 mismatch: $LOGO_SRC ($SHA_SRC) != $LOGO_DEST ($SHA_DEST)" >&2
        exit 1
    fi
fi
if [ -e /mnt/rootfs/tinexus-logo.png ]; then
    SHA_ROOT="$(sha256sum /mnt/rootfs/tinexus-logo.png | awk '{print $1}')"
    if [ "$SHA_ROOT" != "$SHA_DEST" ]; then
        echo "[FATAL] /tinexus-logo.png ($SHA_ROOT) != $LOGO_DEST ($SHA_DEST); refusing to delete" >&2
        exit 1
    fi
    rm -f /mnt/rootfs/tinexus-logo.png
    echo "[INFO] Verified /usr/share/tinexus/tinexus-logo.png ($SHA_DEST) and removed /tinexus-logo.png"
fi

is_allowed_toplevel() {
    case "$1" in
        bin|boot|dev|etc|home|init|lib|lib32|lib64|libx32|media|mnt|opt|proc|root|run|sbin|srv|sys|tmp|usr|var)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

echo "[INFO] Auditing top-level entries under /mnt/rootfs (FHS allowlist)..."
ROOTFS_OFFENDERS=()
while IFS= read -r entry; do
    [ -z "$entry" ] && continue
    if ! is_allowed_toplevel "$entry"; then
        ROOTFS_OFFENDERS+=("$entry")
    fi
done < <(find /mnt/rootfs -mindepth 1 -maxdepth 1 -printf '%f\n' | sort)
if [ "${#ROOTFS_OFFENDERS[@]}" -gt 0 ]; then
    echo "[FATAL] Non-allowlisted top-level entries in /mnt/rootfs:" >&2
    printf '  - %s\n' "${ROOTFS_OFFENDERS[@]}" >&2
    exit 1
fi

echo "[INFO] Compressing updated rootfs into squashfs..."
rm -f "$NEW_SQUASHFS"
mksquashfs /mnt/rootfs "$NEW_SQUASHFS" \
    -comp xz \
    -b 262144 \
    -Xbcj x86 \
    -processors 8 \
    -mem 256M \
    -noappend \
    -wildcards \
    -e 'workspace' 'workspace/*' 'tmp/*' 'var/tmp/*' 'mnt/*' 'proc/*' 'sys/*' 'dev/*' \
       'root/.cache/test-*' 'root/.local/share/Trash/files/*' 'root/.local/share/Trash/info/*'

echo "[INFO] Auditing top-level entries inside $NEW_SQUASHFS via unsquashfs -l..."
SQUASH_OFFENDERS=()
SQUASH_TOP_LIST="$(unsquashfs -l "$NEW_SQUASHFS" | sed -n 's|^squashfs-root/\([^/]*\)$|\1|p' | sort -u)"
echo "[INFO] squashfs-root/ top-level entries:"
while IFS= read -r entry; do
    [ -z "$entry" ] && continue
    echo "  squashfs-root/$entry"
    if ! is_allowed_toplevel "$entry"; then
        SQUASH_OFFENDERS+=("$entry")
    fi
done <<< "$SQUASH_TOP_LIST"
if [ "${#SQUASH_OFFENDERS[@]}" -gt 0 ]; then
    echo "[FATAL] Non-allowlisted top-level entries inside $NEW_SQUASHFS:" >&2
    printf '  - squashfs-root/%s\n' "${SQUASH_OFFENDERS[@]}" >&2
    exit 1
fi

echo "[INFO] Updating ISO with new squashfs, initramfs, GRUB theme, modules, and EFI/BIOS boot images..."
TEMP_GRUB_CFG="/tmp/tinexus_live_grub.cfg"
cat > "$TEMP_GRUB_CFG" << 'EOGRUB'
set default=0
set timeout=2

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

set menu_color_normal=light-gray/black
set menu_color_highlight=white/black
set color_normal=light-gray/black
set color_highlight=white/black

menuentry "Tinexus OS Live (Wayland Desktop)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs quiet splash loglevel=0 rd.udev.log_level=0 udev.log_level=0 rd.systemd.show_status=false systemd.show_status=false systemd.log_level=err systemd.log_target=journal vt.global_cursor_default=0 logo.nologo fbcon=nodefer
    initrd  /boot/initramfs.img
}

menuentry "Tinexus OS Live (Safe Graphics / nomodeset)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs nomodeset quiet splash loglevel=0 rd.udev.log_level=0 udev.log_level=0 rd.systemd.show_status=false systemd.show_status=false systemd.log_level=err systemd.log_target=journal vt.global_cursor_default=0 logo.nologo fbcon=nodefer
    initrd  /boot/initramfs.img
}

menuentry "Tinexus OS Live (Debug Console & Shell Break)" {
    linux   /boot/vmlinuz root=live:CDLABEL=TINEXUS_LIVE boot=live rd.live.image rd.live.dir=/live rd.live.squashimg=rootfs.squashfs tinexus.debug=1 console=ttyS0,115200n8 console=tty0
    initrd  /boot/initramfs.img
}
EOGRUB

XORRISO_UPDATES=(
    -update "$NEW_SQUASHFS" /live/rootfs.squashfs
    -update "$TEMP_GRUB_CFG" /boot/grub/grub.cfg
    -update "$GRUB_STAGING/BOOTX64.EFI" /EFI/BOOT/BOOTX64.EFI
    -update_r "$GRUB_STAGING/x86_64-efi" /boot/grub/x86_64-efi
    -update_r "$GRUB_STAGING/i386-pc" /boot/grub/i386-pc
)
if [ -d "$PROJECT_DIR/data/grub/themes/tinexus" ]; then
    XORRISO_UPDATES+=( -update_r "$PROJECT_DIR/data/grub/themes/tinexus" /boot/grub/themes/tinexus )
fi
if [ -f "$INITRAMFS_IMG" ]; then
    echo "[INFO] Also updating /boot/initramfs.img from $INITRAMFS_IMG..."
    XORRISO_UPDATES+=( -update "$INITRAMFS_IMG" /boot/initramfs.img )
fi

rm -f "$NEW_ISO"
if command -v xorriso >/dev/null 2>&1; then
    xorriso -indev "$ORIG_ISO" \
            -outdev "$NEW_ISO" \
            "${XORRISO_UPDATES[@]}" \
            -boot_image any discard \
            -boot_image grub system_area="$GRUB_STAGING/boot_hybrid.img" \
            -boot_image grub partition_table=on \
            -boot_image grub bin_path=/boot/grub/i386-pc/eltorito.img \
            -boot_image any emul_type=no_emulation \
            -boot_image any load_size=2048 \
            -boot_image any boot_info_table=on \
            -boot_image any next \
            -append_partition 2 28732ac11ff8d211ba4b00a0c93ec93b "$ESP_IMG" \
            -boot_image any appended_part_as=gpt \
            -boot_image any efi_path=--interval:appended_partition_2:all:: \
            -boot_image any emul_type=no_emulation \
            -boot_image any cat_path=/boot.catalog
    echo "[INFO] Verifying updated ISO boot catalog..."
    xorriso -indev "$NEW_ISO" -report_el_torito plain
else
    echo "[INFO] Host xorriso not found — staging inside /mnt/rootfs chroot..."
    mkdir -p /mnt/rootfs/workspace /mnt/rootfs/var/tmp /mnt/rootfs/mnt/iso_staging /mnt/rootfs/mnt/base_iso_dir
    mountpoint -q /mnt/rootfs/workspace || mount --bind "$PROJECT_DIR" /mnt/rootfs/workspace
    mountpoint -q /mnt/rootfs/var/tmp || mount --bind /var/tmp /mnt/rootfs/var/tmp
    mount --bind "$(dirname "$ORIG_ISO")" /mnt/rootfs/mnt/base_iso_dir
    cp -rf "$GRUB_STAGING" /mnt/rootfs/mnt/iso_staging/grub_staging
    cp -f "$TEMP_GRUB_CFG" /mnt/rootfs/mnt/iso_staging/grub.cfg
    CHROOT_NEW_ISO="/var/tmp/$(basename "$NEW_ISO")"
    rm -f "/mnt/rootfs${CHROOT_NEW_ISO}" "/var/tmp/$(basename "$NEW_ISO")"
    CHROOT_UPDATES=(
        -update "$NEW_SQUASHFS" /live/rootfs.squashfs
        -update /mnt/iso_staging/grub.cfg /boot/grub/grub.cfg
        -update /mnt/iso_staging/grub_staging/BOOTX64.EFI /EFI/BOOT/BOOTX64.EFI
        -update_r /mnt/iso_staging/grub_staging/x86_64-efi /boot/grub/x86_64-efi
        -update_r /mnt/iso_staging/grub_staging/i386-pc /boot/grub/i386-pc
    )
    if [ -d "$PROJECT_DIR/data/grub/themes/tinexus" ]; then
        cp -rf "$PROJECT_DIR/data/grub/themes/tinexus" /mnt/rootfs/mnt/iso_staging/grub_theme
        CHROOT_UPDATES+=( -update_r /mnt/iso_staging/grub_theme /boot/grub/themes/tinexus )
    fi
    if [ -f "$INITRAMFS_IMG" ]; then
        cp -f "$INITRAMFS_IMG" /mnt/rootfs/mnt/iso_staging/initramfs.img
        CHROOT_UPDATES+=( -update /mnt/iso_staging/initramfs.img /boot/initramfs.img )
    fi
    chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin xorriso \
            -indev "/mnt/base_iso_dir/$(basename "$ORIG_ISO")" \
            -outdev "$CHROOT_NEW_ISO" \
            "${CHROOT_UPDATES[@]}" \
            -boot_image any discard \
            -boot_image grub system_area="/mnt/iso_staging/grub_staging/boot_hybrid.img" \
            -boot_image grub partition_table=on \
            -boot_image grub bin_path=/boot/grub/i386-pc/eltorito.img \
            -boot_image any emul_type=no_emulation \
            -boot_image any load_size=2048 \
            -boot_image any boot_info_table=on \
            -boot_image any next \
            -append_partition 2 28732ac11ff8d211ba4b00a0c93ec93b "/mnt/iso_staging/grub_staging/esp.img" \
            -boot_image any appended_part_as=gpt \
            -boot_image any efi_path=--interval:appended_partition_2:all:: \
            -boot_image any emul_type=no_emulation \
            -boot_image any cat_path=/boot.catalog
    echo "[INFO] Verifying updated ISO boot catalog..."
    chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin xorriso \
            -indev "$CHROOT_NEW_ISO" -report_el_torito plain
    mv -f "/var/tmp/$(basename "$NEW_ISO")" "$NEW_ISO"
    umount -l /mnt/rootfs/mnt/base_iso_dir 2>/dev/null || true
    umount -l /mnt/rootfs/var/tmp 2>/dev/null || true
    umount -l /mnt/rootfs/workspace 2>/dev/null || true
    rm -rf /mnt/rootfs/mnt/iso_staging /mnt/rootfs/mnt/base_iso_dir
fi
rm -rf "$TEMP_GRUB_CFG" "$GRUB_STAGING"

echo "[INFO] Finalizing output ISO at $OUT_ISO..."
if [ "$ORIG_ISO" = "$OUT_ISO" ] && [ -f "$OUT_ISO" ]; then
    cp -f "$ORIG_ISO" "$BUILD_DIR/Tinexus-x86_64.iso.bak" 2>/dev/null || true
fi
mv -f "$NEW_ISO" "$OUT_ISO"
rm -f "$NEW_SQUASHFS"

echo "[INFO] Generating SHA256 checksum..."
sha256sum "$OUT_ISO" > "$OUT_ISO.sha256"

echo ""
echo "[SUCCESS] Successfully rebuilt Tinexus-x86_64.iso with all fixes!"
echo "[SUCCESS] ISO Path: $OUT_ISO"
echo "[SUCCESS] ISO Size: $(ls -lh "$OUT_ISO" | awk '{print $5}')"
echo "[SUCCESS] SHA256:   $(cat "$OUT_ISO.sha256")"
