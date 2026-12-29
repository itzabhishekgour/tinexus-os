#!/bin/sh
# Tinexus OS — Calamares post-installation chroot setup script
set -u

# 1. Clean live session artifacts and provision installed user's initial Tinexus config
TARGET_USER="$(awk -F: '$3 >= 1000 && $3 < 60000 && $1 != "nobody" {print $1; exit}' /etc/passwd)"
if [ -n "$TARGET_USER" ]; then
    TARGET_UID="$(id -u "$TARGET_USER")"
    TARGET_GID="$(id -g "$TARGET_USER")"
    TARGET_HOME="$(getent passwd "$TARGET_USER" | cut -d: -f6)"
    mkdir -p /etc/tinexus
    printf '%s\n' "$TARGET_USER" > /etc/tinexus/session-user
    chmod 0644 /etc/tinexus/session-user
    mkdir -p "$TARGET_HOME/.config/tinexus" "$TARGET_HOME/Pictures/Screenshots"
    if [ -f /etc/tinexus/settings.toml ] && [ ! -f "$TARGET_HOME/.config/tinexus/settings.toml" ]; then
        cp -f /etc/tinexus/settings.toml "$TARGET_HOME/.config/tinexus/settings.toml"
    fi
    rm -f "$TARGET_HOME/.config/tinexus/hardware.toml"
    chown -R "$TARGET_UID:$TARGET_GID" "$TARGET_HOME"
    # Guarantee the chosen installed user belongs to sudo and uses password authentication
    if ! id -nG "$TARGET_USER" | tr ' ' '\n' | grep -Fxq sudo; then
        usermod -aG sudo "$TARGET_USER"
    fi
    if [ "$TARGET_USER" != "tinexus" ]; then
        rm -f /var/lib/systemd/linger/tinexus
        rm -rf /home/tinexus
    fi
fi
# Always remove live-ISO passwordless sudo, ttyS0 serial autologin, and lock root on installed disks
rm -f /etc/sudoers.d/tinexus-live /etc/sudoers.d/tinexus
if [ -f /etc/sudoers.d/10-installer ]; then
    sed -i 's/NOPASSWD://g' /etc/sudoers.d/10-installer
    chmod 0440 /etc/sudoers.d/10-installer
fi
rm -f /etc/systemd/system/serial-getty@ttyS0.service.d/autologin.conf
rmdir /etc/systemd/system/serial-getty@ttyS0.service.d 2>/dev/null || true
passwd -l root >/dev/null 2>&1 || true
rm -f /usr/share/applications/tinexus-installer.desktop /home/*/Desktop/tinexus-installer.desktop /etc/skel/Desktop/tinexus-installer.desktop /home/*/Desktop/calamares.desktop /etc/skel/Desktop/calamares.desktop
rm -f /home/tinexus/.config/tinexus/dock.toml

