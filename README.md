<p align="center">
  <img src="assets/logo/tinexus-logo-256.png" alt="Tinexus OS Logo" width="128" height="128" />
</p>

<h1 align="center">Tinexus OS ("Aura")</h1>

<p align="center">
  <strong>Wayland-native Linux desktop platform built in C++20, <code>wlroots</code>, and Qt 6 / QML on an Ubuntu base.</strong><br/>
  C++20 Core Daemons (<code>GPL-2.0-or-later</code>) &bull; Apache-2.0 SDK &amp; Protocols &bull; Wayland Desktop Shell (<code>JellyFluid</code> UI)
</p>

---

## Project Philosophy

**"Everything starts with simplicity."**

Tinexus OS is an independent desktop operating system distribution centered on a lightweight custom Wayland compositor (`tinexus-comp`), a multi-process supervision tree (`tinexus-serviced`), an intent-driven command palette (`Alt+Space`), and a unified hardware-accelerated QML visual language (`JellyFluid`).

Core principles:
- **Strict Process Isolation:** The compositor, supervision tree, search engine, clipboard daemon, notifications, settings daemon, and Qt 6 / QML desktop shells run in separate processes with least-privilege boundaries.
- **Qt-Free Core Daemons:** `tinexus-comp`, `tinexus-serviced`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-session`, `tinexus-guard`, and `tinexus-screenshot` are written in pure C++20 without Qt dependencies.
- **Hardware-Accelerated Qt 6 / QML Desktop:** Interactive shell surfaces (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-screencast-chooser`) and core desktop applications leverage Qt Quick (Qt RHI), `LayerShellQt`, and Dual-Kawase compositor backdrop blur.
- **Zero Telemetry:** No analytics, crash uploaders, or background network telemetry inside core platform binaries.

---

## Implemented Architecture & Workspace Layout

