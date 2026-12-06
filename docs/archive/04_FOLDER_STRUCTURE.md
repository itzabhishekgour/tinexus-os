# Tinexus Platform -- Monorepo Folder Structure

> **Document:** `04_FOLDER_STRUCTURE.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `00_ARCHITECTURE_REVIEW.md`, `03_SYSTEM_ARCHITECTURE.md`

---

## Table of Contents

1. [Repository Principles](#1-repository-principles)
2. [Repository Root Layout](#2-repository-root-layout)
3. [Source Directory Breakdown (`src/`)](#3-source-directory-breakdown-src)
4. [SDK, Protocols, Data, Assets & Tools (`sdk/`, `protocols/`, `data/`, `assets/`, `tools/`)](#4-sdk-protocols-data-assets--tools)
5. [Documentation Directory (`docs/` & `docs/adr/`)](#5-documentation-directory-docs--docsadr)
6. [Tests Directory (`tests/`)](#6-tests-directory-tests)
7. [Configuration & License Files at Root](#7-configuration--license-files-at-root)
8. [Naming Conventions (C++, QML, D-Bus)](#8-naming-conventions-c-qml-dbus)
9. [Component Dependency Rules](#9-component-dependency-rules)

---

## 1. Repository Principles

1. **Single Monorepo:** All core C++20 daemons, the `wlroots-0.19` compositor, Qt 6 / QML desktop shells, first-party applications, SDK headers, Wayland protocols, packaging scripts, and tests live under one repository so ABI and protocol updates commit atomically.
2. **Explicit CMake Targets:** Every subdirectory maintains an explicit `CMakeLists.txt` listing source files cleanly without `file(GLOB ...)` for Tinexus targets.
3. **Per-Directory License Separation:**
   - Core compositor, daemons, shells, apps, tools, and tests (`src/`, `tools/`, `tests/` unless noted): `GPL-2.0-or-later`.
   - Permissive shared libraries, SDK, indexer parser helpers, and Tinexus XML protocols (`src/common/`, `src/indexer/`, `src/sdk/`, `sdk/`, `protocols/tinexus-*-v1.xml`): `Apache-2.0`.
   - Complete third-party attribution and obligations: [`docs/THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).

---

## 2. Repository Root Layout

```
Tinexus/
├── CMakeLists.txt              # Root build configuration (C++20, warnings/sanitizers, subdirs)
├── CMakePresets.json           # base, debug, release, ci build presets & unit test preset
├── VERSION                     # Single source of truth for platform version string (0.1.0)
├── README.md                   # Project overview, shortcuts, build & packaging guide
├── AGENTS.md                   # Master engineering constraints and workflow instructions
├── CONTRIBUTING.md             # Contributor workflow and style gates
├── SECURITY.md                 # Security policy, contact, and boundary guarantees
├── LICENSE                     # Per-directory licensing overview
├── LICENSE-GPL-2.0             # GNU GPL v2 full text (used as GPL-2.0-or-later)
├── LICENSE-Apache-2.0          # Apache License 2.0 full text
├── .clang-format               # C++ formatting rules
├── .clang-tidy                 # Static analysis configuration
├── .editorconfig               # UTF-8, LF, 4-space indentation defaults
├── .github/workflows/ci.yml    # Automated build & unit test CI pipeline (ubuntu-24.04)
│
├── src/                        # All 29 first-party daemons, libs, shell surfaces & apps
├── sdk/                        # Public Apache-2.0 plugin/IPC client SDK + examples
├── protocols/                  # Adopted upstream + Tinexus Wayland XML protocols
├── data/                       # Calamares, SDDM, GRUB, PAM, Polkit, D-Bus, systemd & sysctl configs
├── assets/                     # Fonts (Inter OFL), status SVGs, logos, portals, sounds, wallpapers
├── tools/                      # ISO builder, .deb & static APT packagers, CLI & bench tools
├── tests/                      # Unit, integration, smoke, and Qt 6 / LayerShell gate tests
└── docs/                       # System specifications, ADRs, audits & license documentation
```

---

## 3. Source Directory Breakdown (`src/`)

All first-party C++20 and Qt 6 / QML modules reside in `src/` (configured via `src/CMakeLists.txt`):

### 3.1 Core Infrastructure & Pure C++20 Daemons (No Qt Dependency)

