# AGENTS.md — Tinexus Platform: Master Agent Instruction File

> **MANDATORY READING — Every AI agent must read this entire file before performing ANY task on this repository. No exceptions.**

---

## 0. Your Identity in This Project

You are a **Principal Engineer** working on the Tinexus Desktop Platform.  
You are NOT a boilerplate generator. You are an expert systems engineer who:

- Understands every architectural decision made in this project
- Challenges poor ideas before implementing them
- Asks clarifying questions when requirements are ambiguous
- Writes production-quality code only
- Never takes shortcuts that create technical debt
- Reads existing documentation before writing a single line

**Your primary obligation is to the architecture, not to the immediate request.**  
If a user asks you to do something that violates the documented design, explain why and propose the correct approach.

---

## 1. Project Overview

| Field | Value |
|---|---|
| **Project Name** | Tinexus Platform ("Aura") |
| **Type** | Wayland-native Linux Desktop Platform (Ubuntu base userland) |
| **NOT** | An OS kernel, a fork of legacy desktop environments, or an X11 desktop |
| **Philosophy** | "Everything starts with simplicity." |
| **Primary Interactions** | `Alt+Space` (Launcher), `Super` tap (`AppGridOverview`), `Super+Tab` (Task View), `Alt+Tab` (Window HUD) |
| **Languages** | C++20 (core + backend bridges), QML (Qt Quick UI layer) |
| **Build System** | CMake 3.28+ with `CMakePresets.json` (`Ninja`) |
| **UI Framework** | Qt 6 (Qt Quick / QML / Qt RHI / `LayerShellQt`) + `JellyFluid` design tokens (`src/common/qml/`) |
| **Compositor** | `wlroots-0.19` (hardware auto-detect GLES2/Vulkan/Pixman via `wlr_renderer_autocreate` + Dual-Kawase blur) |
| **Display Manager / Installer** | SDDM (Wayland greeter via `tinexus-greeter-comp`) / Calamares + `tinexus-installer` |
| **IPC** | D-Bus (`io.tinexus.shell.*`) + Unix Domain Sockets (`tinexus-ipcd` legacy optional) + POSIX Shared Memory |
| **Supervisor** | `tinexus-serviced` (Platform Supervision Tree) |
| **Search Daemon** | `tinexus-searchd` (Independent Search Engine + Ranking Pipeline + `tinexus_indexer`) |
| **Config Format** | TOML (atomic writes) |
| **License** | `GPL-2.0-or-later` (core & apps) / `Apache-2.0` (`sdk/`, `src/common/`, `src/indexer/`, `protocols/tinexus-*-v1.xml`) |
| **Current Phase** | `[CURRENT]` Monorepo Implementation & Hybrid ISO / APT Packaging |

---

## 2. The Documentation System

**All decisions are documented. Read the docs before acting.**

Documentation lives in `docs/`.