| Layer | Binary / Directory | Tech Stack | Role |
|---|---|---|---|
| **Compositor** | `tinexus-comp` (`src/comp/`) | C++20, `wlroots-0.19`, DRM/GBM/EGL/Vulkan, `xkbcommon`, `libinput`, `XWayland` | Wayland compositor, damage tracking, Dual-Kawase blur, workspace management, server-side decorations (`SSD`), and shortcut routing. |
| **Platform Core Daemons** | `tinexus-serviced`, `tinexus-session`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-guard`, `tinexus-screenshot`, `tinexus-splash`, `tinexus-ipcd` | Pure C++20, `sd-bus`, POSIX Sockets/SHM, `OpenSSL::Crypto`, `stb_image.h` | Supervision tree, XDG/systemd session orchestration, local trigram/prefix search ranking, TOML atomic config persistence, notifications, Wayland clipboard persistence (`wlr-data-control`), dynamic wallpapers, and Ed25519 signing/verification. |
| **Desktop Shell Pillars** | `tinexus-shell` (`src/shell/`), `tinexus-dock` (`src/dock/`), `tinexus-launcher` (`src/launcher/`) | C++20, Qt 6 / QML, `LayerShellQt` | Top bar (`TopBar`, `AuraStatusCapsule`, quick control flyouts, notification center, clipboard popover, `AppGridOverview`, `AltTabHudWindow`), floating application dock (`Stacks`, toplevel tracking), and `Alt+Space` command palette. |
| **Security & Login UI** | `tinexus-lock`, `tinexus-switch-login` (`src/lock/`), `tinexus-polkit-agent` (`src/polkit-agent/`), `tinexus-screencast-chooser` (`src/screencast-chooser/`), SDDM Greeter (`data/sddm/`) | C++20, Qt 6 / QML, `LayerShellQt`, `Linux-PAM`, `PolkitQt6-1` | Wayland session lock (`ext-session-lock-v1`), SDDM Wayland greeter, privilege escalation agent, and PipeWire screencast selector. |
| **First-Party Apps** | `tinexus-files`, `tinexus-terminal`, `tinexus-monitor`, `tinexus-settings-ui`, `tinexus-about`, `tinexus-edit`, `tinexus-photos`, `tinexus-calc`, `tinexus-user-admin` | C++20, Qt 6 / QML (`libvterm` for Terminal) | Core file browser, GPU/PTY terminal emulator, system/process monitor, unified system settings, hardware/OS profiler, text editor, image viewer, and calculator. |
| **Libraries, SDK & Protocols** | `src/common/`, `src/indexer/`, `sdk/`, `protocols/` | C++20 (`Apache-2.0`), Wayland XML | Shared OS/IPC/UI helpers (`libtinexus_common`), `.desktop` parser, developer SDK (`libtinexus-sdk`), and custom Wayland protocols (`tinexus-*-v1.xml`). |
| **Installer, Packaging & Tools** | `data/calamares/`, `tools/package_tinexus_debs.sh`, `tools/build_apt_repo.sh`, `tools/build_release_iso.sh`, `tools/tinexusctl/`, `tools/tinexus-comp-inspector/` | Calamares (`GPL-3.0+`), `dpkg-deb`, `apt-ftparchive`, GRUB2, Bash | Live/installed hybrid UEFI+BIOS ISO builder, Calamares + theme-aware `tinexus-installer`, modular `.deb` packager, and signed static APT repository generator. |

---

## Primary Keyboard & Shell Interactions

Configured via `src/comp/input/shortcut_engine.cpp` and `~/.config/tinexus/shortcuts.toml`:

- `Alt+Space`: Toggle `tinexus-launcher` command palette (apps, system actions, inline calculator)
- Single `Super` key tap: Toggle `AppGridOverview` launcher grid
- `Super+Tab`: Toggle Task View / workspace & window overview
- `Alt+Tab` / `Alt+Shift+Tab`: Interactive MRU window switcher HUD (`AltTabHudWindow`)
- `Super+V`: Toggle clipboard history popover (`tinexus-clipd`)
- `Super+L`: Lock Wayland session (`tinexus-lock`)
- `Super+1..9` / `Super+Ctrl+Left|Right`: Switch virtual workspaces
- `Super+Left|Right|Up|Down|F`: Snap, maximize, restore, and fullscreen active window
- `Super+Return` / `Super+E`: Launch `tinexus-terminal` / `tinexus-files`
- `Print` / `Shift+Print` (`Super+Shift+3|4`): Fullscreen or interactive region screenshot (`tinexus-screenshot`)

---

## Scope & Roadmap Status

### Currently Implemented
- `wlroots-0.19` Wayland compositor with `XWayland` rootless support and Dual-Kawase blur (`org-kde-kwin-blur`)
- SDDM Wayland greeter and `tinexus-session-start` startup pipeline
- Calamares graphical OS installer with Tinexus branding and Light/Dark theme synchronization
- Three-pillar Qt 6 / QML desktop (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`) built on `JellyFluid` design tokens (`Tinexus Daylight` / `Tinexus Dusk`)
- First-party desktop app suite (`files`, `terminal`, `monitor`, `settings-ui`, `about`, `editor`, `photos`, `calc`)
- Modular `.deb` package generation (`tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, `tinexus-apps`) and GPG-signed APT update repository tooling (`tools/build_apt_repo.sh`, `AptUpdateDialog.qml`)

### Future Scope (Planned -- Not Yet Built)
- **Tinexus App Store (`tinexus-store`) & Flatpak Integration:** Graphical application storefront backed by `Flatpak` / Flathub for sandboxed third-party app discovery and installation. (`src/store/` does not exist yet; current desktop search/launcher resolvers already include readiness hooks for Flatpak `.desktop` exports and AppImage execution via `tx-appimage`.)
- **Out-of-Process Plugin Runtime Expansion:** Full seccomp-BPF sandboxed plugin gallery consuming `sdk/` (`libtinexus-sdk.so`).

---

## Building From Source (Ubuntu 24.04+ / Resolute)

Configure and compile out-of-tree using CMake (`3.28+`) and `Ninja`:

```bash
# Configure using strict Debug / CI presets or Release preset (see CMakePresets.json)
cmake --preset debug
cmake --build --preset debug -j"$(nproc)"

# Run the unit test suite
ctest --test-dir build/debug --output-on-failure -R "unit_test_|test_"
```

Key build options in `CMakeLists.txt`:
- `TINEXUS_ENABLE_SANITIZERS` (Address + Undefined sanitizers in `ci` preset)
- `TINEXUS_WARNINGS_AS_ERRORS` (`-Wall -Wextra -Wpedantic` strict gate)
- `TINEXUS_BUILD_QT_APPS` (toggle Qt 6 UI executables; `ON` by default)
- `ENABLE_LEGACY_IPCD` (legacy socket broker beside standardized `io.tinexus.shell.*` D-Bus interfaces)

### Packaging & Bootable ISO Generation

```bash
# Build modular .deb packages (tinexus-core, tinexus-compositor, tinexus-desktop, tinexus-apps)
bash tools/package_tinexus_debs.sh

# Build a GPG-signed static APT repository under build/apt-repo/
VERSION=1.0.1 TINEXUS_GPG_KEY="team@tinexus.org" bash tools/build_apt_repo.sh

# Build hybrid UEFI + BIOS bootable ISO (requires root/chroot build host)
sudo bash tools/build_release_iso.sh
```

See [docs/09_BUILD_SYSTEM.md](docs/09_BUILD_SYSTEM.md) for complete build dependencies and chroot workflow details.

---

## Documentation Index

Engineering specifications live under [`docs/`](docs/):
- **Architecture & Vision:** [`00_ARCHITECTURE_REVIEW.md`](docs/00_ARCHITECTURE_REVIEW.md), [`01_VISION.md`](docs/01_VISION.md), [`02_REQUIREMENTS.md`](docs/02_REQUIREMENTS.md), [`03_SYSTEM_ARCHITECTURE.md`](docs/03_SYSTEM_ARCHITECTURE.md), [`04_FOLDER_STRUCTURE.md`](docs/04_FOLDER_STRUCTURE.md)
- **Design & Subsystems:** [`05_UI_UX_GUIDELINES.md`](docs/05_UI_UX_GUIDELINES.md), [`06_COMPONENT_DESIGN.md`](docs/06_COMPONENT_DESIGN.md), [`07_SECURITY.md`](docs/07_SECURITY.md), [`08_PERFORMANCE.md`](docs/08_PERFORMANCE.md), [`09_BUILD_SYSTEM.md`](docs/09_BUILD_SYSTEM.md), [`10_ROADMAP.md`](docs/10_ROADMAP.md)
- **Protocols, IPC, SDK & Operations:** [`10b_GLIBC_BASELINE.md`](docs/10b_GLIBC_BASELINE.md), [`11_IPC_STRATEGY.md`](docs/11_IPC_STRATEGY.md), [`12_TESTING_STRATEGY.md`](docs/12_TESTING_STRATEGY.md), [`13_MEMORY_STRATEGY.md`](docs/13_MEMORY_STRATEGY.md), [`14_WAYLAND_PROTOCOLS.md`](docs/14_WAYLAND_PROTOCOLS.md), [`15_PLUGIN_SDK.md`](docs/15_PLUGIN_SDK.md), [`16_CONFIGURATION_SPEC.md`](docs/16_CONFIGURATION_SPEC.md), [`17_CRASH_RECOVERY.md`](docs/17_CRASH_RECOVERY.md), [`18_GOVERNANCE.md`](docs/18_GOVERNANCE.md), [`19_ABI_POLICY.md`](docs/19_ABI_POLICY.md), [`20_THREAD_MODEL.md`](docs/20_THREAD_MODEL.md), [`21_SEARCH_RANKING.md`](docs/21_SEARCH_RANKING.md)
- **Decision Records & Licensing:** [`docs/adr/`](docs/adr/README.md), [`THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md)
- **Historical Archive (Superseded):** [`22_LIBTXUI_SPECIFICATION.md`](docs/22_LIBTXUI_SPECIFICATION.md), [`23_ADR_UI_FOUNDATION_FREEZE.md`](docs/23_ADR_UI_FOUNDATION_FREEZE.md), [`docs/audit/TXUI_AUDIT_2026-09.md`](docs/audit/TXUI_AUDIT_2026-09.md)

