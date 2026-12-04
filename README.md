# Tinexus OS (Aura)

> **An Ubuntu-based Linux Distribution featuring a custom C++20 / wlroots Wayland Compositor (`tinexus-comp`) and a native Qt 6 / QML Desktop Environment (`JellyFluid`).**

```
"Everything starts with simplicity."
```

---

## 🌟 Overview

**Tinexus OS ("Aura")** is an Ubuntu-based Linux desktop distribution (`ID_LIKE=ubuntu`) built around a custom-engineered Wayland stack:

- **Base Operating System**: Ubuntu (`resolute` minbase) with `systemd` (PID 1), `udev`, `seatd`, `NetworkManager`, `BlueZ`, `PipeWire` / `WirePlumber`, `UPower`, `Polkit`, `GNOME Keyring`, `udisks2` / `udiskie`, `dpkg` / `apt`, and the `Calamares` system installer.
- **Custom Wayland Compositor (`tinexus-comp`)**: Written in C++20 on top of `wlroots-0.19` (`wlr_scene`, `xdg_shell`, `wlr_layer_shell_v1`, `wlr_session_lock_v1`, `wlr_screencopy_v1`, `wlr_linux_dmabuf_v1`, `libinput`, and `XWayland`).
- **Native Qt 6 / QML Desktop Environment (`JellyFluid`)**: Layer-shell top bar & control center (`tinexus-shell`), floating application dock (`tinexus-dock`), `Ctrl+K` command palette (`tinexus-launcher`), PAM lock screen (`tinexus-lock`), Polkit agent (`tinexus-polkit-agent`), and first-party desktop apps.

---

## 🚦 Component Architecture & Status

| Component | Tech Stack | Role |
|---|---|---|
| **Wayland Compositor (`tinexus-comp`)** | C++20 + `wlroots-0.19` + `libinput` | DRM/KMS & Wayland compositor, SSD/CSD framing, workspaces, animations, gestures, single `Super` tap App Grid & XWayland |
| **Desktop Shell (`tinexus-shell`)** | C++20 + Qt 6 / QML + `LayerShellQt` | Top bar, Aura notch/capsule, calendar, quick settings, cylindrical Stage & 2-row App Grid Overview (`Super`), brightness/audio/Wi-Fi flyouts |
| **Application Dock (`tinexus-dock`)** | C++20 + Qt 6 / QML + `wlr-foreign-toplevel` | Magnification dock, running window tracking, stacks, drag-and-drop, trash |
| **Command Palette (`tinexus-launcher`)** | C++20 + Qt 6 / QML + `LayerShellQt` | `Ctrl+K` fuzzy launcher, calculator, settings/file search, web fallback |
| **Clipboard Daemon (`tinexus-clipd`)** | C++20 + `wlr-data-control-v1` + `sd-bus` | `Super+V` clipboard history popover, persistence across app exit & bounded `io.tinexus.shell.Clipboard` history |
| **Lock Screen (`tinexus-lock`)** | C++20 + Qt 6 / QML + `libpam` | Layer-shell overlay lock screen using real `pam_unix.so` authentication (`@include common-auth`) |
| **Polkit Agent (`tinexus-polkit-agent`)** | C++20 + Qt 6 / QML + `PolkitQt6` | Native Wayland PolicyKit authentication prompt |
| **Session & Watchdog (`tinexus-session`, `tinexus-serviced`)** | C++20 + `sd-bus` | Launches PipeWire/WirePlumber, portals, keyring, desktop components, heartbeat & power-profile shims |
| **Search & Indexer (`tinexus-searchd`)** | C++20 + SQLite + IPC | `.desktop` indexing, frecency ranking pipeline, calculator & system providers |
| **Settings (`tinexus-settings`, `tinexus-settings-ui`)** | C++20 + Qt 6 / QML + TOML | Display, audio, NetworkManager Wi-Fi, Bluetooth, personalization, users (`useradd`), power profiles |
| **File Manager (`tinexus-files`)** | C++20 + Qt 6 / QML | Directory browser, async file operations, conflict resolution, USB eject, trash, tags, thumbnails |
| **System Monitor (`tinexus-monitor`)** | C++20 + Qt 6 / QML | `/proc` CPU/RAM/disk/network/GPU telemetry, process tree, signal controls |
| **Terminal (`tinexus-terminal`)** | C++20 + Qt 6 / QML + `libvterm` | Native PTY (`posix_openpt`/`fork`/`execvp`) terminal emulator |
| **First-Party Utilities** | C++20 + Qt 6 / QML | `tinexus-about`, `tinexus-calc`, `tinexus-edit`, `tinexus-photos`, `tinexus-wallpaper`, `tinexus-notifications`, `tinexus-screenshot`, `tinexus-splash` |
| **Crypto Guard (`tinexus-guard`)** | C++20 + OpenSSL | Ed25519 signature generation/verification and SHA-256 hashing |