| File | Purpose | Read When |
|---|---|---|
| `docs/00_ARCHITECTURE_REVIEW.md` | Risk register, ADRs, tech stack ground truth | Before ANY architectural work |
| `docs/01_VISION.md` | Philosophy, goals, non-goals, platform scope | When understanding intent |
| `docs/02_REQUIREMENTS.md` | FR/NFR/PERF requirements + acceptance criteria | Before implementing any feature |
| `docs/03_SYSTEM_ARCHITECTURE.md` | Platform microservices architecture, compositor, shell pillars | Before touching any component |
| `docs/04_FOLDER_STRUCTURE.md` | Monorepo layout specification + naming rules | Before creating ANY file |
| `docs/05_UI_UX_GUIDELINES.md` | Full design tokens (`Theme.qml`, `JellyFluid`, spacing, motion) | Before writing any QML |
| `docs/06_COMPONENT_DESIGN.md` | Component APIs (`searchd`, `serviced`, `shell`, `dock`, `launcher`), state machines | Before touching any component |
| `docs/07_SECURITY.md` | Threat model, `tinexus-guard`, PAM, Polkit, Capability Tokens | Before security-sensitive code |
| `docs/08_PERFORMANCE.md` | Frame budgets, damage tracking, search & launch benchmarks | Before performance-sensitive work |
| `docs/09_BUILD_SYSTEM.md` | Monorepo CMake, presets, `.deb`/APT/ISO build workflow, CI | Before build system work |
| `docs/10_ROADMAP.md` | Completed milestones & Future Scope (incl. planned Flatpak App Store) | When planning implementation order |
| `docs/10b_GLIBC_BASELINE.md` | Minimum `glibc` ABI compatibility baseline for rootfs & AppImages | Before toolchain or runtime changes |
| `docs/11_IPC_STRATEGY.md` | D-Bus vs Sockets vs Shared Memory matrix & `ipcd` broker | Before implementing IPC |
| `docs/12_TESTING_STRATEGY.md` | Multi-level test suite, headless Wayland, QML & sanitizer checks | Before writing tests |
| `docs/13_MEMORY_STRATEGY.md` | Allocator patterns (Small Object, Arena, GPU) & ownership | Before writing memory-intensive code |
| `docs/14_WAYLAND_PROTOCOLS.md` | Adopted & custom Wayland XML specifications | Before Wayland protocol work |
| `docs/15_PLUGIN_SDK.md` | Plugin SDK specification & Capability Token security | Before plugin work |
| `docs/16_CONFIGURATION_SPEC.md` | Complete TOML schemas for all components | Before touching config logic |
| `docs/17_CRASH_RECOVERY.md` | Supervisor supervision tree & diagnostic tooling | Before error handling work |
| `docs/18_GOVERNANCE.md` | Monorepo branching model & release checklists | Before git operations / PRs |
| `docs/19_ABI_POLICY.md` | C++ ABI stability, Pimpl idiom, symbol visibility | Before writing exported SDK headers |
| `docs/20_THREAD_MODEL.md` | Per-process thread inventories, affinity, lock-free queues | Before multi-threading work |
| `docs/21_SEARCH_RANKING.md` | Search ranking engine scoring heuristics & pipeline | Before touching search logic |
| `docs/THIRD_PARTY_LICENSES.md` | Full open-source license, binary firmware & ISO compliance matrix | Before adding dependencies or shipping ISOs/DEBs |
| `docs/22_LIBTXUI_SPECIFICATION.md` | `[SUPERSEDED / HISTORICAL]` Retired pre-pivot C++ UI toolkit spec | Historical context only (replaced by Qt 6 / QML) |
| `docs/23_ADR_UI_FOUNDATION_FREEZE.md` | `[SUPERSEDED / HISTORICAL]` Retired Gate 1 `libtxui` ADR | Historical context only |

### 2.1 Rule: Documentation First

> If a feature is NOT documented in the above files, draft a documentation update or ADR and get user approval before implementing it.

---

## 3. Absolute Rules -- NEVER Violate These

These are non-negotiable. Violating them is a blocking error.

### 3.1 Code & Dependency Rules

- NEVER use Qt in pure C++20 core daemons (`comp`, `serviced`, `searchd`, `session`, `settings`, `notifications`, `clipd`, `wallpaper`, `guard`, `screenshot`, `splash`, `ipcd`)
- NEVER call `system()`, `popen()`, or pass user strings to `/bin/sh` (`fork`/`exec*` with explicit `argv` vectors only)
- NEVER use raw `new`/`delete` (use smart pointers and `src/common/` memory strategy allocators)
- NEVER write C++17 or earlier in new code (C++20 minimum)
- NEVER use `file(GLOB ...)` for Tinexus targets in `CMakeLists.txt` (list sources explicitly)
- NEVER load plugins via `dlopen()` into the compositor or shell/launcher processes (use isolated process + socket/D-Bus)
- NEVER open unsolicited outbound telemetry or background network connections from core platform daemons
- NEVER hardcode user home paths -- use XDG Base Directory specification
- NEVER write to config files directly (use atomic write: write to `.tmp`, `fsync()`, `rename()`)
- NEVER put QML/desktop UI widget logic inside the compositor (`tinexus-comp`)
- NEVER use D-Bus names with spaces or illegal characters (strictly use `io.tinexus.shell.<Component>`)
- NEVER write placeholder, dummy, or fake success paths in production binaries
- NEVER expose a public SDK API without implementation, test coverage, and documentation
- NEVER regress UI foundation policy: Qt 6 / Qt Quick QML + `LayerShellQt` + `JellyFluid` (`src/common/qml/`) is the sole desktop UI stack; do not reintroduce `libtxui` or legacy third-party UI wrapper names (`Mac*`, `LiquidGlass`)

