# Tinexus Platform -- Principal Architect's Architecture Review & Implementation Ground Truth

> **Document:** `00_ARCHITECTURE_REVIEW.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Reviewer Role:** Principal Systems Architect  
> **Scope:** Full architectural ground truth aligning all specifications with the implemented `src/` monorepo, Qt 6 / QML desktop stack, `wlroots-0.19` compositor, SDDM Wayland login, Calamares OS installer, `.deb`/APT OTA pipeline, and deferred Flatpak App Store scope.

---

## Executive Summary

This document freezes the verified **Ground Truth Architecture** of Tinexus OS ("Aura"): a Wayland-native Linux desktop platform engineered in **C++20** for core daemons and **Qt 6 / QML + `LayerShellQt`** for interactive UI surfaces, built atop an Ubuntu base userland (`resolute` / glibc 2.43 baseline).

This v2.0 review formally records the architectural pivot from early pre-pivot concepts (custom `libtxui` C++ software UI toolkit, `Ctrl+K` global shortcut, `greetd` greeter, and planned custom installer) to the production stack currently compiled and packaged in this repository:

- **UI Pivot Complete:** All shell overlays and first-party desktop applications use **Qt 6 / Qt Quick QML** with **Qt RHI** hardware acceleration, **`LayerShellQt`** layer surfaces, and the **`JellyFluid`** design token system (`src/common/qml/Theme.qml`, `JellyFluid.qml`), replacing the retired `libtxui` experiment.
- **Core Daemons Remain Pure C++20:** `tinexus-comp`, `tinexus-serviced`, `tinexus-searchd`, `tinexus-session`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-guard`, `tinexus-screenshot`, `tinexus-splash`, and legacy optional `tinexus-ipcd` remain free of Qt runtime dependencies.
- **Interaction Model Standardized:** Global command palette uses **`Alt+Space`** (`src/comp/input/shortcut_engine.cpp`), single `Super` key tap opens **`AppGridOverview`**, `Super+Tab` opens **Task View / Workspace Overview**, and `Alt+Tab` drives **`AltTabHudWindow`**.
- **Display Manager, Installer & OTA Distribution:** Boot and installation use **SDDM (Wayland)** with a custom QML greeter theme (`data/sddm/`) and **Calamares** (`data/calamares/` + `tinexus-installer`), while ongoing OS updates use modular `.deb` packages (`tools/package_tinexus_debs.sh`) and a GPG-signed static APT repository (`tools/build_apt_repo.sh`).
- **App Store Deferred to Future Scope:** A graphical **Tinexus App Store (`tinexus-store`)** backed by **Flatpak** is explicitly scoped for future releases (`v1.2+`) and is **not yet implemented** in `src/`.

---

## Table of Contents