```
Tinexus OS ("Aura") Stack
┌────────────────────────────────────────────────────────────────────────┐
│              JellyFluid Desktop Environment (Qt 6 / QML)               │
│  [tinexus-shell] [tinexus-dock] [tinexus-launcher] [tinexus-lock]      │
│  [tinexus-files] [tinexus-settings-ui] [tinexus-monitor] [terminal]    │
└───────────────────────────────────┬────────────────────────────────────┘
                                    │ D-Bus (io.tinexus.shell.*) / LayerShellQt
┌───────────────────────────────────▼────────────────────────────────────┐
│        Session & Core Daemons (C++20 under systemd user/system)        │
│  [tinexus-serviced] [tinexus-session] [tinexus-searchd] [settings]     │
│  [tinexus-clipd] [tinexus-notifications] [PipeWire] [Portals] [Polkit] │
└───────────────────────────────────┬────────────────────────────────────┘
                                    │ Wayland / wlroots-0.19
┌───────────────────────────────────▼────────────────────────────────────┐
│               tinexus-comp (C++20 / wlroots Compositor)                │
├────────────────────────────────────────────────────────────────────────┤
│  Ubuntu Linux Base (systemd PID 1, udev, seatd, NetworkManager, Mesa)  │
│                       Linux Kernel & DRM/KMS                           │
└────────────────────────────────────────────────────────────────────────┘
```

---

## 💿 Live & Installable Hybrid ISO

Tinexus OS ships as a BIOS + UEFI hybrid bootable ISO built on Ubuntu (`resolute`) with an OverlayFS live rootfs, `tinexus-splash` early framebuffer boot screen, and `Calamares` bare-metal installer:

- **Boot Support**: Dual **UEFI (x86_64)** + **Legacy BIOS (El Torito / Hybrid MBR)**
- **Live ISO Credentials**: Username `tinexus` / Password `tinexus` (pre-configured for live session & `tinexus-lock`)
- **Hardware Support**: Intel/AMD/VirtIO DRM/KMS, SOF/HDA audio, MediaTek/Intel/Realtek Wi-Fi firmware, USB/NVMe storage
- **Build Scripts**:
  - `tools/build_release_iso.sh` — Full reproducible from-scratch Ubuntu minbase + Tinexus `.deb` ISO builder
  - `tools/package_tinexus_debs.sh` — Builds `tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, and `tinexus-apps` `.deb` packages
  - `tools/update_system_iso.sh` — Fast incremental ISO updater for local iteration

```bash
# Build the hybrid ISO from scratch (on Linux host with debootstrap & xorriso)
sudo bash tools/build_release_iso.sh

# Boot in QEMU
qemu-system-x86_64 -enable-kvm -m 4G -cdrom build/Tinexus-x86_64.iso -boot d -vga virtio
```

---

## 🛠️ Building From Source

### Prerequisites (Ubuntu / Debian)
```bash
sudo apt update && sudo apt install -y \
    build-essential cmake ninja-build pkg-config git \
    libwlroots-0.19-dev libwayland-dev wayland-protocols \
    libdrm-dev libvulkan-dev libgbm-dev libegl-dev libgles2-mesa-dev \
    libpixman-1-dev libxkbcommon-dev libinput-dev libpam0g-dev \
    libsystemd-dev libsqlite3-dev libssl-dev libvterm-dev \
    qt6-base-dev qt6-declarative-dev qt6-wayland-dev qt6-svg-dev \
    liblayershellqtinterface-dev libpolkit-qt6-1-dev \
    xorriso squashfs-tools grub-efi-amd64-bin grub-pc-bin dosfstools mtools
```

### Build & Test
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

---

## 🤝 Contributing & Security

- Read [`CONTRIBUTING.md`](CONTRIBUTING.md) and [`AGENTS.md`](AGENTS.md) before opening a PR at [`https://github.com/itzabhishekgour/TinexusShell`](https://github.com/itzabhishekgour/TinexusShell).
- Report security issues privately via [`SECURITY.md`](SECURITY.md).

---

## 📜 License

Tinexus OS uses a **per-component license split**:
- Core platform components, compositor, daemons & applications: **GPL-2.0-or-later** ([LICENSE-GPL-2.0](LICENSE-GPL-2.0))
- SDK, shared libraries, and Tinexus-authored protocols: **Apache-2.0** ([LICENSE-Apache-2.0](LICENSE-Apache-2.0))
- Third-party Ubuntu packages, protocol XMLs, and fonts retain their upstream licenses.

See [LICENSE](LICENSE) for the exact directory-to-license mapping.
