#!/bin/bash
# Copyright (c) 2026 Abhishek Gour
# SPDX-License-Identifier: GPL-2.0-or-later
# ==============================================================================
# Tinexus Platform — Rebuild Initramfs with /sbin/init (systemd) Target
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=initramfs_module_closure.sh
source "$SCRIPT_DIR/initramfs_module_closure.sh"

PROJECT_DIR="${PROJECT_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
ORIG_ISO="${ORIG_ISO:-$BUILD_DIR/Tinexus-x86_64.iso}"
if mountpoint -q /mnt/rootfs/tmp 2>/dev/null; then
    WORK_DIR="/mnt/rootfs/tmp/initramfs_rebuild"
    CHROOT_WORK_DIR="/tmp/initramfs_rebuild"
else
    WORK_DIR="/mnt/workdisk/initramfs_rebuild"
    CHROOT_WORK_DIR=""
fi

[ -f "$BUILD_DIR/workdisk.img" ] || { echo "workdisk.img not found!"; exit 1; }
mkdir -p /mnt/workdisk
mountpoint -q /mnt/workdisk || mount -o loop "$BUILD_DIR/workdisk.img" /mnt/workdisk

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/extracted" "$WORK_DIR/isomnt_init"

echo "[INFO] Ensuring rootfs overlay mounts before staging firmware/modules..."
bash "$SCRIPT_DIR/ensure_mounts.sh" >/dev/null 2>&1 || true

echo "[INFO] Mounting original ISO to obtain base initramfs..."
mount -o loop,ro "$ORIG_ISO" "$WORK_DIR/isomnt_init"
cp -f "$WORK_DIR/isomnt_init/boot/initramfs.img" "$WORK_DIR/initramfs_orig.img"
umount "$WORK_DIR/isomnt_init"

CPIO_BIN="cpio"
if ! command -v cpio >/dev/null 2>&1; then
    if [ -x /mnt/rootfs/usr/bin/cpio ]; then
        CPIO_BIN="/mnt/rootfs/usr/bin/cpio"
    elif [ -n "$CHROOT_WORK_DIR" ] && [ -x /mnt/rootfs/usr/bin/busybox ]; then
        CPIO_BIN="busybox_chroot_cpio"
    fi
fi

run_cpio_extract() {
    local target_dir="$1"
    shift || true
    if [ "$CPIO_BIN" = "busybox_chroot_cpio" ]; then
        local rel="${target_dir#/mnt/rootfs}"
        chroot /mnt/rootfs /bin/sh -c "cd '$rel' && /usr/bin/busybox cpio -idmu $*"
    else
        (cd "$target_dir" && "$CPIO_BIN" -idmv "$@")
    fi
}

run_cpio_create() {
    local src_dir="$1"
    if [ "$CPIO_BIN" = "busybox_chroot_cpio" ]; then
        local rel="${src_dir#/mnt/rootfs}"
        chroot /mnt/rootfs /bin/sh -c "cd '$rel' && find . | /usr/bin/busybox cpio -o -H newc"
    else
        (cd "$src_dir" && find . | "$CPIO_BIN" -o -H newc)
    fi
}

echo "[INFO] Unpacking initramfs..."
cd "$WORK_DIR/extracted"
gzip -dc "$WORK_DIR/initramfs_orig.img" | run_cpio_extract "$WORK_DIR/extracted" 2>/dev/null

echo "[INFO] Verifying original /init script:"
grep -n "switch_root" init

echo "[INFO] Patching /init script using sed to target /sbin/init (systemd)..."
sed -i 's@log_step "STEP 11: ABOUT TO EXECUTE switch_root -c /dev/console /newroot /usr/bin/tinexus-serviced..."@mkdir -p /newroot/run/live/medium\n/bin/mount --move /mnt /newroot/run/live/medium 2>/dev/null || true\nlog_step "STEP 11: ABOUT TO EXECUTE switch_root into systemd init (/sbin/init)..."@g' init
sed -i 's@exec switch_root -c /dev/console /newroot /usr/bin/tinexus-serviced@exec switch_root -c /dev/console /newroot /sbin/init@g' init
# Guarantee /mnt -> /newroot/run/live/medium move is present even on newer base initramfs images
if ! grep -q "mount --move /mnt /newroot/run/live/medium" init; then
    sed -i 's@log_step "STEP 11:@mkdir -p /newroot/run/live/medium\n/bin/mount --move /mnt /newroot/run/live/medium 2>/dev/null || true\nlog_step "STEP 11:@g' init
