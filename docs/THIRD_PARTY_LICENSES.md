# Tinexus Platform -- Third-Party Software, Licensing & Compliance Audit

> **Document:** `docs/THIRD_PARTY_LICENSES.md`  
> **Scope:** Complete repository (`CMakeLists.txt`, `src/`, `protocols/`, `sdk/`, `assets/`, `data/`, `tools/`) and ISO distribution (`tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh`, `tools/package_tinexus_debs.sh`)  
> **Status:** `[CURRENT]`  
> **Zero-Notice Reminder:** Preserve upstream copyright notices and corresponding source obligations whenever redistributing compiled binaries, `.deb` packages, or `Tinexus-x86_64.iso`.

---

## Table of Contents

1. [Executive Compliance Verdict](#1-executive-compliance-verdict)
2. [What Tinexus MUST Keep Open Source vs. What Can Differ](#2-what-tinexus-must-keep-open-source-vs-what-can-differ)
3. [License Compatibility Matrix (Core vs. Dependencies)](#3-license-compatibility-matrix-core-vs-dependencies)
4. [Open-Source vs. Binary Redistributable Audit](#4-open-source-vs-binary-redistributable-audit)
5. [Component-by-Component Third-Party Inventory](#5-component-by-component-third-party-inventory)
   - [5.1 Linux Kernel, Bootloader & Firmware](#51-linux-kernel-bootloader--firmware)
   - [5.2 Base Operating System Userland (Ubuntu Resolute)](#52-base-operating-system-userland-ubuntu-resolute)
   - [5.3 Wayland Compositor, Display, Input & Graphics Stack](#53-wayland-compositor-display-input--graphics-stack)
   - [5.4 Desktop UI Frameworks, QML Modules & Wayland Integration](#54-desktop-ui-frameworks-qml-modules--wayland-integration)
   - [5.5 Core System Libraries & Security Tooling](#55-core-system-libraries--security-tooling)
   - [5.6 Vendored Headers & FetchContent Dependencies](#56-vendored-headers--fetchcontent-dependencies)
   - [5.7 Vendored & Adopted Wayland Protocol Specifications](#57-vendored--adopted-wayland-protocol-specifications)
   - [5.8 Display Manager, Installer, Sandboxing & Session Services](#58-display-manager-installer-sandboxing--session-services)
   - [5.9 Audio, Networking, Storage & Peripheral Daemons](#59-audio-networking-storage--peripheral-daemons)
   - [5.10 Fonts, Icons & Desktop Bundled Applications](#510-fonts-icons--desktop-bundled-applications)
   - [5.11 Optional Multimedia Codecs & Planned Future Scope (Flatpak)](#511-optional-multimedia-codecs--planned-future-scope-flatpak)
6. [Detected Compliance Gaps & Required Action Items](#6-detected-compliance-gaps--required-action-items)
7. [ISO & APT Redistribution Checklist](#7-iso--apt-redistribution-checklist)

---

## 1. Executive Compliance Verdict

Based on an exact inspection of root `LICENSE`, `CMakeLists.txt`, `src/*/CMakeLists.txt`, `sdk/`, `protocols/`, `assets/`, and ISO build scripts:

1. **No blocking GPL/Apache license conflict in the current codebase:**
   - Tinexus core platform binaries and desktop applications are licensed under `GPL-2.0-or-later` (NOT `GPL-2.0-only`).
   - Because of the **`or-later`** clause, Tinexus code can be legally combined and distributed with **GPL-3.0 / LGPL-3.0** libraries (`Qt 6`, `LayerShellQt`, `PolkitQt6`, `Calamares`, `GRUB2`, `7zip`) AND **Apache-2.0** libraries (`OpenSSL 3.x`, `tinexus-common`, `tinexus-sdk`) by exercising the GPLv3-compatibility path when combined binaries are distributed.
2. **Closed-source vs. open-source breakdown:**
   - All compiled Tinexus source code, linked C/C++/Qt libraries, fonts, icons, and userland daemons are **Open Source** (copyleft or permissive).
   - The **only non-source binary components** shipped in the bootable ISO are hardware firmware blobs in **`linux-firmware`** (for example Intel graphics GuC/HuC/DMC, SOF DSP topologies, MediaTek/Realtek wireless firmware) and optional **`shim-signed`** UEFI bootloader signatures. These are legally redistributable binary firmware/signed binaries under upstream vendor firmware licenses, not open-source libraries linked into Tinexus C++ code.
3. **Mandatory redistribution duties for public ISO / APT releases:**
   - If you publish `Tinexus-x86_64.iso` or serve binaries via `apt.tinexus.in` (planned, not hosted yet), you **MUST** also publish or offer the **Complete Corresponding Source** for all GPL/LGPL binaries you ship (both Tinexus code AND Ubuntu/Linux/GRUB2/Calamares source packages included on the ISO) and preserve upstream copyright notices.

---

## 2. What Tinexus MUST Keep Open Source vs. What Can Differ

| Layer / Component | License | Must Remain Open Source? | Technical & Legal Reason |
|---|---|---|---|
| **Linux Kernel (`vmlinuz`, `/lib/modules`)** | `GPL-2.0-only` | **Yes (Mandatory)** | Any kernel code or modified kernel modules distributed on the ISO or via updates must have source provided under GPLv2. |
| **Tinexus Compositor (`src/comp/`)** | `GPL-2.0-or-later` | **Yes (Mandatory)** | Declared `GPL-2.0-or-later`; dynamically links `wayland-server`, `wlroots` (MIT), `libinput` (MIT), `libsystemd` (`LGPL-2.1-or-later`). Keeping `src/comp/` open-source is legally binding under Tinexus's own license and userland distribution terms. |
| **Core Daemons (`serviced`, `searchd`, `session`, `settings`, `notifications`, `clipd`, `wallpaper`, `guard`, `screenshot`, `splash`)** | `GPL-2.0-or-later` | **Yes (Mandatory)** | Licensed `GPL-2.0-or-later`; `tinexus-guard` links `OpenSSL` (`Apache-2.0`) and links statically into `tinexus-serviced` and `tinexus-settings-ui`. Combined binaries follow GPLv3-compatible redistribution rules (`or-later`). |
| **Desktop Shell & UI Apps (`shell`, `dock`, `launcher`, `lock`, `settings-ui`, `about`, `files`, `terminal`, `monitor`, `editor`, `photos`, `calc`, `polkit-agent`, `screencast-chooser`)** | `GPL-2.0-or-later` | **Yes (Mandatory)** | Dynamically link **Qt 6** (`LGPL-3.0-only` / `GPL-3.0-only`), **LayerShellQt** (`LGPL-3.0-only` / BSD-3-Clause), and **PolkitQt6-1** (`LGPL-2.1-or-later`). `tinexus-terminal` also links **libvterm** (`MIT`, statically if via `FetchContent`). Combined binaries MUST include/offer full corresponding source. |
| **Packaging, Calamares Modules, `bwrap` Shim & ISO Scripts (`tools/`, `data/`)** | `GPL-2.0-or-later` / `GPL-3.0-or-later` (Calamares interaction) | **Yes (Mandatory)** | Calamares runtime modules (`GPL-3.0-or-later`), GRUB themes/configs, `postinstall.sh`, `tinexus-installer`, and `tinexus-bwrap-shim` are distributed in the OS image and packaged alongside copyleft components. |
| **Base Ubuntu Userland, GRUB2, systemd, SDDM, Firefox, VLC** | Mixed (`GPL-2.0`, `GPL-3.0`, `LGPL-2.1+`, `MPL-2.0`) | **Yes (Corresponding Source Offer)** | When redistributing these unmodified or configured packages inside `Tinexus-x86_64.iso`, GPLv2/GPLv3 Section 3/6 require either hosting the matching Ubuntu/Mozilla source tarballs alongside your mirror or providing a valid 3-year written source offer. |
| **`src/common/`, `src/indexer/`, `sdk/`, Tinexus XML protocols (`tinexus-*-v1.xml`)** | `Apache-2.0` | Permissive (`Apache-2.0`, can stay open; allows permissive commercial third-party linking) | Permissively licensed intentionally so external developers and commercial/proprietary apps/plugins can link `libtinexus-sdk.so` or implement `tinexus-*-v1.xml` protocols. **Caution:** Do not introduce `GPL` headers inside `src/common/` or `sdk/`. |
| **Future Third-Party Plugins (`sdk/`) & Future Flatpak Store Apps (`tinexus-store`)** | Any license (MIT, Apache-2.0, GPL, or proprietary) | **No (Can be closed-source or any license)** | Third-party plugins run in isolated child processes over Unix socket JSON-RPC using `Apache-2.0` SDK headers (`docs/15_PLUGIN_SDK.md`); Flatpak applications run as independent sandboxed processes communicating over D-Bus/XDG Portals/Wayland (POSIX process boundary = FSF "aggregate", not derivative link). |

---

## 3. License Compatibility Matrix (Core vs. Dependencies)

Why the **`-or-later`** in `GPL-2.0-or-later` is non-negotiable for Tinexus:

| Dependency License | Example in Tinexus | Compatible with `GPL-2.0-only`? | Compatible with `GPL-2.0-or-later` (upgraded to GPLv3 at link time)? | Verdict for Tinexus |
|---|---|---|---|---|
| `MIT` / `BSD-2-Clause` / `BSD-3-Clause` / `ISC` / `Zlib` | `wlroots`, `libwayland`, `libdrm`, `libxkbcommon`, `libinput`, `libvterm`, `stb_image.h` | Yes | Yes | Clean |
| `Apache-2.0` | `OpenSSL 3.x` (`src/guard`), `src/common`, `src/sdk`, `libcurl` | **NO (Patent clause conflict)** | **Yes** | **Safe because Tinexus uses `GPL-2.0-or-later`** |
| `LGPL-2.1-or-later` | `libsystemd`, `libudev`, `PipeWire` client libs, `PolkitQt6`, `Polkit`, future `libflatpak` | Yes | Yes | Clean |
| `LGPL-3.0-only` / `GPL-3.0-only` | `Qt 6` (Core/Gui/Quick/Qml/WaylandClient/Widgets/Svg/DBus), `LayerShellQt` | **NO (GPLv2-only cannot combine with GPLv3)** | **Yes** | **Safe because Tinexus uses `GPL-2.0-or-later`** |
| `GPL-3.0-or-later` | `GRUB2`, `Calamares`, `GNU Coreutils`, `bash`, `binutils` | **NO (if linked)** / Aggregate only on disk | **Yes** | Safe (`GRUB2`/`Calamares` run as separate processes) |
| `MPL-2.0` | `Mozilla Firefox` (APT package from `packages.mozilla.org`) | **NO** | **Yes** | Runs as separate browser process; no linking with Tinexus C++ binaries |
| `SIL OFL 1.1` | `Inter` font, `JetBrains Mono`, `DejaVu` (Bitstream/Arepo), `Liberation` | Aggregate font file | Aggregate font file | Safe (must NOT rename reserved font names cleanly unless modified under OFL; retain `LICENSE.txt`; do not sell font files standalone) |

---

## 4. Open-Source vs. Binary Redistributable Audit

- **Tinexus Repository Code (`src/`, `sdk/`, `protocols/`, `tools/`, `tests/`):** 100% open source (`GPL-2.0-or-later` + `Apache-2.0`), with vendored Public Domain / MIT headers (`stb_image.h`, `stb_truetype.h`) and MIT / HPND / LGPL-2.1-or-later Wayland XML specifications (`xdg-shell.xml`, `wlr-*.xml`, `org-kde-kwin-blur.xml`).
- **Build & Runtime Dependencies:** 100% open source (`wlroots`, `Qt 6`, `LayerShellQt`, `PolkitQt6`, `Mesa`, `Vulkan-Loader`, `OpenSSL`, `SQLite3`, `libvterm`, `Linux-PAM`, `systemd`, `PipeWire`, `BlueZ`, `NetworkManager`, `SDDM`, `Calamares`).
- **Binary-Only Upstream Packages in `Tinexus-x86_64.iso`:**
  1. `linux-firmware` / `firmware-sof-signed` (Intel i915 GuC/HuC/DMC, SOF audio firmware, MediaTek/Realtek Wi-Fi firmware) -- redistributable non-free hardware microcode permitted by hardware vendors for Linux redistribution. Note: Ubuntu ships `linux-firmware` under `restricted`/upstream vendor firmware licenses (`WHENCE` file in `/usr/share/doc/linux-firmware/`). Must NOT be claimed as "GPL source code"; source tarballs in Ubuntu contain the binary blobs + vendor licenses.
  2. `shim-signed` -- Microsoft-signed UEFI first-stage shim binary wrapping `shim` (`BSD-2-Clause` source).

---

## 5. Component-by-Component Third-Party Inventory

### 5.1 Linux Kernel, Bootloader & Firmware

| Component / Package | Where Referenced | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **Linux Kernel (`vmlinuz`, modules)** | `tools/build_release_iso.sh`, kernel hardware interfaces (`drm`, `evdev`, `fb`) | OS kernel providing DRM/KMS display modesetting, input (`evdev`), namespaces, seccomp, audio (`ALSA`/`SOF`), and filesystem drivers. | `GPL-2.0-only` (with Linux-syscall-note) | Binary kernel image + `.ko` modules on ISO / installed disk | Must provide/mirror exact matching kernel source for `KVER` shipped on the ISO. User-space daemons calling syscalls are exempt via syscall exception. |
| **GRUB2 (`grub-efi-amd64-bin`, `grub-pc-bin`, `grub-efi-amd64-signed`)** | `tools/build_release_iso.sh`, `data/grub/themes/tinexus/theme.txt`, `data/calamares/modules/bootloader.conf` | Hybrid BIOS + UEFI bootloader and graphical boot menu for Live ISO and installed drives. | `GPL-3.0-or-later` | Bootloader binaries + theme config | Separate boot binary (aggregate on ISO). Must retain GRUB copyright notices & include GRUB source in ISO source offer. |
| **`shim-signed`** | `tools/build_release_iso.sh` | UEFI Secure Boot chainloader allowing signed boot execution alongside other OS boot entries (`os-prober`). | `BSD-2-Clause` (source) + signed binary distribution | EFI executable (`BOOTX64.EFI`) | Keep upstream attribution & Secure Boot notice; source belongs to upstream `shim`. |
| **`linux-firmware` & `firmware-sof-signed`** | `tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh` | Required GPU microcode (Intel i915 GuC/HuC/DMC, AMD GPU), Wi-Fi firmware (`mt7921`, `iwlwifi`, `rtw88`, `rtw89`), and Sound Open Firmware DSP audio topologies. | Redistributable Vendor Binary Firmware Licenses (`WHENCE`) + `BSD-3-Clause` (SOF portions) | `/lib/firmware/*` inside initramfs and squashfs rootfs | Must retain `/usr/share/doc/linux-firmware/copyright` and `WHENCE`; do not alter firmware binaries or claim as Tinexus intellectual property. |
| **`initramfs-tools`, `cpio`, `gzip`, `zstd`, `xz-utils`, `squashfs-tools`, `xorriso`** | `tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh` | Initramfs generation, SquashFS live root filesystem compression, and hybrid El Torito/EFI ISO mastering. | `GPL-2.0+` (`squashfs-tools`, `gzip`, `initramfs-tools`), `GPL-3.0+` (`cpio`, `xorriso`), `BSD-3-Clause` (`zstd`), `0BSD`/`Public Domain` (`xz`) | Build-time tools + SquashFS image runtime | Build tools follow Ubuntu redistribution obligations when included inside ISO (Calamares runtime `squashfs-tools`, etc.). |

### 5.2 Base Operating System Userland (Ubuntu Resolute)

| Component / Package | Where Referenced | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **Ubuntu Base Userland (`resolute` minbase via `debootstrap`)** | `tools/build_release_iso.sh`, `docs/10b_GLIBC_BASELINE.md` | Provides tested GNU/Linux core libraries (`glibc 2.43`, `libstdc++`, `coreutils`, `bash`, `apt`, `dpkg`), hardware enablement, and APT package ecosystem. | Mixed (`GPL-2.0+`, `GPL-3.0+`, `LGPL-2.1+`, `MIT`, `BSD`, `Apache-2.0`) | Base rootfs (`squashfs`) & `tinexus-*.deb` runtime base | **Open Source / Source Offer Mandatory:** Keep `/usr/share/doc/*/copyright` intact and provide source access/mirror for redistributable Ubuntu GPL/LGPL packages. **Canonical Trademark Rule:** May state "Based on Ubuntu" factually; must remove Ubuntu branding/trademarks from Tinexus OS identity. |
| **`glibc`, `libstdc++`, `libcap2-bin`, `procps`, `locales`, `busybox`, `sudo`** | `docs/10b_GLIBC_BASELINE.md`, `tools/build_release_iso.sh` | Standard C/C++ runtime ABI (`libc.so.6`), privilege elevation (`sudo`), process inspection (`pkill`), and base POSIX utilities. | `LGPL-2.1-or-later` (`glibc`), `GPL-3.0-or-later` + GCC Runtime Exception (`libstdc++`), `GPL-2.0-only` (`busybox`), `ISC` (`sudo`) | Dynamically linked by all binaries | GCC Runtime Library Exception permits any compatible open-source linkage; dynamic `glibc` linkage satisfies `LGPL-2.1`. |
| **`dpkg` & `apt` (`build_apt_repo.sh`, `package_tinexus_debs.sh`, `AptUpdateDialog.qml`)** | `tools/package_tinexus_debs.sh`, `tools/build_apt_repo.sh`, `src/shell/` | Modular first-party system packaging (`tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, `tinexus-apps`) and GPG-signed OTA system updates. | `GPL-2.0-or-later` (`dpkg`, `apt`) | Separate package tools + GPG-signed APT metadata | Packaging scripts in `tools/` do not link `libapt-pkg`; invoking `apt` as external CLI has no derivative contamination. |

### 5.3 Wayland Compositor, Display, Input & Graphics Stack

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **`wlroots` (`wlroots-0.19` / `0.18`)** | `CMakeLists.txt`, `src/comp/CMakeLists.txt`, `tests/CMakeLists.txt` | Core Wayland compositor library handling DRM/KMS backends, scene graph (`wlr_scene`), XDG-shell, layer-shell, session lock, fractional scale, and input seats. | `MIT` | Dynamically linked into `tinexus-comp` (`libwlroots-0.19`) | Permissive `MIT`; preserve `wlroots` copyright notice in documentation and binary packages. Fully compatible with `GPL-2.0-or-later`. |
| **`wayland` (`wayland-server`, `wayland-client`, `wayland-scanner`)** | `protocols/CMakeLists.txt`, `src/comp/`, `src/shell/`, `src/dock/`, `src/launcher/`, `src/clipd/`, `src/wallpaper/`, `src/monitor/`, `src/polkit-agent/` | Core Wayland wire protocol library and C protocol glue code generator. | `MIT` | Dynamically linked across compositor & Wayland clients | Permissive `MIT`. Compatible with both `GPL-2.0-or-later` and `Apache-2.0`. |
| **`wayland-protocols`** | `.github/workflows/ci.yml`, `protocols/` | Standard upstream protocol definitions (`xdg-shell`, `viewporter`, `fractional-scale`). | `MIT` / `HPND` | Code-generated headers/glue via `wayland-scanner` | Preserve copyright notices inside protocol XMLs. |
| **`libdrm`, `gbm`, `egl`, `GLESv2`, `Vulkan-Loader` (`vulkan`)** | `src/common/CMakeLists.txt`, `src/comp/CMakeLists.txt` | Direct kernel DRM/KMS mode probing, Generic Buffer Management, OpenGL ES2 / EGL context allocation, and Vulkan ICD loader support. | `MIT` (`libdrm`, `Mesa` GBM/EGL/GLESv2), `Apache-2.0` (`Vulkan-Loader`) | Dynamically linked (`libtinexus_common.so`, `tinexus-comp`) | `Apache-2.0` (`Vulkan-Loader`) is linked only in `tinexus-comp` (`GPL-2.0-or-later`, compatible under GPLv3 path). |
| **`Mesa` (`libgl1-mesa-dri`, `mesa-vulkan-drivers`, `mesa-va-drivers`, `libegl-mesa0`, `libgbm1`)** | `tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh` | Hardware-accelerated OpenGL/Vulkan/VA-API and software LLVMpipe fallback drivers for Intel, AMD, Nouveau, and virtual GPUs (QEMU/VirGL). | `MIT` / `BSD-3-Clause` | System graphics drivers on ISO | Separate user-space DRI/Vulkan drivers loaded by system loader. Preserve Mesa notices in ISO `/usr/share/doc/`. |
| **`pixman-1`, `libxkbcommon`, `libinput`, `libseat1` (`seatd`)** | `src/comp/CMakeLists.txt`, `tests/CMakeLists.txt` | Pixel region rasterization/damage calculations, XKB keyboard keymap translation, evdev/touchpad input handling, and unprivileged DRM/input seat access (`logind`/`seatd`). | `MIT` (`pixman`, `libxkbcommon`, `libinput`, `seatd`) | Dynamically linked into `tinexus-comp` | Permissive `MIT`; retain copyright attributions in docs/packaging. |
| **`libliftoff`, `libdisplay-info`, `libxcb*`** | `.github/workflows/ci.yml`, `tools/package_tinexus_debs.sh` | Hardware DRM plane offloading (`libliftoff`), EDID monitor parsing (`libdisplay-info`), and XWayland rootless window property handling (`libxcb`). | `MIT` (`libliftoff`, `libdisplay-info`, `libxcb`) | Transitive runtime/compositor libraries for `wlroots` & `XWayland` | Permissive `MIT`. |
| **`xwayland`** | `tools/build_release_iso.sh`, `src/comp/` (`wlr/xwayland/server.h`) | Runs legacy X11 desktop applications seamlessly inside Tinexus Wayland sessions. | `MIT` / `X11` | Spawned as child X server process by `tinexus-comp` (`wlroots`) | Separate MIT/X11 binary process. |
| **`xdg-desktop-portal`, `xdg-desktop-portal-wlr`, `xdg-desktop-portal-gtk`** | `tools/build_release_iso.sh`, `assets/portals/tinexus-portals.conf` | Provides standardized portal interfaces for screen casting, screenshots, dark/light color-scheme queries (`org.freedesktop.portal.Settings`), and sandboxed file dialogs. | `LGPL-2.1-or-later` (`xdg-desktop-portal`, `-gtk`), `MIT` (`-wlr`) | System D-Bus portal services | Separate D-Bus processes; no derivative linking issues. |
| **`grim`, `slurp`, `wl-clipboard`** | `tools/package_tinexus_debs.sh`, `tools/build_release_iso.sh` | Wayland screen capture, interactive region selection, and CLI clipboard utilities complementing `tinexus-screenshot` and `tinexus-clipd`. | `MIT` (`grim`, `slurp`), `GPL-3.0-or-later` (`wl-clipboard`) | Standalone CLI binaries on ISO | Separate binaries; include `wl-clipboard` in ISO corresponding source mirror/offer. |

### 5.4 Desktop UI Frameworks, QML Modules & Wayland Integration

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **Qt 6 (`Core`, `Gui`, `Quick`, `Qml`, `Widgets`, `DBus`, `Svg`, `Network`, `WaylandClient`, `QuickControls2`, `qml6-module-*`, `qt6-wayland`, `qt6-svg-plugins`, `qt6-image-formats-plugins`)** | All UI targets (`shell`, `dock`, `launcher`, `lock`, `settings-ui`, `about`, `files`, `terminal`, `monitor`, `editor`, `photos`, `calc`, `polkit-agent`, `screencast-chooser`) | Replaced legacy C++ rasterizer (`libtxui`) to provide hardware-accelerated Qt Quick Scene Graph (`Qt RHI`), declarative QML (`JellyFluid` effects), Wayland client integration, SVG rendering, and high-DPI scaling. | Dual `LGPL-3.0-only` / `GPL-3.0-only` (and `GPL-2.0+` where applicable upstream) | Dynamically linked shared libraries & QML runtime plugins | **Must maintain `GPL-2.0-or-later` on Tinexus UI binaries** (enables GPLv3 compatibility with Qt6's LGPL-3.0/GPL-3.0 terms). Dynamically linking Qt6 under LGPL-3.0 also preserves end-user library relinking freedom and avoids static proprietary linking restrictions. |
| **LayerShellQt (`LayerShellQt::Interface`, `layer-shell-qt`)** | `shell`, `dock`, `launcher`, `lock`, `polkit-agent`, `screencast-chooser`, `tests/shell_integration` | Binds Qt 6 Wayland windows cleanly to `zwlr_layer_shell_v1` (top bar, bottom dock, floating launcher, lockscreen, authentication overlays) without patching QtWayland private internals manually. | `LGPL-3.0-only` / `BSD-3-Clause` (KDE umbrella) | Dynamically linked C++ library + Qt Wayland shell integration plugin (`liblayer-shell.so`) | Compatible with `GPL-2.0-or-later` (`Tinexus` UI components). Must keep `tinexus-*` binaries open-source under GPLv3-compatible terms when shipping combined packages. |
| **PolkitQt6-1 (`PolkitQt6-1::Core`, `PolkitQt6-1::Agent`)** | `src/polkit-agent/CMakeLists.txt` | Implements the native Wayland graphical Polkit authentication dialog (`tinexus-polkit-agent`) for privilege elevation prompts. | `LGPL-2.1-or-later` | Dynamically linked into `tinexus-polkit-agent` | Fully compatible with `GPL-2.0-or-later`. |

### 5.5 Core System Libraries & Security Tooling

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **`OpenSSL` (`OpenSSL::Crypto`, `libssl-dev`)** | `src/guard/CMakeLists.txt` (`tinexus-guard`, `txapp-signer`, linked into `serviced`, `settings-ui`), `libcurl4-openssl-dev` (CI) | Ed25519 asymmetric keypair generation, binary payload signing, signature verification, and SHA-256 hashing (`CryptoValidator`). | `Apache-2.0` (OpenSSL 3.x) | Dynamically linked `libcrypto.so.3` | `Apache-2.0` is incompatible with `GPL-2.0-only`, **but compatible with `GPL-2.0-or-later` (via GPLv3)**. Never switch `guard`, `serviced`, or `settings-ui` to `GPL-2.0-only`. |
| **`systemd` / `libsystemd` & `libudev`** | `common`, `comp`, `serviced`, `session`, `settings`, `notifications`, `clipd`, `wallpaper`, `polkit-agent` | Systemd `sd-bus` pure-C D-Bus messaging for Qt-free daemons, `sd-login` session tracking, cgroup/unit lifecycle, and `udev` input/display hotplug monitoring. | `LGPL-2.1-or-later` (libraries); `GPL-2.0+` / `LGPL-2.1+` (daemons) | Dynamically linked `libsystemd.so`, `libudev.so` | **CRITICAL CHECK FOR `src/common` (`Apache-2.0`):** `src/common` dynamically links `libsystemd`. Dynamic linking against an `LGPL-2.1` shared library is explicitly permitted by LGPLv2.1 Section 5/6 even for `Apache-2.0` works! Do NOT statically link `libsystemd.a` into `src/common`. |
| **`Linux-PAM` (`libpam`, `security/pam_appl.h`, `pam_unix`, `pam_systemd`)** | `src/lock/` (`tinexus-lock`, `tinexus-switch-login`), `src/settings-ui/`, `data/pam/` | Local OS password verification (`@include common-auth`), multi-user login switching, and lock screen security boundary. | Dual `BSD-3-Clause` or `GPL-1.0-or-later` | Dynamically linked `libpam.so` | Compatible across both BSD-3 and GPL paths; preserve PAM security boundaries (never log or cache secrets). |
| **`SQLite3` (`SQLite::SQLite3`)** | `tests/CMakeLists.txt` (`unit_test_searchd`), planned index persistence | Lightweight embedded relational storage for unit tests and metadata indexing. | `blessing` (Public Domain) | Dynamically linked `libsqlite3.so` | Public domain; zero redistribution restriction. |
| **`libvterm` (`neovim/libvterm` fork or system `vterm`)** | `src/terminal/CMakeLists.txt` | VT100/xterm escape sequence state machine and terminal cell grid parser powering `tinexus-terminal`. | `MIT` | Dynamically linked via `pkg-config vterm`, or **statically linked** from GitHub (`neovim/libvterm`) via `FetchContent` fallback | When `FetchContent` statically compiles `libvterm` into `tinexus-terminal`, retain `libvterm`'s MIT copyright notice in source and binary documentation (`tinexus-apps` notice). |
| **FUSE 3 (`fuse3`, `libfuse3-4`)** | `tools/build_release_iso.sh`, `tools/tinexus-appimage-runner.sh`, `docs/10b_GLIBC_BASELINE.md` | Required by AppImage Type-2 runtimes to mount self-contained desktop applications in userspace. | `GPL-2.0-only` (`fuse3` tools), `LGPL-2.1-only` (`libfuse3`) | System library / tool on ISO | Dynamically used at AppImage runtime; zero derivative coupling with Tinexus binaries. |

### 5.6 Vendored Headers & FetchContent Dependencies

| File / Library | Exact Workspace Path | Why Tinexus Uses It | Author / License | Compliance Obligation |
|---|---|---|---|---|
| **`stb_image.h` (v2.30)** | `src/common/include/common/stb_image.h`<br>`src/files/include/files/stb_image.h`<br>`src/wallpaper/include/wallpaper/stb_image.h` | Single-header PNG/JPEG/BMP image decoder in pure C++20 components (`tinexus-wallpaper`, `tinexus_common`, `tinexus-files`) without pulling Qt into non-UI daemons. | Sean Barrett / Contributors -- Dual **Public Domain (`Unlicense`)** or **MIT** | Allowed in both `Apache-2.0` (`src/common`) and `GPL-2.0-or-later` (`src/wallpaper`, `src/files`). Keep header license comment intact in source; optional MIT copyright notice in binary docs. |
| **`stb_truetype.h` (v1.26)** | `src/common/include/common/stb_truetype.h` | Lightweight TrueType font rasterizer and glyph metric extraction in `tinexus_common`. | Sean Barrett / Contributors -- Dual **Public Domain (`Unlicense`)** or **MIT** | Same as above. (**Security Note:** Header explicitly warns: *"DO NOT USE THIS ON UNTRUSTED FONT FILES"*; restrict usage to verified system fonts or add bounds validation before loading arbitrary user fonts.) |
| **`neovim/libvterm` (FetchContent fallback)** | `src/terminal/CMakeLists.txt` (`L21-36`, `GIT_TAG nvim`) | Fallback build path when system `libvterm-dev` is absent. | Paul Evans / Neovim contributors -- **MIT** | Preserve MIT copyright notice. (Note: `src/terminal/CMakeLists.txt` uses `FetchContent` here even though general repo preference minimizes external downloads -- documented cleanly.) |

### 5.7 Vendored & Adopted Wayland Protocol Specifications

| Protocol XML | Exact Path | Purpose in Tinexus | Copyright / License | Compliance Obligation |
|---|---|---|---|---|
| `xdg-shell.xml` | `protocols/xdg-shell.xml` | Standard desktop toplevel & popup window management. | Wayland / Red Hat / Intel / Samsung -- **MIT** | Retain upstream `<copyright>` header. |
| `wlr-layer-shell-unstable-v1.xml` | `protocols/wlr-layer-shell-unstable-v1.xml` | Anchored overlay surfaces (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, wallpaper). | Drew DeVault -- **MIT / ISC** | Retain `<copyright>` header. |
| `wlr-foreign-toplevel-management-unstable-v1.xml` | `protocols/wlr-foreign-toplevel-management-unstable-v1.xml` | Drives `tinexus-dock` running application indicators, activate/minimize actions, and Alt+Tab window tracking. | Ilia Bozhinov -- **HPND / MIT-style** | Retain `<copyright>` header. |
| `wlr-data-control-unstable-v1.xml` | `protocols/wlr-data-control-unstable-v1.xml` | Powers `tinexus-clipd` background Wayland clipboard watcher. | Simon Ser, Ivan Molodetskikh -- **HPND / MIT-style** | Retain `<copyright>` header. |
| `wlr-screencopy` (compositor-side `wlroots`) | Built-in `wlr_screencopy_v1.h` (`wlroots-0.19`) | Framebuffer capture protocol for `grim` / screen capture tools. | `wlroots` project -- **MIT** | Handled via system `libwlroots-0.19`; unused stale HTML placeholder removed from `protocols/`. |
| `org-kde-kwin-blur.xml` | `protocols/org-kde-kwin-blur.xml` | Enables client-requested Dual-Kawase backdrop blur regions in `tinexus-comp` for `JellyFluid` surfaces. | Martin Gräßlin, Marco Martin (KDE) -- **LGPL-2.1-or-later** | Retain `<copyright>` header (`LICENSES/LGPL-2.1-or-later.txt`). C code generated from this XML by `wayland-scanner` inherits this copyright and LGPL-2.1-or-later notice. |
| `tinexus-global-shortcut-v1.xml`, `tinexus-shell-helper-v1.xml` | `protocols/tinexus-*-v1.xml` | First-party Tinexus compositor-to-shell shortcut and workspace event protocols. | Copyright 2026 Abhishek Gour -- **Apache-2.0** | Explicitly licensed Apache-2.0 in XML headers and `LICENSE`. |

### 5.8 Display Manager, Installer, Sandboxing & Session Services

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **SDDM (`sddm`)** | `data/sddm/`, `data/systemd/sddm.service.d/`, `tools/build_release_iso.sh` | Wayland-native display manager hosting the `Main.qml` Tinexus theme greeter (`tinexus-greeter-comp`) and spawning `/usr/bin/tinexus-session-start`. | `GPL-2.0-or-later` | System daemon + QML theme assets | Unmodified Ubuntu binary + custom QML theme in `/usr/share/sddm/themes/tinexus/`. |
| **Calamares (`calamares`, `calamares-settings-ubuntu-common`)** | `data/calamares/`, `data/calamares/scripts/tinexus-installer`, `postinstall.sh` | Production graphical OS installer with partitioning, LUKS encryption hooks, user provisioning, bootloader configuration, and `branding/tinexus` QML theme. | `GPL-3.0-or-later` | System installer + Tinexus branding configs/scripts | **Must include/offer Calamares source** when distributing ISO; custom config, QML slides (`show.qml`), and `postinstall.sh` stay open source cleanly alongside it. |
| **Polkit (`pkexec`), `gnome-keyring`, `libpam-gnome-keyring`** | `tools/build_release_iso.sh`, `data/polkit/`, `data/pam/` | Privilege escalation backend for `tinexus-installer` / `tinexus-user-admin` and encrypted secret storage unlocked automatically at PAM session start. | `LGPL-2.0-or-later` (`polkit`), `GPL-2.0+` / `LGPL-2.1+` (`gnome-keyring`) | System service + PAM modules | Standard separate Ubuntu packages. |
| **Bubblewrap (`bwrap`) via `tinexus-bwrap-shim`** | `tools/tinexus-bwrap-shim`, `tools/build_release_iso.sh` | Wraps `bwrap` (`dpkg-divert` -> `bwrap.real`) to prevent `libglycin` SVG loader namespace failures on Live ISO OverlayFS while keeping standard sandboxing intact on normal boots. | `LGPL-2.0-or-later` (`bubblewrap`), `GPL-2.0-or-later` (`tinexus-bwrap-shim`) | Shell wrapper calling `exec /usr/bin/bwrap.real` | Clean aggregate execution; both `bwrap` and `tinexus-bwrap-shim` are open source. |
| **Storage/Partitioning Helpers (`parted`, `e2fsprogs`, `dosfstools`, `efibootmgr`, `btrfs-progs`, `rsync`, `os-prober`)** | `tools/package_tinexus_debs.sh`, `tools/build_release_iso.sh` | Calamares runtime dependencies for GPT/EFI/ext4/btrfs/FAT32 partitioning, filesystem formatting, NVRAM boot entry creation, and dual-boot detection. | `GPL-3.0+` (`parted`, `rsync`), `GPL-2.0+` (`e2fsprogs`, `efibootmgr`, `btrfs-progs`, `os-prober`), `GPL-3.0+` (`dosfstools`) | Runtime CLI packages invoked by Calamares/GRUB | Shipped as Ubuntu packages on ISO; covered by ISO source offer. |

### 5.9 Audio, Networking, Storage & Peripheral Daemons

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **PipeWire, `wireplumber`, `pipewire-pulse`, `pipewire-alsa`, `alsa-utils`, `libpulse0`, `libasound2*`** | `tools/build_release_iso.sh`, `src/common/AudioUtils.cpp` | Modern low-latency Wayland multimedia/audio server replacing PulseAudio/JACK and supporting Wayland screen audio capture. | `MIT` (`PipeWire`, `WirePlumber`), `LGPL-2.1+` (`PulseAudio` client libs, `alsa-lib`), `GPL-2.0+` (`alsa-utils`) | System user services + CLI/D-Bus routing | Clean; preserve notices on ISO. |
| **`NetworkManager`, `wpasupplicant`, `iw`, `rfkill`, `isc-dhcp-client`, `iproute2`, `net-tools`, `curl`, `ca-certificates`** | `tools/build_release_iso.sh`, `src/common/NetUtils.cpp`, `src/settings-ui/` | Wi-Fi/Ethernet connection management, WPA authentication, wireless regulatory control, and HTTP client/CA root store. | `GPL-2.0+` (`NetworkManager`, `curl` tools/`MIT/curl` lib), `BSD-3-Clause` (`wpa_supplicant`), `ISC` (`isc-dhcp-client`, `iw`), `MPL-2.0` (`ca-certificates`) | System daemons controlled via D-Bus / `nmcli` | Clean separate system services. |
| **`bluez`, `upower`, `power-profiles-daemon`, `brightnessctl`, `usbmuxd`, `usb-modeswitch`** | `tools/build_release_iso.sh`, `src/serviced/` | Bluetooth stack, battery telemetry, power mode profiles, hardware backlight control, and USB accessory/tethering support. | `GPL-2.0+` (`bluez`, `upower`, `power-profiles-daemon`, `usb-modeswitch`, `usbmuxd`), `MIT` (`brightnessctl`) | System D-Bus daemons | Clean separate system services. |
| **`udisks2`, `udiskie`, `gvfs*`, `exfatprogs`, `ntfs-3g`, `mtp-tools`** | `tools/build_release_iso.sh`, `src/files/` | Auto-mounting removable USB drives, MTP devices, exFAT/NTFS volumes, and virtual filesystem mounts. | `GPL-2.0+` (`udisks2`, `ntfs-3g`, `exfatprogs`), `MIT` (`udiskie`), `LGPL-2.0+` (`gvfs`, `libmtp`) | System/session daemons | Clean separate system services. |

### 5.10 Fonts, Icons & Desktop Bundled Applications

| Component / Package | Where Used | Why Tinexus Uses It | License (SPDX) | Integration | Open-Source / Compliance Obligation |
|---|---|---|---|---|---|
| **Inter Typeface (`Inter-Regular.ttf`, `Inter-Bold.ttf`, `fonts-inter`)** | `assets/fonts/`, `assets/fonts/LICENSE.txt`, `tools/package_tinexus_debs.sh` | Primary geometric sans-serif UI typography bundled inside Tinexus packages and Theme tokens. | `SIL Open Font License 1.1` (`OFL-1.1`) | Bundled `.ttf` files | Retain `assets/fonts/LICENSE.txt` inside `.deb`/ISO (`/usr/share/fonts/truetype/inter/` or doc dir). Do not sell font files standalone. |
| **JetBrains Mono (`fonts-jetbrains-mono`), DejaVu (`fonts-dejavu-core`), Liberation (`fonts-liberation`), `fontconfig`** | `tools/build_release_iso.sh`, `tools/package_tinexus_debs.sh` | Default monospace font for `tinexus-terminal` / `tinexus-edit` and broad Unicode fallback coverage. | `OFL-1.1` (`JetBrains Mono`, `Liberation`), `Bitstream Vera` + `Public Domain` (`DejaVu`), `MIT` (`fontconfig`) | System font packages | Retain `/usr/share/doc/fonts-*/copyright`; keep font licenses intact (JetBrains trademark name may not be claimed if font files are modified). |
| **Papirus Icon Theme (`papirus-icon-theme`, `librsvg2-common`) & Custom Status SVGs** | `tools/build_release_iso.sh`, `src/shell/`, `src/dock/`, `assets/icons/status/` | Consistent vector symbolic and application icon theme used by `TinexusIconProvider` / `QIcon::fromTheme`. Custom 24x24 status SVGs in `assets/icons/status/` are authored for Tinexus (`assets/icons/status/LICENSE.txt`, `GPL-2.0-or-later`). | `GPL-3.0-only` (`Papirus`), `LGPL-2.1+` (`librsvg2`), `GPL-2.0-or-later` (Tinexus status SVGs) | System icon theme + first-party symbolic SVGs | Include upstream `/usr/share/doc/papirus-icon-theme/copyright` on ISO and preserve `assets/icons/status/LICENSE.txt`. |
| **Mozilla Firefox (`firefox` via `packages.mozilla.org`)** | `tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh` | Default graphical web browser installed as native `.deb` (avoiding Snap overhead) with Wayland flags and `userChrome.css` SSD integration. | `MPL-2.0` | Official Mozilla `.deb` + `/etc/skel/.mozilla` config | Because official unmodified Mozilla `.deb` is installed via `packages.mozilla.org` APT repo and only user profile CSS/prefs are added in `/etc/skel`, Mozilla trademark rules for redistribution of official unmodified binaries remain respected. (Never recompile/modify Firefox while retaining the Firefox name/logo without Mozilla consent.) |
| **Foot (`foot`), VLC (`vlc`), `7zip`, `unzip`, `zip`** | `tools/build_release_iso.sh`, `tools/package_tinexus_debs.sh` | Lightweight fallback Wayland terminal, default media player, and archive tools used cleanly on ISO. | `MIT` (`foot`), `GPL-2.0+` / `LGPL-2.1+` (`vlc`), `LGPL-2.1+` + `BSD-3-Clause` + unRAR restriction caveat (`7zip`), `BSD-like` (`unzip`/`zip`) | Standard system CLI/GUI packages on ISO | Note on `7zip` vs `p7zip-rar`: Ubuntu's `7zip` main package is free/open (`LGPL-2.1+` / `BSD-3-Clause`); avoid adding non-free `unrar`/`7zip-rar` plugins without checking redistribution terms. |

### 5.11 Optional Multimedia Codecs & Planned Future Scope (Flatpak)

| Component / Package | Status | License (SPDX) | Compliance & Patent Notes |
|---|---|---|---|
| **`ffmpeg`, `libavcodec-extra`, `gstreamer1.0-libav`, `intel-media-va-driver`** | Optional in `build_release_iso.sh` (`|| true`) | `LGPL-2.1+` / **`GPL-2.0+` / `GPL-3.0+`** (with `libavcodec-extra` upgrading FFmpeg build toward GPLv3 compatibility) + `MIT` (`intel-media-va-driver`) | FFmpeg does not link into Tinexus binaries, so no code contagion occurs, **but** distributing an ISO containing `ffmpeg` / `libavcodec-extra` triggers GPL source obligations for FFmpeg and potential multimedia patent licensing considerations depending on jurisdiction (many distributions omit patent-encumbered codecs from default ISOs or keep them in post-install online repos). |
| **Flatpak + `libflatpak` + Planned Tinexus App Store (`tinexus-store`)** | **FUTURE SCOPE (Not Yet Built)** | `LGPL-2.1-or-later` (`flatpak` / `libflatpak`) | `src/store/` does not yet exist (`DesktopEntryResolver` and `DockModel` only contain path readiness and stub identifiers). Once built, `tinexus-store` (`GPL-2.0-or-later`) can dynamically link `libflatpak` (`LGPL-2.1-or-later`) cleanly without conflict. User-installed Flatpaks fetched from Flathub remain separate sandboxed works; **do not pre-bundle proprietary Flatpaks inside `Tinexus-x86_64.iso` without vendor redistribution permission.** |

---

## 6. Detected Compliance Gaps & Required Action Items

During the line-by-line codebase & ISO audit, the following compliance items were verified or resolved:

1. **Resolved -- Stale `wlr-screencopy-unstable-v1.xml` placeholder removed:**
   - Inspection showed `protocols/wlr-screencopy-unstable-v1.xml` was never compiled by `protocols/CMakeLists.txt` and contained an accidental web challenge HTML capture rather than Wayland XML. It has been removed; compositor screencopy uses `wlroots-0.19` (`wlr_screencopy_v1.h`) directly.
2. **Resolved -- Added `assets/icons/status/LICENSE.txt`:**
   - Git provenance (`ba8b97c8`, `0a2f145b`) confirms the 77 symbolic 24x24 SVGs under `assets/icons/status/` were authored custom for Tinexus using freedesktop icon names, and `assets/icons/status/LICENSE.txt` now documents their `GPL-2.0-or-later` status alongside `LICENSE`.
3. **Add attribution notices for vendored `stb_image.h` / `stb_truetype.h`, `libvterm`, and `fonts-*` to `.deb` packages (`tools/package_tinexus_debs.sh`):**
   - When packaging `tinexus-core`, `tinexus-desktop`, and `tinexus-apps`, Debian packaging best practices (and MIT/OFL attribution clauses) expect `/usr/share/doc/tinexus-*/copyright` containing root `LICENSE`, `assets/fonts/LICENSE.txt` (`Inter` OFL 1.1), and MIT notices for `libvterm` and `stb_image.h`/`stb_truetype.h`.
4. **Clean residual third-party UI identifiers in code & scripts:**
   - Several internal code symbols/comments/cleanup patterns still mention third-party trademarks for legacy cleanup or aliases (for example `src/searchd/normalizer.cpp`, `src/comp/workspace/workspace_manager.cpp` log wording, `tools/package_tinexus_debs.sh` `Mac*` cleanup globs and `Ctrl+K` text). Documentation has been cleaned cleanly; clean internal strings in a dedicated code hygiene pass if publishing binaries/sources publicly.
5. **Maintain ISO Source Mirror / Written Offer for Public ISO Releases:**
   - Before releasing a public beta ISO (`Tinexus-x86_64.iso`), capture the exact `dpkg-query -W` package manifest inside the chroot and archive or link corresponding Ubuntu/Mozilla/Tinexus source packages so GPL Section 3 / Section 6 ("Complete Corresponding Source") is 100% fulfilled from Day 1.

---

## 7. ISO & APT Redistribution Checklist

Before publishing any public release of `Tinexus-x86_64.iso` or `apt.tinexus.in`:

- [ ] Verify root `LICENSE`, `LICENSE-GPL-2.0`, `LICENSE-Apache-2.0`, `assets/fonts/LICENSE.txt`, and `docs/THIRD_PARTY_LICENSES.md` match the exact commit tagged for release.
- [ ] Verify `src/common/`, `src/indexer/`, and `sdk/` contain zero GPL headers and never statically link `libsystemd`.
- [ ] Verify all core/UI components retain `GPL-2.0-or-later` SPDX compatibility (do not downgrade to `GPL-2.0-only` while linking Qt 6, LayerShellQt, or OpenSSL 3.x).
- [ ] Keep `/usr/share/doc/*/copyright` intact inside the SquashFS root filesystem (do not strip copyright files during ISO size optimization).
- [ ] Verify no proprietary/non-redistributable user apps or closed Flatpaks are pre-installed on the ISO image.
- [ ] Archive exact `apt` / `debootstrap` package manifest + Tinexus source tarball matching every published `.deb` and ISO build.

---

*Document End: `docs/THIRD_PARTY_LICENSES.md`*