# Strip any live-only tinexus-installer pin from existing user/skel dock configs (atomic write).
for dock_cfg in /home/*/.config/tinexus/dock.toml /etc/skel/.config/tinexus/dock.toml; do
    [ -f "$dock_cfg" ] || continue
    if grep -Eq 'tinexus-installer' "$dock_cfg" 2>/dev/null; then
        tmp_cfg="${dock_cfg}.tmp.$$"
        awk '
            function flush_block() {
                if (in_block && !drop_block) {
                    printf "%s", block
                }
                block = ""
                in_block = 0
                drop_block = 0
            }
            /^[[:space:]]*\[\[pinned\]\][[:space:]]*$/ {
                flush_block()
                in_block = 1
                block = $0 "\n"
                next
            }
            in_block {
                block = block $0 "\n"
                if ($0 ~ /^[[:space:]]*(app_id|exec)[[:space:]]*=.*tinexus-installer/) {
                    drop_block = 1
                }
                next
            }
            { print }
            END { flush_block() }
        ' "$dock_cfg" > "$tmp_cfg" && {
            chown --reference="$dock_cfg" "$tmp_cfg" 2>/dev/null || true
            chmod --reference="$dock_cfg" "$tmp_cfg" 2>/dev/null || true
            mv -f "$tmp_cfg" "$dock_cfg"
        } || rm -f "$tmp_cfg"
    fi
done

# 2. Ensure installed system boots cleanly to SDDM Wayland (graphical.target) and retires legacy seatd/session units
systemctl set-default graphical.target
systemctl disable seatd.service greetd.service tinexus-session.target tinexus-session-prep.service tinexus-comp.service tinexus-serviced.service tinexus-shell.service tinexus-dock.service getty@tty1.service 2>/dev/null || true
systemctl enable sddm.service tinexus-hardware-env.service NetworkManager.service power-profiles-daemon.service udisks2.service 2>/dev/null || true
if [ -f /usr/lib/systemd/system/sddm.service ]; then
    ln -sf /usr/lib/systemd/system/sddm.service /etc/systemd/system/display-manager.service
elif [ -f /lib/systemd/system/sddm.service ]; then
    ln -sf /lib/systemd/system/sddm.service /etc/systemd/system/display-manager.service
fi
mkdir -p /etc/X11 && echo '/usr/bin/sddm' > /etc/X11/default-display-manager

# 2.5. Ensure legacy network binaries hold no elevated file capabilities (NetworkManager only)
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

# 2.6. Restore native /usr/bin/bwrap on installed disks (live-ISO OverlayFS shim
# breaks Ubuntu's bwrap-userns-restrict AppArmor profile; see KI-003).
if command -v dpkg-divert >/dev/null 2>&1 \
   && dpkg-divert --list /usr/bin/bwrap 2>/dev/null | grep -Fq 'to /usr/bin/bwrap.real' \
   && [ -f /usr/bin/bwrap.real ] && [ -x /usr/bin/bwrap.real ] \
   && [ "$(od -An -tx1 -N4 /usr/bin/bwrap.real 2>/dev/null | tr -d ' \n')" = "7f454c46" ] \
   && [ -f /usr/bin/bwrap ] \
   && head -n 2 /usr/bin/bwrap 2>/dev/null | grep -q '^#!/bin/sh' \
   && grep -Fq 'Tinexus bubblewrap compatibility shim' /usr/bin/bwrap \
   && grep -Fq 'exec /usr/bin/bwrap.real "$@"' /usr/bin/bwrap; then
    dpkg-divert --local --no-rename --remove /usr/bin/bwrap && mv -f /usr/bin/bwrap.real /usr/bin/bwrap
fi

# 3. Preserve universal Intel DSP / SOF audio priority configuration
mkdir -p /etc/modprobe.d
printf 'options snd-intel-dspcfg dsp_driver=0\nsoftdep snd_hda_intel pre: snd_sof_pci_intel_cnl snd_sof_pci_intel_icl snd_sof_pci_intel_tgl snd_sof_pci_intel_mtl snd_sof_intel_hda_generic\nsoftdep snd_sof_intel_hda_generic pre: snd_soc_hdac_hda snd_soc_skl_hda_dsp\n' > /etc/modprobe.d/sof-priority.conf

# 4. Generate systemd machine-id if missing
systemd-machine-id-setup

# 5. Rebuild target initramfs (dracut runs BEFORE grubcfg + bootloader in settings.conf)
if ! command -v dracut >/dev/null 2>&1; then
    printf '[postinstall] ERROR: dracut is missing; cannot build target initramfs.\n' >&2
    exit 1
fi

dracut_found_kver=0
for kmod_dir in /lib/modules/*; do
    [ -d "$kmod_dir" ] || continue
    kver="${kmod_dir##*/}"
    initrd_path="/boot/initrd.img-${kver}"
    dracut_found_kver=1
    printf '[postinstall] Running dracut --force --no-hostonly --kver %s %s\n' "$kver" "$initrd_path"
    dracut_rc=0
    dracut_log="$(dracut --force --no-hostonly --kver "$kver" "$initrd_path" 2>&1)" || dracut_rc=$?
    if [ -n "$dracut_log" ]; then
        printf '%s\n' "$dracut_log"
        mkdir -p /var/log 2>/dev/null || true
        { printf '%s\n' "$dracut_log" >> /var/log/tinexus-postinstall.log; } 2>/dev/null || true
    fi
    if [ "$dracut_rc" -ne 0 ]; then
        printf '[postinstall] ERROR: dracut failed for kernel %s (exit %s).\n' "$kver" "$dracut_rc" >&2
        exit "$dracut_rc"
    fi
    if [ ! -s "$initrd_path" ]; then
        printf '[postinstall] ERROR: generated initrd %s is missing or empty.\n' "$initrd_path" >&2
        exit 1
    fi
done
if [ "$dracut_found_kver" -eq 0 ]; then
    printf '[postinstall] ERROR: no kernel modules directory found under /lib/modules.\n' >&2
    exit 1
fi