fi
# Eliminate console log leaks & inject quiet/debug-gated logging + splash progress markers (pure POSIX awk/sed)
awk '
BEGIN { skipping = 0; }
/^# (Re-open stdin, stdout, stderr on \/dev\/console|Parse debug \/ shell break flags)/ {
    print "# Parse debug / shell break flags BEFORE binding any stdio to /dev/console"
    print "IS_DEBUG=0"
    print "CMDLINE=\"\""
    print "if [ -f /proc/cmdline ]; then"
    print "    CMDLINE=$(cat /proc/cmdline)"
    print "    case \"$CMDLINE\" in"
    print "        *tinexus.debug*|*rd.break*|*break*|*single*)"
    print "            IS_DEBUG=1"
    print "            ;;"
    print "    esac"
    print "fi"
    print ""
    print "mkdir -p /run/initramfs"
    print "if [ \"$IS_DEBUG\" = \"1\" ]; then"
    print "    if [ -c /dev/console ]; then"
    print "        exec </dev/console >/dev/console 2>&1"
    print "    fi"
    print "else"
    print "    exec >/run/initramfs/init.log 2>&1"
    print "    echo \"0 0 0 0\" > /proc/sys/kernel/printk 2>/dev/null || true"
    print "    printf '\''\\033[?25l\\033[?1c\\033[30;40m\\033[2J\\033[H'\'' > /dev/tty0 2>/dev/null || true"
    print "    printf '\''\\033[?25l\\033[?1c\\033[30;40m\\033[2J\\033[H'\'' > /dev/tty1 2>/dev/null || true"
    print "    printf '\''\\033[?25l\\033[?1c\\033[30;40m\\033[2J\\033[H'\'' > /dev/tty2 2>/dev/null || true"
    print "fi"
    print ""
    print "log_step() {"
    print "    echo \">>> [TINEXUS-STEP] $1\" >> /run/initramfs/init.log"
    print "    if [ \"$IS_DEBUG\" = \"1\" ]; then"
    print "        echo \">>> [TINEXUS-STEP] $1\""
    print "        echo \"<6>>>> [TINEXUS-STEP] $1\" > /dev/kmsg 2>/dev/null || true"
    print "    fi"
    print "}"
    print ""
    print "log_step \"STEP 1: Initramfs mounted /proc, /sys, /dev successfully.\""
    print "if [ \"$IS_DEBUG\" = \"1\" ]; then"
    print "    log_step \"DEBUG MODE ACTIVE (detected in cmdline: $CMDLINE)\""
    print "fi"
    print "echo 15 > /tmp/splash_progress 2>/dev/null || true"
    print ""
    print "# Start splash immediately at t ≈ 0s on simpledrm/efifb before hardware driver probing"
    print "if [ \"$IS_DEBUG\" != \"1\" ] && [ -x /bin/tinexus-splash ]; then"
    print "    /bin/tinexus-splash &"
    print "fi"
    skipping = 1
    next
}
skipping == 1 {
    if (/^log_step "STEP 2:/) {
        skipping = 0
        print $0
    }
    next
}
/^# Graphics modules loaded, start splash screen if present/ {
    skip_late = 1
    next
}
skip_late == 1 {
    if (/^fi$/) {
        skip_late = 0
    }
    next
}
{ print $0 }
' init > init.tmp && mv init.tmp init

# Strip any duplicate /dev/console or /dev/tty0 echoes and add splash progress milestones
sed -i '/echo ">>> \[TINEXUS-STEP\] \$1" > \/dev\/console/d' init
sed -i '/echo ">>> \[TINEXUS-STEP\] \$1" > \/dev\/tty0/d' init
sed -i 's@df -h /newroot > /dev/console 2>&1 || true@df -h /newroot >> /run/initramfs/init.log 2>\&1 || true@g' init
if ! grep -q "echo 40 > /tmp/splash_progress" init; then
    sed -i 's@log_step "STEP 4:@echo 40 > /tmp/splash_progress 2>/dev/null || true\nlog_step "STEP 4:@' init
    sed -i 's@log_step "STEP 6:@echo 70 > /tmp/splash_progress 2>/dev/null || true\nlog_step "STEP 6:@' init
    sed -i 's@log_step "STEP 11:@echo 95 > /tmp/splash_progress 2>/dev/null || true\nif [ "$IS_DEBUG" != "1" ]; then echo "0 0 0 0" > /proc/sys/kernel/printk 2>/dev/null || true; printf "\\033[?25l\\033[?1c\\033[30;40m\\033[2J\\033[H" > /dev/tty0 2>/dev/null || true; printf "\\033[?25l\\033[?1c\\033[30;40m\\033[2J\\033[H" > /dev/tty1 2>/dev/null || true; fi\nlog_step "STEP 11:@' init