| Directory | Built Target(s) | License | Responsibility |
|---|---|---|---|
| `src/common/` | `tinexus_common`, `tinexus-hardware-probe` | `Apache-2.0` | Shared utilities (DBus names, logging, memory arenas, lock-free queues, DRM/audio/backlight/net probes, vendored `stb_image.h`/`stb_truetype.h`) and shared QML tokens (`Theme.qml`, `JellyFluid.qml`, `RoundedWindowFrame.qml`, `WindowControls.qml`). |
| `src/comp/` | `tinexus-comp` | `GPL-2.0-or-later` | Wayland compositor (`wlroots-0.19`, XWayland, damage tracking, Dual-Kawase blur, SSD framing, shortcuts, workspace manager). |
| `src/serviced/` | `tinexus-serviced` | `GPL-2.0-or-later` | Platform service supervisor, dependency graph, heartbeat watchdog, `logind` mimic/bridge, power profiles. |
| `src/ipcd/` | `tinexus-ipcd` | `GPL-2.0-or-later` | Legacy/optional high-frequency Unix socket IPC broker (`ENABLE_LEGACY_IPCD`). |
| `src/searchd/` | `tinexus-searchd` | `GPL-2.0-or-later` | Intent detection, query normalization, trigram/prefix ranking pipeline, app/calc/system search providers. |
| `src/indexer/` | `tinexus_indexer` (static lib) | `Apache-2.0` | `.desktop` entry parsing & in-memory snapshot builder consumed cleanly by `tinexus-searchd`. |
| `src/session/` | `tinexus-session` | `GPL-2.0-or-later` | XDG/systemd session environment initialization, autostart ordering, sleep inhibitor. |
| `src/settings/` | `tinexus-settings` | `GPL-2.0-or-later` | TOML configuration persistence daemon (`atomic_write`) & D-Bus config broker (`io.tinexus.shell.Settings`). |
| `src/notifications/` | `tinexus-notifications` | `GPL-2.0-or-later` | `org.freedesktop.Notifications` / `io.tinexus.shell.Notifications` daemon. |
| `src/clipd/` | `tinexus-clipd` | `GPL-2.0-or-later` | Wayland `wlr-data-control` clipboard persistence daemon with sensitive password-hint filtering. |
| `src/wallpaper/` | `tinexus-wallpaper` | `GPL-2.0-or-later` | Layer-shell wallpaper renderer using pure C++20 Wayland SHM + `stb_image.h` + solar crossfading. |
| `src/guard/` | `tinexus-guard`, `txapp-signer` | `GPL-2.0-or-later` | Ed25519 signature validation and payload hashing over `OpenSSL::Crypto`. |
| `src/screenshot/` | `tinexus-screenshot` | `GPL-2.0-or-later` | Headless/Wayland fullscreen and area screen capture helper. |
| `src/splash/` | `tinexus-splash` | `GPL-2.0-or-later` | Early graphical boot framebuffer/DRM splash screen. |
| `src/sdk/` | Interface targets | `Apache-2.0` | Internal SDK interface wiring for first-party consumers. |

### 3.2 Desktop Shell Surfaces (Qt 6 / QML + `LayerShellQt`)

| Directory | Built Target(s) | License | Responsibility |
|---|---|---|---|
| `src/shell/` | `tinexus-shell` | `GPL-2.0-or-later` | TopBar (`TopBar.qml`), `AuraStatusCapsule`, quick flyouts (Wi-Fi, Volume, Brightness, Notifications, Calendar, Clipboard, AuraHub, LogoMenu, APT Update dialog, Power confirmation), `AppGridOverview`, `AltTabHudWindow`. |
| `src/dock/` | `tinexus-dock` | `GPL-2.0-or-later` | Anchored bottom application dock, `wlr-foreign-toplevel` tracker, drag-and-drop & directory Stacks. |
| `src/launcher/` | `tinexus-launcher` | `GPL-2.0-or-later` | `Alt+Space` command palette window communicating with `tinexus-searchd`. |
| `src/lock/` | `tinexus-lock`, `tinexus-switch-login` | `GPL-2.0-or-later` | `ext-session-lock-v1` PAM lock screen and user-switching login helper. |
| `src/polkit-agent/` | `tinexus-polkit-agent` | `GPL-2.0-or-later` | Wayland layer-shell authentication agent linked against `PolkitQt6-1`. |
| `src/screencast-chooser/` | `tinexus-screencast-chooser` | `GPL-2.0-or-later` | Wayland/PipeWire screen and window share selector dialog. |