1. [Vision Assessment & Shell Paradigm](#1-vision-assessment--shell-paradigm)
2. [Architectural Risk Register & Resolutions](#2-architectural-risk-register--resolutions)
3. [Production Technology Stack Matrix](#3-production-technology-stack-matrix)
4. [Pivot Summary: Historical vs. Production Reality](#4-pivot-summary-historical-vs-production-reality)
5. [Non-Negotiable Engineering Decisions](#5-non-negotiable-engineering-decisions)

---

## 1. Vision Assessment & Shell Paradigm

### 1.1 Architectural Pillars Verified Against Codebase

| Pillar | Status | Verified Implementation |
|---|---|---|
| **Three-Pillar Wayland Desktop** | `[IMPLEMENTED]` | `tinexus-shell` (TopBar, `AuraStatusCapsule`, quick control/calendar/clipboard/notification flyouts, `AppGridOverview`, `AltTabHudWindow`), `tinexus-dock` (anchored app launcher & `wlr-foreign-toplevel-management` window tracker), `tinexus-launcher` (`Alt+Space` command palette). |
| **Pure C++20 Compositor (`tinexus-comp`)** | `[IMPLEMENTED]` | Built on `wlroots-0.19` (`wlr_scene`, `wlr_renderer_autocreate` Vulkan/GLES2/Pixman, `XWayland`, Dual-Kawase blur via `org-kde-kwin-blur`, damage tracking, workspace manager). |
| **Unified Supervision (`tinexus-serviced`)** | `[IMPLEMENTED]` | Manages dependency graph (`dep_graph.cpp`), heartbeat watchdog, restart backoff, power profiles, and D-Bus `io.tinexus.shell.Supervisor`. |
| **Dedicated Search Engine (`tinexus-searchd`)** | `[IMPLEMENTED]` | Runs trigram/prefix ranking pipeline independently of UI, linking `src/indexer/` `.desktop` & Flatpak-path resolver helpers cleanly. |
| **Native First-Party App Suite** | `[IMPLEMENTED]` | Eight Qt 6 / QML applications (`files`, `terminal` with `libvterm`, `monitor`, `settings-ui`, `about`, `editor`, `photos`, `calc`) plus `tinexus-lock`, `tinexus-polkit-agent`, and `tinexus-screencast-chooser`. |
| **Packaging, ISO & OTA Pipeline** | `[IMPLEMENTED]` | `tools/build_release_iso.sh` produces hybrid BIOS/UEFI `Tinexus-x86_64.iso`; `tools/package_tinexus_debs.sh` and `tools/build_apt_repo.sh` generate signed `.deb` OTA streams. |
| **Flatpak App Store (`tinexus-store`)** | `[PLANNED]` | Future Scope (`v1.2+`). Readiness hooks exist in `DesktopEntryResolver.hpp` and `DockModel.cpp`, while `src/store/` does not yet exist. |

### 1.2 Formal Performance Targets (Verified Engineering Contract)

| Metric | Target | Maximum Permissible | Benchmark / Harness |
|---|---|---|---|
| Compositor frame budget (60 Hz) | `<= 16.67 ms` (composite <= 2.5 ms) | `16.67 ms` | `tinexus-comp` frame scheduler + damage tracker |
| Launcher (`Alt+Space`) open time | `<= 50 ms` | `80 ms` | `tools/bench_launcher_open.cpp` |
| Search ranking latency | `<= 5 ms` (10k entries) | `20 ms` | `tools/tinexus-search-bench.cpp` |
| Cold boot to SDDM Wayland greeter | `<= 4.0 s` | `8.0 s` | QEMU/hardware boot verification (`tools/test_boot_matrix.py`) |
| Shell + Core Daemon RSS footprint | `<= 220 MB` aggregate | `350 MB` | Process tree metrics (`tinexus-monitor`) |

---

## 2. Architectural Risk Register & Resolutions

### RISK-001: Compositor Complexity & Hardware Rendering Divergence
- **Problem:** Writing raw Vulkan/DRM modesetting scratch code causes per-GPU maintenance debt and hardware regressions.
- **Resolution:** **[MITIGATED]** `src/comp/` delegates display backend, buffer allocation, and hardware rendering selection natively to `wlroots-0.19` (`wlr_renderer_autocreate` + `wlr_scene_output_commit`), preserving deterministic GLES2/Vulkan/Pixman fallback behavior.

### RISK-002: Custom Toolkit Maintenance Bottleneck (`libtxui` Tax)
- **Problem:** Maintaining a custom widget layout, text-shaping, accessibility, and software rasterizer library (`libtxui`) starved desktop apps of standard UI controls (`TXUI_AUDIT_2026-09.md`).
- **Resolution:** **[RESOLVED via Pivot]** Retired `libtxui` and adopted **Qt 6 / Qt Quick QML + `LayerShellQt`** for all UI clients, unifying design tokens under `src/common/qml/Theme.qml` and `JellyFluid.qml` while keeping non-UI daemons pure C++20.

### RISK-003: Shortcut & Client Focus Collisions
- **Problem:** Early drafts used `Ctrl+K`, which collides directly with web browsers, editors, and terminal line-editing shortcuts.
- **Resolution:** **[MITIGATED]** Standardized on **`Alt+Space`** in `src/comp/input/shortcut_engine.cpp` (`L237-238`), keeping browser/IDE `Ctrl+K` shortcuts unobstructed.

### RISK-004: Third-Party Application Compatibility Without Container Bloat
- **Problem:** Relying exclusively on unreleased container stores blocks real-world Linux app compatibility.
- **Resolution:** **[MITIGATED]** Ubuntu `resolute` `.deb` userland + native `XWayland` + FUSE 3 AppImage runner (`tx-appimage`) handle third-party apps today, leaving the graphical **Flatpak App Store (`tinexus-store`)** cleanly scoped for v1.2+.

### RISK-005: Open-Source License Compatibility Across Mixed Stacks
- **Problem:** Mixing `GPL`, `Apache-2.0` (`OpenSSL 3.x`, SDK), and `LGPL-3.0`/`GPL-3.0` (`Qt 6`, `LayerShellQt`, `Calamares`, `GRUB2`) risks license incompatibility if constrained to `GPL-2.0-only`.
- **Resolution:** **[VERIFIED]** Root `LICENSE` mandates `GPL-2.0-or-later` (`or-later` enables GPLv3 compatibility with Qt 6 and Apache-2.0 OpenSSL) and isolates permissive external interfaces in `Apache-2.0` (`src/common/`, `sdk/`, `src/indexer/`). See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).

---

## 3. Production Technology Stack Matrix

| Domain | Adopted Technology | Rationale |
|---|---|---|
| Core Language | C++20 | Zero-overhead systems programming, `concepts`, `std::span`, memory safety patterns |
| UI Stack | Qt 6 (Quick / QML / Qt RHI) + `LayerShellQt` | Mature hardware-accelerated scene graph, Wayland layer-shell integration, `JellyFluid` shaders |
| Compositor | `wlroots-0.19` + `wayland-server` | Production DRM/KMS/libinput/XWayland/session-lock engine |
| Display Manager | SDDM (Wayland via `tinexus-greeter-comp`) | Reliable PAM multi-user Wayland login handoff |
| OS Installer | Calamares (`GPL-3.0+`) + `tinexus-installer` | Battle-tested partitioning, LUKS encryption, EFI/BIOS GRUB deployment |
| Security & Auth | `Linux-PAM`, `PolkitQt6-1`, `OpenSSL::Crypto` (Ed25519), `SO_PEERCRED` | Kernel-enforced credential separation and binary verification |
| Config Storage | TOML + atomic `write` / `fsync` / `rename` | Human-readable, crash-safe configuration persistence |
| IPC & Bus | D-Bus (`io.tinexus.shell.*` via `sd-bus`/`QtDBus`) + POSIX SHM / Unix Sockets | Standardized introspectable service discovery plus low-latency transfers |
| Package Updates | Modular `.deb` (`dpkg-deb`) + GPG-signed APT (`tools/build_apt_repo.sh`) | Native Ubuntu-compatible OTA updates (`tinexus-core`, `-compositor`, `-desktop`, `-apps`) |

---

## 4. Pivot Summary: Historical vs. Production Reality

| Area | Legacy Pre-Pivot Docs (v1.0/v1.1) | Current Verified Reality (v2.0) |
|---|---|---|
| Desktop UI Toolkit | Custom `libtxui` C++ widget/Pixman engine | Qt 6 / Qt Quick QML + `LayerShellQt` + `JellyFluid` (`src/common/qml/`) |
| Launcher Hotkey | `Ctrl+K` | `Alt+Space` (`Super` tap opens `AppGridOverview`, `Super+Tab` opens Task View) |
| Top Bar & Dock | Minimal empty desktop, no dock by default | Full 3-pillar shell: `tinexus-shell` + `tinexus-dock` + `tinexus-launcher` |
| Display Manager | `greetd` / basic session wrapper | **SDDM Wayland** (`data/sddm/tinexus.conf` + `tinexus-greeter-comp`) |
| OS Installer | Custom `txui` `tinexus-app-installer` | **Calamares** with Light/Dark theme wrapper (`tinexus-installer`) |
| Monorepo Layout | Root component directories (`compositor/`, `launcher/`) | Unified `src/<component>/` monorepo (`29` source targets) |
| App Store | Assumed bundled `tinexus-store` | **Future Scope** (Flatpak-backed `tinexus-store` planned post-v1.0) |

---

## 5. Non-Negotiable Engineering Decisions

1. **Core Daemons Stay Qt-Free:** All non-UI daemons (`src/comp/`, `src/serviced/`, `src/searchd/`, `src/session/`, `src/settings/`, `src/notifications/`, `src/clipd/`, `src/wallpaper/`, `src/guard/`) MUST compile cleanly with pure C++20 and zero Qt headers.
2. **Wayland Protocols Only for Native Apps:** First-party apps render natively on Wayland; `XWayland` is strictly a compatibility bridge for legacy third-party X11 applications.
3. **Out-of-Process Plugin Isolation:** Plugins use `sdk/` (`Apache-2.0`) over Unix sockets/D-Bus and NEVER `dlopen()` into `tinexus-comp` or shell processes.
4. **Preserve Licensing Boundaries:** Keep `GPL-2.0-or-later` on core/UI binaries and `Apache-2.0` on `sdk/` and `src/common/` without introducing incompatible headers.

---

*Document End: `00_ARCHITECTURE_REVIEW.md`*