fi

chmod 0755 init
grep -q "/bin/tinexus-splash &" init || { echo "[FATAL] /bin/tinexus-splash launch missing in init!"; exit 1; }
if [ -f "$PROJECT_DIR/build/bin/tinexus-splash" ]; then
    mkdir -p "$WORK_DIR/extracted/bin"
    cp -f "$PROJECT_DIR/build/bin/tinexus-splash" "$WORK_DIR/extracted/bin/tinexus-splash"
    chmod 0755 "$WORK_DIR/extracted/bin/tinexus-splash"
fi
    if [ -f "$PROJECT_DIR/build/bin/tinexus-splash" ]; then
        (chroot /mnt/rootfs ldd /workspace/build/bin/tinexus-splash 2>/dev/null || ldd "$PROJECT_DIR/build/bin/tinexus-splash" 2>/dev/null || true) | sed -n 's/.*=> \(.*\) (0x.*/\1/p' | while read -r lib; do
            src_lib="/mnt/rootfs$lib"
            [ -f "$src_lib" ] || src_lib="$lib"
            if [ -f "$src_lib" ]; then
                mkdir -p "$WORK_DIR/extracted$(dirname "$lib")"
                cp -Ln "$src_lib" "$WORK_DIR/extracted$lib" 2>/dev/null || cp -L "$src_lib" "$WORK_DIR/extracted$lib" 2>/dev/null || true
            fi
        done
        (chroot /mnt/rootfs ldd /workspace/build/bin/tinexus-splash 2>/dev/null || ldd "$PROJECT_DIR/build/bin/tinexus-splash" 2>/dev/null || true) | sed -n 's/^[[:space:]]*\(\/.*\) (0x.*/\1/p' | while read -r ld_loader; do
            src_ld="/mnt/rootfs$ld_loader"
            [ -f "$src_ld" ] || src_ld="$ld_loader"
            if [ -f "$src_ld" ]; then
                mkdir -p "$WORK_DIR/extracted$(dirname "$ld_loader")"
                cp -Ln "$src_ld" "$WORK_DIR/extracted$ld_loader" 2>/dev/null || cp -L "$src_ld" "$WORK_DIR/extracted$ld_loader" 2>/dev/null || true
            fi
        done
    fi
cp -f "$PROJECT_DIR/assets/logo/tinexus-logo.png" "$WORK_DIR/extracted/tinexus-logo.png"

echo "[INFO] Verifying patched /init script:"
grep -n -C 4 "switch_root" init

# Assert tinexus-serviced is NO LONGER target of switch_root and live medium move exists
if grep "switch_root" init | grep "tinexus-serviced" >/dev/null 2>&1; then
    echo "[FATAL] tinexus-serviced is still present in switch_root call!"
    exit 1
fi
grep -q "mount --move /mnt /newroot/run/live/medium" init || { echo "[FATAL] /newroot/run/live/medium move missing in init!"; exit 1; }

# Fast boot optimization: replace slow fixed sleeps and redundant chroot fork with bounded polling
sed -i 's/^sleep 2$/for _w in 1 2 3 4 5 6 7 8; do ls \/sys\/block\/sd* \/sys\/block\/nvme* \/sys\/block\/sr* \/sys\/block\/vd* >\/dev\/null 2>\&1 \&\& break; usleep 100000 2>\/dev\/null || sleep 1; done/' init
sed -i 's/^    sleep 1$/    usleep 200000 2>\/dev\/null || sleep 1/' init
sed -i '/^sleep 0\.5$/d' init
sed -i '/chroot_test=/d' init
sed -i '/df -h \/newroot/d' init