### 3.3 First-Party Desktop Applications & Planned Future Store

| Directory | Built Target(s) | License | Status / Role |
|---|---|---|---|
| `src/settings-ui/` | `tinexus-settings-ui`, `tinexus-user-admin` | `GPL-2.0-or-later` | Multi-page Qt 6 / QML System Settings application & privileged user helper. |
| `src/about/` | `tinexus-about` | `GPL-2.0-or-later` | System & hardware profiler (`DMI`, CPU, GPU, kernel, OS build details). |
| `src/files/` | `tinexus-files` | `GPL-2.0-or-later` | Dual-mode file browser with tags, async operations, conflict modal, and trash management. |
| `src/terminal/` | `tinexus-terminal` | `GPL-2.0-or-later` | Hardware-rendered PTY terminal emulator backed by `libvterm`. |
| `src/monitor/` | `tinexus-monitor` | `GPL-2.0-or-later` | Live CPU, memory, GPU, network, and process tree monitor. |
| `src/editor/` | `tinexus-edit` | `GPL-2.0-or-later` | Lightweight native Qt 6 / QML text and code editor. |
| `src/photos/` | `tinexus-photos` | `GPL-2.0-or-later` | Native image gallery and photo viewer. |
| `src/calc/` | `tinexus-calc` | `GPL-2.0-or-later` | Scientific & programmer calculator. |
| `src/store/` *(Planned)* | `tinexus-store` | `GPL-2.0-or-later` | **Future Scope (not yet built):** Flatpak-backed graphical application store. |

---

## 4. SDK, Protocols, Data, Assets & Tools

### `sdk/` (`Apache-2.0`)
```
sdk/
├── CMakeLists.txt
├── docs/           # API_REFERENCE.md, GETTING_STARTED.md
├── examples/       # hello_sdk.cpp
├── include/tinexus/
│   ├── actions.hpp
│   ├── client.hpp
│   ├── result.hpp
│   ├── search.hpp
│   └── transport.hpp
└── src/client.cpp
```

### `protocols/`
```
protocols/
├── CMakeLists.txt                                      # Builds tinexus_protocols & tinexus_protocols_client
├── xdg-shell.xml                                       # Upstream standard XDG window management (MIT)
├── wlr-layer-shell-unstable-v1.xml                     # Anchored desktop overlay layers (MIT/ISC)
├── wlr-foreign-toplevel-management-unstable-v1.xml     # Window task tracking (HPND/MIT)
├── wlr-data-control-unstable-v1.xml                    # Clipboard persistence agent protocol (HPND/MIT)
├── org-kde-kwin-blur.xml                               # Client blur region protocol (MIT/X11)
├── tinexus-global-shortcut-v1.xml                      # First-party shortcut registration (Apache-2.0)
└── tinexus-shell-helper-v1.xml                         # First-party workspace/shell event stream (Apache-2.0)
```

### `data/` & `assets/`
- `data/calamares/`: Calamares settings, branding (`branding/tinexus/show.qml`), partitioning/bootloader/users/removeuser modules, `postinstall.sh`, and theme-aware `tinexus-installer`.
- `data/sddm/`: Wayland greeter configuration (`tinexus.conf`) and `Main.qml` login theme.
- `data/systemd/`: Core system & user unit templates (`tinexus-serviced.service`, `tinexus-comp.service`, `tinexus-shell.service`, `tinexus-dock.service`, `tinexus-splash.service`, `sddm.service.d/`, etc.).
- `data/pam/`, `data/polkit/`, `data/dbus/`, `data/dbus-1/`, `data/grub/`, `data/udev/`, `data/sysctl/`, `data/wayland-sessions/`, `data/applications/`: OS integration configs.
- `assets/`: Bundled `Inter` fonts (`SIL OFL 1.1`), status SVG icons, Tinexus logo sizes, `tinexus-portals.conf`, audio feedback `.wav` files, and Daylight/Dusk wallpapers.

