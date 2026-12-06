# Tinexus Platform -- Project Vision

> **Document:** `01_VISION.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `00_ARCHITECTURE_REVIEW.md`

---

## Table of Contents

1. [The Problem We Are Solving](#1-the-problem-we-are-solving)
2. [Project Philosophy](#2-project-philosophy)
3. [Mission Statement](#3-mission-statement)
4. [Goals](#4-goals)
5. [Non-Goals](#5-non-goals)
6. [Target Users](#6-target-users)
7. [Success Metrics](#7-success-metrics)
8. [Design Pillars](#8-design-pillars)

---

## 1. The Problem We Are Solving

Traditional desktop environments suffer from three chronic friction points:

1. **Fragmented Desktop Architecture:** Monolithic or legacy X11-era desktops accumulate tangled abstractions where compositor instability, notification popups, settings tools, and panel applets fight over shared libraries and focus semantics.
2. **Keyboard vs. Spatial Friction:** Pure tiling compositors force users to edit brittle dotfile scripts before gaining polish, while heavy desktop environments slow down workflow switching across windows, terminals, and quick system controls.
3. **Distribution & Visual Fragmentation:** Mixing uncoordinated GTK/Qt themes, inconsistent titlebars, and snap/packaging silos erodes visual coherence and predictability across first-party applications.

**Tinexus OS solves this cleanly:** pair a minimal, high-discipline **pure C++20 Wayland compositor and daemon core** (`wlroots-0.19`, `tinexus-serviced`, `tinexus-searchd`) with a unified, hardware-accelerated **Qt 6 / QML (`JellyFluid`) desktop shell and native app suite** atop a deterministic Ubuntu Linux runtime.

---

## 2. Project Philosophy

### 2.1 Core Philosophy

> **"Everything starts with simplicity."**

Simplicity means every surface earns its pixels, every background daemon has a clear process boundary, and every primary desktop action is reachable within two keystrokes (`Alt+Space`, `Super`, `Super+Tab`, `Alt+Tab`) without sacrificing full pointer/touchpad ergonomics.

### 2.2 The Three Principles

1. **Zero Friction (`Alt+Space` & Keyboard Fluency):**
   Opening any application, switching running windows (`Alt+Tab`), inspecting workspace layouts (`Super+Tab`), or jumping straight into an application (`Super` tap `AppGridOverview`) reacts immediately within frame budget.
2. **Process Clarity Over Monoliths:**
   - The Wayland compositor (`tinexus-comp`) stays pure C++20 with zero QML widget overhead.
   - `tinexus-serviced` supervises runtime daemons independently of interactive desktop shell UI restarts.
   - `tinexus-searchd` ranks apps, calculations, and actions in milliseconds without slowing `tinexus-launcher`.
3. **Predictable Visual Coherence (`JellyFluid`):**
   Every shell flyout, dialog, dock icon, server-side window frame, and first-party Qt 6 application reads from one shared design token system (`Tinexus Daylight` and `Tinexus Dusk` themes in `src/common/qml/Theme.qml`), paired with Dual-Kawase backdrop blur in the compositor.

---

## 3. Mission Statement

> Build a fast, visually cohesive, Wayland-native Linux desktop distribution combining pure C++20 platform reliability with modern Qt 6 / QML desktop ergonomics, transparent open-source architecture, and zero hidden telemetry.

---

## 4. Goals

### 4.1 Technical Goals

| ID | Goal | Measurable Metric | Target |
|---|---|---|---|
| `TG-1` | Sustained Wayland compositing framerate | Frame time at 60 Hz / 120 Hz | `<= 16.67 ms` (60 Hz), `<= 8.33 ms` (120 Hz) |
| `TG-2` | Instant `Alt+Space` command palette activation | Input event to first visible frame | `<= 50 ms` |
| `TG-3` | Crash isolation between daemons | Shell restart leaves Wayland clients alive | 100% session continuity for daemon crashes |
| `TG-4` | Zero Qt dependency in core system daemons | `ldd tinexus-{comp,serviced,searchd,...}` | Zero `libQt6*` symbols in pure C++20 daemons |
| `TG-5` | Low idle resource consumption | Core daemons + shell footprint | Within documented performance envelope |
| `TG-6` | Memory & sanitizer hygiene | AddressSanitizer / UBSan / `-Wall -Wextra` | Zero warnings in CI targets |
| `TG-7` | Safe configuration persistence | Crash during settings write | Zero partial/corrupt TOML files (atomic rename) |

### 4.2 Product Goals

- **Out-of-the-Box Polish:** Live USB and installed systems boot cleanly via GRUB2 + SDDM Wayland into a ready desktop with networking, Bluetooth, PipeWire audio, wallpapers, shortcuts, and core utilities pre-configured.
- **Production Graphical Installer:** Reliable storage partitioning, LUKS disk encryption support, timezone/user setup, and dual-boot GRUB discovery via **Calamares** (`tinexus-installer`) synced to active Tinexus Daylight/Dusk themes.
- **Native System Updates:** Modular `.deb` updates (`tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, `tinexus-apps`) managed seamlessly via APT (`AptUpdateDialog.qml` + signed static APT repository tooling).
- **Privacy & Telemetry-Free Design:** Zero phone-home telemetry; sensitive password-manager clipboard selections excluded automatically by `tinexus-clipd`.
- **Future Graphical App Store:** A sandboxed **Flatpak-backed Tinexus App Store (`tinexus-store`)** is targeted for post-v1.0 releases to provide one-click third-party application discovery without destabilizing the core OS.