---

## Contributing & Security

- Contribution workflow & coding standards: [`CONTRIBUTING.md`](CONTRIBUTING.md)
- Agent engineering rules: [`AGENTS.md`](AGENTS.md)
- Vulnerability reporting & security boundaries: [`SECURITY.md`](SECURITY.md)

---

## Licensing & Third-Party Attribution

Tinexus Platform uses a per-directory open-source license split documented in [`LICENSE`](LICENSE):
- **Core platform daemons, compositor, shell, desktop apps, and tooling:** `GPL-2.0-or-later` (see [`LICENSE-GPL-2.0`](LICENSE-GPL-2.0)).
- **Shared SDKs (`sdk/`, `src/sdk/`, `src/common/`, `src/indexer/`) and Tinexus Wayland protocols (`protocols/tinexus-*-v1.xml`):** `Apache-2.0` (see [`LICENSE-Apache-2.0`](LICENSE-Apache-2.0)).
- **Third-Party Software, Upstream Base, and ISO Redistribution Compliance:** Complete library, protocol, font, firmware, and base OS licensing matrix in [`docs/THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md).

Tinexus OS is an independent open-source distribution built upon the Linux kernel and Ubuntu base packages. Linux is a registered trademark of Linus Torvalds. Ubuntu is a registered trademark of Canonical Ltd.; Tinexus OS is not affiliated with, sponsored by, or endorsed by Canonical Ltd.