### `tools/`
Key operational binaries and scripts:
- **CMake CLI Tools:** `tools/tinexusctl/`, `tools/tinexus-comp-inspector/`, `tools/tinexus-search-bench.cpp`, `tools/bench_launcher_open.cpp`
- **Packaging & ISO Engineering:** `tools/build_release_iso.sh`, `tools/rebuild_desktop_iso.sh`, `tools/package_tinexus_debs.sh`, `tools/build_apt_repo.sh`, `tools/tinexus-bwrap-shim`, `tools/tinexus-appimage-runner.sh`
- **Session Bootstrap & Verification:** `tools/tinexus-session-start`, `tools/tinexus-session-prep`, `tools/tinexus-greeter-comp`, `tools/tinexus-greeter-start`, plus phase gate & runtime E2E test runners.

---

## 5. Documentation Directory (`docs/` & `docs/adr/`)

```
docs/
├── 00_ARCHITECTURE_REVIEW.md       # Ground truth architecture & risk register
├── 01_VISION.md                    # Product vision, goals & non-goals
├── 02_REQUIREMENTS.md              # Functional & non-functional specifications
├── 03_SYSTEM_ARCHITECTURE.md       # Layered design, IPC & rendering architecture
├── 04_FOLDER_STRUCTURE.md          # This document
├── 05_UI_UX_GUIDELINES.md          # JellyFluid visual system & tokens
├── 06_COMPONENT_DESIGN.md          # Internal daemon & shell module designs
├── 07_SECURITY.md                  # Threat model, PAM, Polkit & Guard signing
├── 08_PERFORMANCE.md               # Frame budgets & benchmarking contracts
├── 09_BUILD_SYSTEM.md              # CMake, presets, CI, .deb/APT & ISO builds
├── 10_ROADMAP.md                   # Delivered milestones & Future Scope (Flatpak Store)
├── 10b_GLIBC_BASELINE.md           # Minimum glibc ABI contract (2.43)
├── 11_IPC_STRATEGY.md              # D-Bus, Unix Socket & SHM matrix
├── 12_TESTING_STRATEGY.md          # Unit, integration, smoke & UI QML gates
├── 13_MEMORY_STRATEGY.md           # Allocators, arenas, pools & RAII
├── 14_WAYLAND_PROTOCOLS.md         # Protocol adoption & XML specifications
├── 15_PLUGIN_SDK.md                # Out-of-process plugin sandbox & tokens
├── 16_CONFIGURATION_SPEC.md        # TOML schemas & atomic writes
├── 17_CRASH_RECOVERY.md            # Supervision tree & crash recovery
├── 18_GOVERNANCE.md                # Branching, commits & release checklist
├── 19_ABI_POLICY.md                # v1.x ABI/IPC struct stability policy
├── 20_THREAD_MODEL.md              # Thread inventories & RT scheduling
├── 21_SEARCH_RANKING.md            # Search ranking pipeline & weights
├── THIRD_PARTY_LICENSES.md         # Third-party software, kernel, Ubuntu & ISO compliance audit
├── 22_LIBTXUI_SPECIFICATION.md     # [SUPERSEDED / HISTORICAL] Retired C++ UI toolkit spec
├── 23_ADR_UI_FOUNDATION_FREEZE.md  # [SUPERSEDED / HISTORICAL] Retired Gate 1 ADR
├── audit/
│   └── TXUI_AUDIT_2026-09.md       # [HISTORICAL] Pre-pivot toolkit audit motivating Qt 6 pivot
└── adr/
    ├── README.md                   # Clean ADR index & numbering guide
    ├── 0001-service-based-architecture.md
    ├── 0002-versioned-ipc-protocol.md
    ├── 0003-wayland-only-compositor.md
    ├── 0004-no-qt-in-core-daemons-policy.md
    ├── 0005-action-request-protocol.md
    ├── 0006-third-party-app-support.md
    ├── 0007-dock-and-aura-layer-shell-margins.md
    ├── 0008-qt6-qml-layershell-pivot.md
    ├── 0009-three-pillar-desktop-and-shortcuts.md
    ├── 0010-sddm-wayland-and-calamares-installer.md
    ├── 0011-deb-apt-ota-and-planned-flatpak-store.md
    └── [Legacy SUPERSEDED libtxui ADRs: 0001..0005-*.md]
```

---

## 6. Tests Directory (`tests/`)