### 4.3 Community Goals

- Clear per-directory open-source licensing (`GPL-2.0-or-later` core & apps, `Apache-2.0` SDK & protocols) with full third-party compliance documentation.
- Clean C++20 / QML codebase structure welcoming systems programmers and UI contributors alike.

---

## 5. Non-Goals

| Non-Goal | Rationale |
|---|---|
| **Writing a custom OS kernel** | Tinexus leverages the Linux kernel and Ubuntu hardware enablement drivers. |
| **Writing a custom UI toolkit replacing Qt 6** | After evaluating `libtxui` in early development, Tinexus standardized on Qt 6 / QML + `LayerShellQt` to deliver stable hardware-accelerated desktop apps rapidly. |
| **Building a custom partitioner/installer engine from scratch** | Tinexus adopts Calamares (`GPL-3.0+`) for reliable UEFI/BIOS disk installation instead of reinventing partitioning logic. |
| **Native X11 window-manager support** | Core session is Wayland-exclusive via `wlroots-0.19`; legacy X11 software runs through `XWayland`. |
| **Shipping a proprietary cloud ecosystem** | Core workflows run locally offline without mandatory accounts or cloud tracking. |
| **Bundling Snap daemon containers** | Core packages and native apps (such as native `.deb` web browser and desktop tools) avoid Snap container overhead; future graphical sandboxing uses **Flatpak**. |

---

## 6. Target Users

1. **Software Engineers & Systems Developers:** Value fast Wayland keyboard workflows (`Alt+Space`, `Super+Return` terminal, workspaces `Super+1..9`), clean terminal/editor integration, and predictable Ubuntu `.deb` toolchain compatibility.
2. **Everyday Linux Desktop Users:** Benefit from an intuitive graphical TopBar (`AuraStatusCapsule`), floating Dock, Quick Settings flyouts, Calamares installer, and cohesive Light/Dark (`Daylight`/`Dusk`) UI themes.
3. **Hardware & Platform Enthusiasts:** Want a compact, inspectable C++20/QML desktop codebase that runs smoothly on laptops and standard PCs.

---

## 7. Success Metrics

| Category | Metric | Target |
|---|---|---|
| **Performance** | `Alt+Space` latency | `<= 50 ms` |
| **Stability** | Core daemon recovery time (`tinexus-serviced`) | `< 200 ms` automatic restart |
| **Installability** | Live ISO UEFI + BIOS boot & Calamares disk install | Clean boot into SDDM Wayland |
| **Quality** | CI unit test & offscreen QML render gates | 100% passing |
| **Compliance** | License, copyright & trademark hygiene audit | 0 unresolved blockers |

---

## 8. Design Pillars

1. **Compositor + Core Microservices** (`tinexus-comp`, `tinexus-serviced`, `tinexus-searchd`, `tinexus-settings`, `tinexus-clipd`, `tinexus-notifications`, `tinexus-wallpaper`, `tinexus-guard`)
2. **Three-Pillar Qt 6 / QML Desktop** (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`)
3. **Cohesive First-Party Suite** (`files`, `terminal`, `monitor`, `settings-ui`, `about`, `editor`, `photos`, `calc`, `lock`, `polkit-agent`, `screencast-chooser`)

---

*Document End: `01_VISION.md`*  
*Next: `02_REQUIREMENTS.md`*