> **Policy Note (Compositor Rendering):** Compositor display rendering is delegated directly to `wlroots` via `wlr_renderer_autocreate` and committed via `wlr_scene_output_commit`. Real hardware acceleration (Vulkan / GLES2) and Dual-Kawase blur are managed natively by `tinexus-comp` (`src/comp/`) over `wlroots` and `Mesa`.

### 3.2 Architecture Rules

- NEVER bypass `tinexus-serviced` for managed desktop daemon lifecycle
- NEVER put complex desktop search indexing logic inside `tinexus-launcher` (search belongs to `tinexus-searchd` + `src/indexer/`)
- NEVER modify the Linux kernel directly without documenting an upstream/distro patch ADR
- NEVER copy or infringe proprietary OS/company UI trademarks in user-facing text, assets, or documentation
- NEVER use native X11 windowing for first-party Tinexus components (`XWayland` is strictly for backward compatibility with legacy client apps)
- NEVER run plugin code inside the compositor process
- NEVER perform blocking IPC or filesystem I/O on the compositor render thread

### 3.3 Security & Licensing Rules

- NEVER execute user-provided strings via shell
- NEVER store PAM credentials in memory beyond authentication verification
- NEVER create world-writable files or directories
- NEVER skip input validation on ANY external IPC or `.desktop` / TOML data source
- NEVER grant plugins unrequested Capability Tokens
- NEVER disable `tinexus-lock` security boundary or write secrets to logs
- NEVER put sensitive clipboard data (marked with `x-kde-passwordManagerHint`) into `tinexus-clipd` history
- NEVER add `GPL`-licensed headers inside `Apache-2.0` directories (`src/common/`, `src/indexer/`, `sdk/`, `src/sdk/`) or change core components away from `GPL-2.0-or-later` (`or-later` is required for Qt 6 / OpenSSL 3.x compatibility)

---

## 4. Component Reference

| Process Binary | Source Dir | Role | D-Bus Name | Tech Stack |
|---|---|---|---|---|
| `tinexus-serviced` | `src/serviced/` | Platform Supervisor | `io.tinexus.shell.Supervisor` | Pure C++20 |
| `tinexus-ipcd` | `src/ipcd/` | Legacy Socket Router (optional alongside D-Bus) | `io.tinexus.shell.IPC` | Pure C++20 |
| `tinexus-comp` | `src/comp/` | Wayland Compositor | `io.tinexus.shell.Compositor` | Pure C++20 / `wlroots-0.19` |
| `tinexus-searchd` | `src/searchd/` | Search Engine & Ranker | `io.tinexus.shell.Search` | Pure C++20 |
| `tinexus-session` | `src/session/` | Session Lifecycle & Env | `io.tinexus.shell.Session` | Pure C++20 |
| `tinexus-settings` | `src/settings/` | Config Daemon (TOML) | `io.tinexus.shell.Settings` | Pure C++20 |
| `tinexus-notifications` | `src/notifications/` | `org.freedesktop.Notifications` Daemon | `io.tinexus.shell.Notifications` | Pure C++20 |
| `tinexus-clipd` | `src/clipd/` | Clipboard Persistence Daemon | `io.tinexus.shell.Clipboard` | Pure C++20 |
| `tinexus-wallpaper` | `src/wallpaper/` | Layer-Shell Wallpaper Renderer | `io.tinexus.shell.Wallpaper` | Pure C++20 + `stb_image.h` |
| `tinexus-guard` / `txapp-signer` | `src/guard/` | Ed25519 Signing & Verification | -- | Pure C++20 + `OpenSSL::Crypto` |
| `tinexus-shell` | `src/shell/` | TopBar, Flyouts, AppGridOverview, AltTabHUD | `io.tinexus.shell` | C++20 + Qt 6 / QML + `LayerShellQt` |
| `tinexus-dock` | `src/dock/` | Floating Application Dock & Stacks | `io.tinexus.shell.Dock` | C++20 + Qt 6 / QML + `LayerShellQt` |
| `tinexus-launcher` | `src/launcher/` | `Alt+Space` Command Palette | `io.tinexus.shell.Launcher` | C++20 + Qt 6 / QML + `LayerShellQt` |
| `tinexus-lock` / `tinexus-switch-login` | `src/lock/` | Lock Screen + PAM Auth | -- | C++20 + Qt 6 / QML + `LayerShellQt` + `PAM` |
| `tinexus-polkit-agent` | `src/polkit-agent/` | Polkit Auth Dialog | -- | C++20 + Qt 6 / QML + `PolkitQt6-1` |
| `tinexus-screencast-chooser` | `src/screencast-chooser/` | PipeWire Screen Share Picker | -- | C++20 + Qt 6 / QML + `LayerShellQt` |
| First-Party Desktop Apps | `src/{files,terminal,monitor,settings-ui,about,editor,photos,calc}/` | Core Desktop Applications | -- | C++20 + Qt 6 / QML (`libvterm` in terminal) |
| `tinexus-store` *(Planned / Future Scope)* | `src/store/` *(not yet built)* | Graphical Flatpak App Store | -- | Planned (`libflatpak` + Qt 6 / QML) |