echo "[INFO] Staging full GPU firmware (Intel i915/xe, AMD amdgpu/radeon) into initramfs..."
FW_SRC_ROOT=""
if [ -d "/mnt/rootfs/lib/firmware" ]; then
    FW_SRC_ROOT="/mnt/rootfs/lib/firmware"
elif [ -d "/mnt/squashfs/lib/firmware" ]; then
    FW_SRC_ROOT="/mnt/squashfs/lib/firmware"
elif [ -d "/lib/firmware" ]; then
    FW_SRC_ROOT="/lib/firmware"
fi

if [ -n "$FW_SRC_ROOT" ]; then
    for fw_dir in i915 xe amdgpu radeon; do
        if [ -d "$FW_SRC_ROOT/$fw_dir" ]; then
            mkdir -p "$WORK_DIR/extracted/lib/firmware/$fw_dir"
            cp -rL "$FW_SRC_ROOT/$fw_dir/." "$WORK_DIR/extracted/lib/firmware/$fw_dir/" 2>/dev/null || cp -a "$FW_SRC_ROOT/$fw_dir/." "$WORK_DIR/extracted/lib/firmware/$fw_dir/"
        fi
    done

    # Decompress .zst firmware blobs to raw .bin inside initramfs so early kernel
    # request_firmware() succeeds universally (initramfs itself is gzip-9 packed below).
    if command -v zstd >/dev/null 2>&1; then
        find "$WORK_DIR/extracted/lib/firmware" -type f -name "*.zst" -exec zstd -d -f --rm {} + 2>/dev/null || true
    elif [ -n "$CHROOT_WORK_DIR" ] && [ -x "/mnt/rootfs/usr/bin/zstd" ]; then
        chroot /mnt/rootfs /usr/bin/find "$CHROOT_WORK_DIR/extracted/lib/firmware" -type f -name "*.zst" -exec /usr/bin/zstd -d -f --rm {} + 2>/dev/null || true
    elif [ -x "/mnt/rootfs/usr/bin/python3" ]; then
        chroot /mnt/rootfs /usr/bin/python3 -c "
import ctypes, os
z = ctypes.CDLL('libzstd.so.1')
dctx = z.ZSTD_createDCtx()
z.ZSTD_decompressDCtx.restype = ctypes.c_size_t
out = (ctypes.c_char * (32 * 1024 * 1024))()
root = '$CHROOT_WORK_DIR/extracted/lib/firmware' if '$CHROOT_WORK_DIR' else ''
if root and os.path.isdir(root):
    for dp, _, fns in os.walk(root):
        for fn in fns:
            if fn.endswith('.zst'):
                p = os.path.join(dp, fn)
                raw = open(p, 'rb').read()
                n = z.ZSTD_decompressDCtx(dctx, out, len(out), raw, len(raw))
                if n > 0 and n < len(out):
                    open(p[:-4], 'wb').write(out[:n])
                    os.remove(p)
