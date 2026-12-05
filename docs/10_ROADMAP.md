# Tinexus Platform -- Project Roadmap & Milestone Ledger

> **Document:** `10_ROADMAP.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `01_VISION.md`, `02_REQUIREMENTS.md`, `09_BUILD_SYSTEM.md`

---

## Table of Contents

1. [Roadmap Philosophy & Release Status](#1-roadmap-philosophy--release-status)
2. [Completed Foundation & Core Daemons (`v0.1` -- Core Layer)](#2-completed-foundation--core-daemons-v01)
3. [Completed Wayland Compositor & Shell Pillars (`v0.5` -- Aura Desktop)](#3-completed-wayland-compositor--shell-pillars-v05)
4. [Completed Apps, Security, Installer & ISO Release (`v1.0` -- Aura)](#4-completed-apps-security-installer--iso-release-v10)
5. [Future Scope (`v1.2+` -- Planned Features Not Yet Built)](#5-future-scope-v12-planned-features-not-yet-built)
6. [Historical Architectural Note (`libtxui` Retirement)](#6-historical-architectural-note-libtxui-retirement)

---

## 1. Roadmap Philosophy & Release Status

Every Tinexus milestone follows verified vertical engineering slices: code compiles cleanly, integrates into systemd/SDDM/Wayland end-to-end, packages into `.deb` artifacts, and passes live ISO/QEMU boot verification before advancing.

| Milestone Tier | Focus | Current State |
|---|---|---|
| `v0.1` Core Platform | Shared libraries, `serviced`, `searchd`, `settings`, `notifications`, `clipd`, `wallpaper`, `guard` | `[COMPLETE]` |
| `v0.5` Desktop Compositor & UI Pivot | `wlroots-0.19` compositor, Qt 6 / QML + `LayerShellQt`, `JellyFluid`, 3-pillar shell (`shell`, `dock`, `launcher`) | `[COMPLETE]` |
| `v1.0` Aura Distribution & Suite | SDDM Wayland, Calamares + `tinexus-installer`, 8 native apps, Polkit/Screencast/Lock UI, hybrid ISO & `.deb`/APT OTA | `[COMPLETE / REFINING]` |
| `v1.2+` Ecosystem Expansion | **Flatpak App Store (`tinexus-store`)**, plugin runtime gallery, adaptive VRR tuning, local AI provider slot | `[FUTURE SCOPE]` |

---

## 2. Completed Foundation & Core Daemons (`v0.1`)

- `[DONE]` **Shared Platform Core (`src/common/`, `src/indexer/`, `sdk/`):** Logging, lock-free SPSC queues, arena/pool allocators, hardware DRM/audio/backlight/net probers, canonical `DBusNames.hpp` (`io.tinexus.shell.*`), `.desktop` entry parser (`tinexus_indexer`), `Apache-2.0` SDK headers.
- `[DONE]` **Wayland Protocols (`protocols/`):** `xdg-shell`, `wlr-layer-shell`, `wlr-foreign-toplevel-management`, `wlr-data-control`, `wlr-screencopy`, `org-kde-kwin-blur`, plus `tinexus-global-shortcut-v1` and `tinexus-shell-helper-v1`.
- `[DONE]` **Pure C++20 Daemons:**
  - `tinexus-serviced`: dependency graph, heartbeat watchdog, restart policies, power profiles
  - `tinexus-session`: session prep, XDG runtime provisioning, `udev`/`logind` integration
  - `tinexus-searchd`: independent search engine with trigram matching, recency/frequency scoring, inline calculator & system actions
  - `tinexus-settings`: atomic TOML persistence (`.tmp` + `fsync` + `rename`) & live D-Bus signaling
  - `tinexus-notifications` (`org.freedesktop.Notifications`), `tinexus-clipd` (`wlr-data-control` + secret exclusion), `tinexus-wallpaper` (`stb_image.h` + Wayland SHM + solar transitions)
  - `tinexus-guard` & `txapp-signer`: Ed25519 signing & SHA-256 verification via `OpenSSL::Crypto`

---

## 3. Completed Wayland Compositor & Shell Pillars (`v0.5`)

- `[DONE]` **Compositor (`tinexus-comp`, `wlroots-0.19`):**
  - `wlr_renderer_autocreate` (Vulkan / GLES2 / Pixman) and `wlr_scene` damage-tracked frame commits
  - Multi-output layout, DPI/fractional scaling, `xdg-decoration` SSD frames, workspaces (`1..9`), window snap/maximize/fullscreen
  - Dual-Kawase backdrop blur (`org-kde-kwin-blur`) for `JellyFluid` overlays
  - Rootless **`XWayland`** compatibility for legacy X11 desktop software
  - Global `ShortcutEngine` with **`Alt+Space`** command palette, **single `Super` tap** (`AppGridOverview`), **`Super+Tab`** Task View, **`Alt+Tab`** HUD, **`Super+V`** clipboard, **`Super+L`** lock
- `[DONE]` **Three-Pillar Qt 6 / QML Shell:**
  - `tinexus-shell`: TopBar (`TopBar.qml`), `AuraStatusCapsule`, Wi-Fi/Volume/Brightness/Calendar/Notifications/Clipboard/LogoMenu/APT-Update/Power flyouts, `AppGridOverview`, `AltTabHudWindow`
  - `tinexus-dock`: Floating layer-shell dock, running window tracking (`wlr-foreign-toplevel-management`), drag-and-drop pinning, directory `Stacks`
  - `tinexus-launcher`: `Alt+Space` command palette communicating cleanly with `tinexus-searchd`

---

## 4. Completed Apps, Security, Installer & ISO Release (`v1.0`)

- `[DONE]` **Authentication & Privilege UI:** `tinexus-lock` (`ext-session-lock-v1` + PAM), `tinexus-switch-login`, `tinexus-polkit-agent` (`PolkitQt6-1`), `tinexus-screencast-chooser`, and SDDM Wayland greeter (`data/sddm/Main.qml` + `tinexus-greeter-comp`).
- `[DONE]` **First-Party Desktop Application Suite:**
  - `tinexus-settings-ui` (+ `tinexus-user-admin`), `tinexus-about`, `tinexus-files`, `tinexus-terminal` (`Qt6` + `libvterm`), `tinexus-monitor`, `tinexus-edit`, `tinexus-photos`, `tinexus-calc`
- `[DONE]` **Unified Design System (`JellyFluid`):** `Tinexus Daylight` & `Tinexus Dusk` palettes + 6 adaptive accent swatches (`Theme.qml`).
- `[DONE]` **Installer, Packaging & OTA Pipeline:**
  - Calamares graphical OS installer (`data/calamares/`) with Light/Dark synchronized `tinexus-installer` launcher and post-install chroot setup (`GRUB2`, `initramfs`, `os-prober`, `SDDM`)
  - Hybrid UEFI + BIOS `build_release_iso.sh` mastering Ubuntu Resolute + Wayland desktop + native non-snap Firefox + firmware preservation
  - Modular `.deb` packaging (`package_tinexus_debs.sh`) and signed APT repository tooling (`build_apt_repo.sh`) + UI prompt (`AptUpdateDialog.qml`)

---

## 5. Future Scope (`v1.2+` -- Planned Features Not Yet Built)

The following components are planned post-v1.0 and explicitly deferred from the current release scope:

### 5.1 Tinexus App Store (`tinexus-store`) & Flatpak Integration
- **Status:** `[PLANNED / NOT YET BUILT]` (`src/store/` does not exist yet; current builds only pre-wire Flatpak `.desktop`/icon discovery paths inside `DesktopEntryResolver.hpp` and `DockModel.cpp`).
- **Scope:**
  - Native Qt 6 / QML `JellyFluid` software storefront dynamically linked against `libflatpak` (`LGPL-2.1-or-later`).
  - Flathub & curated Flatpak repository browsing, permission review (filesystem/network/portal visibility), install/update/uninstall workflows, and zero interference with core `.deb` APT OS packages.
- **Workaround Today:** Users install third-party apps natively via Ubuntu `apt`, `.deb` packages, `tx-appimage` (FUSE 3 AppImage runner), or CLI `flatpak` if added manually.

### 5.2 Additional Planned Enhancements (`v1.2+`)
- **Out-of-Process Plugin Runtime (`tinexus-plugin-host`):** Full seccomp-BPF & namespace sandbox launcher for community search/action plugins built with `sdk/`.
- **Compositor VRR Scheduling:** Adaptive Variable Refresh Rate scheduling on supported DisplayPort/HDMI panels.
- **Optional Local AI Search Provider (`?` Prefix):** Strictly offline, lazy-loaded quantized local model plugin slot integrated via `tinexus-searchd`.
- **Advanced Accessibility:** Expanded AT-SPI2 bridge integration, high-contrast visual preset refinements, and screen magnification.
- **Public APT CDN & Hardware Qualification Matrix:** Production HTTPS APT mirror hosting (`apt.tinexus.*`) and expanded multi-vendor laptop/desktop certification.

---

## 6. Historical Architectural Note (`libtxui` Retirement)

Early Phase 4 prototypes explored a bespoke C++20 Pixman software UI toolkit (`libtxui`). Architectural review (`docs/audit/TXUI_AUDIT_2026-09.md`) confirmed that duplicating text layout, controls, and accessibility widgets stalled application velocity. Tinexus formally retired `libtxui` and pivoted to **Qt 6 / Qt Quick QML + `LayerShellQt`** for all UI surfaces while preserving pure C++20 architecture for `tinexus-comp` and all background daemons.

---

*Document End: `10_ROADMAP.md`*  
*Next: `10b_GLIBC_BASELINE.md`*