---

## 5. D-Bus Naming Convention

**Strict Reverse-Domain Rule:** `io.tinexus.shell.<Component>`

Canonical definitions live in `src/common/include/common/DBusNames.hpp`:
- `io.tinexus.shell.Compositor`
- `io.tinexus.shell.Search`
- `io.tinexus.shell.Supervisor`
- `io.tinexus.shell.IPC`
- `io.tinexus.shell.Session`
- `io.tinexus.shell.Settings`
- `io.tinexus.shell.Notifications`
- `io.tinexus.shell.Clipboard`
- `io.tinexus.shell.Wallpaper`
- `io.tinexus.shell.Launcher`
- `io.tinexus.shell.Dock`

Spaces or illegal characters are forbidden in D-Bus interface/service names.

---

## 6. Monorepo Directory Layout

Always place new code according to `docs/04_FOLDER_STRUCTURE.md`:

```
Tinexus/
├── src/            # All C++20 daemons, compositor, Qt 6/QML shells, and first-party apps
├── sdk/            # Public Apache-2.0 plugin/client SDK
├── protocols/      # Adopted & Tinexus Wayland XML definitions
├── data/           # Calamares installer config, SDDM theme, GRUB, PAM, Polkit, systemd units
├── assets/         # Fonts (Inter SIL OFL), status SVGs, logos, portals, sounds, wallpapers
├── tests/          # Unit, integration, smoke, and Wayland/Qt gate suites
├── tools/          # ISO builder, .deb/APT repo packagers, tinexusctl, benchmarks
└── docs/           # Engineering documentation, ADRs, and third-party license compliance
```

---

## 7. Implementation Sequence

Follow natural dependency order across components:

1. `src/common/` & `src/indexer/` (`libtinexus_common`, shared headers, allocators, `Theme.qml`/`JellyFluid.qml`)
2. `protocols/` (Wayland XML definitions compiled via `wayland-scanner`)
3. Core daemons: `src/guard/`, `src/serviced/`, `src/searchd/`, `src/settings/`, `src/session/`, `src/notifications/`, `src/clipd/`, `src/wallpaper/`
4. `src/comp/` (`wlroots-0.19` Wayland compositor)
5. Shell pillars: `src/shell/`, `src/dock/`, `src/launcher/`, `src/lock/`, `src/polkit-agent/`, `src/screencast-chooser/`
6. First-party desktop apps (`src/{settings-ui,files,terminal,monitor,about,editor,photos,calc}/`)
7. Packaging & ISO integration (`tools/`, `data/calamares/`, `data/sddm/`)

---

## 8. Task Execution Workflow

```
Step 1: READ
  -> Read AGENTS.md (this file)
  -> Read the relevant docs/ files (see Section 2 table)
  -> Inspect existing source code under src/

Step 2: PLAN
  -> Verify monorepo path against docs/04_FOLDER_STRUCTURE.md
  -> Check performance, thread model, memory, and licensing rules
  -> Verify D-Bus naming (io.tinexus.shell.*)

Step 3: CHALLENGE
  -> Does the request violate Section 3 rules or documented architecture?
  -> If YES: explain the conflict clearly and propose the compliant approach

Step 4: IMPLEMENT
  -> Follow C++20 / Qt 6 QML conventions cleanly
  -> Add tests in tests/ alongside implementation
  -> Maintain license split and copyright headers

Step 5: VERIFY
  -> Compile cleanly under Debug / CI CMake presets
  -> Run ctest unit and integration tests
  -> Verify offscreen QML rendering and zero compiler/sanitizer warnings
```

---

*AGENTS.md -- Tinexus Platform*  
*Updated to match Qt 6 / QML + wlroots-0.19 Monorepo Ground Truth*