" 2>/dev/null || true
    fi

    # Stage matching GPU kernel modules and full transitive modules.dep closures
    MOD_SRC_BASE=""
    if [ -d "/mnt/rootfs/lib/modules" ]; then
        MOD_SRC_BASE="/mnt/rootfs/lib/modules"
    elif [ -d "/mnt/squashfs/lib/modules" ]; then
        MOD_SRC_BASE="/mnt/squashfs/lib/modules"
    fi
    if [ -n "$MOD_SRC_BASE" ]; then
        KVER_DIR="$(ls -1 "$MOD_SRC_BASE" 2>/dev/null | head -n 1)"
        if [ -n "$KVER_DIR" ] && [ -d "$MOD_SRC_BASE/$KVER_DIR" ] && [ -f "$MOD_SRC_BASE/$KVER_DIR/modules.dep" ]; then
            declare -a PRESERVE_AND_USB_ROOTS=(usbnet cdc_ether cdc_ncm cdc_eem rndis_host ipheth)
            if [ -d "$WORK_DIR/extracted/lib/modules/$KVER_DIR" ]; then
                for ko_file in "$WORK_DIR/extracted/lib/modules/$KVER_DIR"/*.ko; do
                    [ -f "$ko_file" ] || continue
                    PRESERVE_AND_USB_ROOTS+=("$(basename "$ko_file" .ko)")
                done
            fi
            GPU_TOPLEVEL_MODULES=(i915 xe amdgpu radeon virtio_dma_buf virtio-gpu bochs)
            ZSTD_CHROOT=""
            [ -d "/mnt/rootfs/usr/bin" ] && ZSTD_CHROOT="/mnt/rootfs"
            stage_modules_from_closure "$MOD_SRC_BASE/$KVER_DIR" "$WORK_DIR/extracted" "$KVER_DIR" "$ZSTD_CHROOT" "" "${PRESERVE_AND_USB_ROOTS[@]}"
            stage_modules_from_closure "$MOD_SRC_BASE/$KVER_DIR" "$WORK_DIR/extracted" "$KVER_DIR" "$ZSTD_CHROOT" "$WORK_DIR/extracted/etc/gpu-modules.order" "${GPU_TOPLEVEL_MODULES[@]}"
            if command -v depmod >/dev/null 2>&1; then
                depmod -b "$WORK_DIR/extracted" "$KVER_DIR" 2>/dev/null || true
            elif [ -n "$CHROOT_WORK_DIR" ]; then
                chroot /mnt/rootfs depmod -b "$CHROOT_WORK_DIR/extracted" "$KVER_DIR" 2>/dev/null || true
            fi
        fi
    fi

    # Update /init graphics loading section to consume /etc/gpu-modules.order cleanly
    awk '
    BEGIN { in_gpu = 0; replaced = 0 }
    /^# 3\. Graphics display drivers/ {
        print "# 3. Graphics display drivers (dependency-ordered closure from /etc/gpu-modules.order)"
        print "if [ -f /etc/gpu-modules.order ]; then"
        print "    while IFS= read -r m || [ -n \"$m\" ]; do"
        print "        [ -n \"$m\" ] || continue"
        print "        load_mod \"$m\" || true"
        print "    done < /etc/gpu-modules.order"
        print "else"
        print "    for m in i915 xe amdgpu radeon virtio_dma_buf virtio-gpu bochs; do"
        print "        load_mod \"$m\" || true"
        print "    done"
        print "fi"
        in_gpu = 1
        replaced = 1
        next
    }
    in_gpu == 1 {
        if (/^done$/) {
            in_gpu = 0
        }
        next
    }
    { print $0 }
    ' init > init.gpu.tmp && mv init.gpu.tmp init
    chmod 0755 init

    echo "[INFO] Verifying Alder Lake & AMD GPU firmware staged in initramfs:"
    ls -lh "$WORK_DIR/extracted/lib/firmware/i915/adlp_guc_70.bin" "$WORK_DIR/extracted/lib/firmware/i915/adlp_dmc.bin"
    echo "[INFO] Staged firmware counts: i915=$(ls -1 "$WORK_DIR/extracted/lib/firmware/i915" 2>/dev/null | wc -l), amdgpu=$(ls -1 "$WORK_DIR/extracted/lib/firmware/amdgpu" 2>/dev/null | wc -l), xe=$(ls -1 "$WORK_DIR/extracted/lib/firmware/xe" 2>/dev/null | wc -l), radeon=$(ls -1 "$WORK_DIR/extracted/lib/firmware/radeon" 2>/dev/null | wc -l)"
else
    echo "[WARN] Could not locate rootfs /lib/firmware directory; initramfs firmware unchanged!" >&2
fi

echo "[INFO] Repacking updated initramfs..."
mkdir -p "$BUILD_DIR/kernel"
OUTPUT_INITRAMFS="$BUILD_DIR/kernel/initramfs.img"
rm -f "$OUTPUT_INITRAMFS"
run_cpio_create "$WORK_DIR/extracted" 2>/dev/null | gzip -6 > "$OUTPUT_INITRAMFS"

echo "[SUCCESS] New initramfs generated at $OUTPUT_INITRAMFS:"
ls -lh "$OUTPUT_INITRAMFS"

# Verify the new initramfs
echo "[INFO] Verifying newly generated initramfs content..."
mkdir -p "$WORK_DIR/verify"
gzip -dc "$OUTPUT_INITRAMFS" | run_cpio_extract "$WORK_DIR/verify" init 2>/dev/null
grep -n -C 3 "switch_root" "$WORK_DIR/verify/init"

cd "$PROJECT_DIR"
rm -rf "$WORK_DIR"
echo "[SUCCESS] Initramfs rebuild & verification complete."