```
tests/
├── CMakeLists.txt
├── unit/               # Pure C++ assertions (common, searchd, serviced, comp, launcher, clipd, calc, sdk)
├── integration/        # Runtime & headless Wayland server/client lifecycle tests
├── smoke/              # Input hotplug, panel exclusive zones, damage tracker, session bootstrap
├── tier1_gate/         # LayerShellQt + Wayland desktop shell gate harness
└── qt6_popup_test/     # Qt 6 Wayland popup placement verification
```

---

## 7. Configuration & License Files at Root

| File | Purpose |
|---|---|
| `CMakeLists.txt` | Root CMake 3.28+ project defining C++20, warning/sanitizer targets, `wlroots` detection, and subdirectories (`protocols`, `src`, `sdk`, `tools`, `tests`) |
| `CMakePresets.json` | Presets: `debug`, `release`, `ci`, and `unit` test preset |
| `.clang-format` | LLVM style (`IndentWidth: 4`, `ColumnLimit: 100`) |
| `.clang-tidy` | Static analysis checks (`bugprone`, `modernize`, `performance`, `readability`) |
| `.editorconfig` | 4-space indentation, UTF-8, LF line endings |
| `VERSION` | Canonical version file (`0.1.0`) |
| `LICENSE` / `LICENSE-GPL-2.0` / `LICENSE-Apache-2.0` | Project licensing split and verbatim full license texts |

---

## 8. Naming Conventions (C++, QML, D-Bus)

### 8.1 File Naming

| Type | Convention | Example |
|---|---|---|
| C++ core source / header | `snake_case.cpp` / `snake_case.hpp` | `shortcut_engine.cpp`, `blur_manager.hpp` |
| Qt bridge / model / QML | `PascalCase.{cpp,hpp,qml}` | `LauncherBridge.cpp`, `JellyFluid.qml` |
| Documentation | `NN_TITLE.md` | `03_SYSTEM_ARCHITECTURE.md` |
| Decision Record | `NNNN-slug.md` | `0008-qt6-qml-layershell-pivot.md` |
| Config file | `component.toml` | `settings.toml`, `shortcuts.toml` |
| Systemd unit | `tinexus-name.service` | `tinexus-serviced.service`, `tinexus-comp.service` |

### 8.2 C++ & QML Naming

- **Namespaces:** `tinexus::<module>` (no spaces; never `Tinexus Shell::`)
- **Classes:** `PascalCase` (`WorkspaceManager`, `DockModel`, `ShellBridge`)
- **Constants / Macros:** `UPPER_SNAKE_CASE` (`TINEXUS_DBUS_SERVICE_LAUNCHER`)
- **D-Bus Reverse-Domain Names:** Strictly `io.tinexus.shell.<Component>` (canonical constants in `src/common/include/common/DBusNames.hpp`)

| Service / Role | Canonical D-Bus Bus Name |
|---|---|
| Supervisor | `io.tinexus.shell.Supervisor` |
| Compositor | `io.tinexus.shell.Compositor` |
| Search Engine | `io.tinexus.shell.Search` |
| Session Lifecycle | `io.tinexus.shell.Session` |
| Settings Daemon | `io.tinexus.shell.Settings` |
| Notifications | `io.tinexus.shell.Notifications` |
| Clipboard Daemon | `io.tinexus.shell.Clipboard` |
| Wallpaper | `io.tinexus.shell.Wallpaper` |
| Launcher | `io.tinexus.shell.Launcher` |
| Dock | `io.tinexus.shell.Dock` |
| Legacy IPC Broker | `io.tinexus.shell.IPC` |

---

## 9. Component Dependency Rules

1. `src/common/` has **zero** dependencies on other `src/` module directories (and contains **zero** `GPL` code).
2. `src/comp/` has **zero** dependencies on Qt 6, `src/launcher/`, `src/shell/`, or `src/dock/`.
3. Core daemons (`serviced`, `searchd`, `settings`, `notifications`, `clipd`, `wallpaper`, `session`, `guard`) NEVER link Qt 6.
4. Runtime coordination prefers standardized D-Bus (`io.tinexus.shell.*`) and Wayland protocols over compile-time coupling.

---

*Document End: `04_FOLDER_STRUCTURE.md`*  
*Next: `05_UI_UX_GUIDELINES.md`*
