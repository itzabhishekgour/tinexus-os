<p align="center">
  <img src="assets/logo/tinexus-logo-256.png" alt="Tinexus OS Logo" width="128" height="128" />
</p>

<h1 align="center">Tinexus OS ("Aura")</h1>

<p align="center">
  <strong>Wayland-native Linux desktop platform built in C++20, <code>wlroots-0.19</code>, and Qt 6 / QML on an Ubuntu base.</strong><br/>
  Version <code>0.1.0</code> (Alpha) &bull; Core &amp; Apps (<code>GPL-2.0-or-later</code>) &bull; SDK &amp; Common (<code>Apache-2.0</code>)
</p>

---

<p align="center">
  <img src="assets/screenshots/desktop-overview.png" alt="Tinexus OS (Aura) live Wayland desktop session running Files, Activity Monitor, Settings, About Tinexus, and Tinexus Terminal" width="100%" />
</p>
<p align="center">
  <em>Live ISO session running on <code>tinexus-comp</code> (<code>wlroots-0.19</code>) &amp; Qt 6 / QML (<code>JellyFluid</code>) — Files, Activity Monitor, Settings, About Tinexus, and Tinexus Terminal.</em>
</p>

<details>
<summary>More Live ISO Screenshots (App Grid, TopBar Menu, Launcher, First-Party Apps)</summary>

| | |
|---|---|
| <img src="assets/screenshots/app-grid-overview.png" alt="App Grid and Workspace Overview" /><br/>**Workspace &amp; App Grid Overview (`Super`)** | <img src="assets/screenshots/desktop-logo-menu.png" alt="Desktop TopBar and Tinexus Logo Menu" /><br/>**TopBar &amp; Tinexus Logo Menu** |
| <img src="assets/screenshots/launcher.png" alt="Tinexus Search Command Palette" /><br/>**Command Palette (`Alt+Space`)** | <img src="assets/screenshots/files.png" alt="Tinexus Files in Miller Columns View" /><br/>**Tinexus Files (Miller Columns)** |
| <img src="assets/screenshots/settings-displays.png" alt="Tinexus Settings Displays Page" /><br/>**Tinexus Settings (Displays)** | <img src="assets/screenshots/activity-monitor.png" alt="Tinexus Activity Monitor CPU View" /><br/>**Activity Monitor (CPU Telemetry)** |
| <img src="assets/screenshots/polkit-auth.png" alt="Tinexus Polkit Authentication Dialog" /><br/>**Polkit Authentication Agent** | |

</details>

---

## Status and Known Limitations

- **Release status:** Experimental, source-only (`0.1.0`); no binary ISO image or `.deb` packages are distributed yet (see [`LICENSE`](LICENSE) and [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md#release-blockers)).
- **Target environment:** Built and tested only on Ubuntu 26.04-class (`Resolute`) `x86_64`.
- **Lock screen threat model:** Protects against physical access to a locked session, not against malware running as the same user; the active lock client (`tinexus-lock`) uses layer-shell rather than `ext-session-lock-v1` (see [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md)).
- **Sandboxing:** AppArmor unprivileged user-namespace restriction is off (`apparmor` and profiles are not shipped).
- **AI-assisted asset origins:** Several visual and audio asset sets were created with AI assistance as disclosed in [`assets/logo/LICENSE.txt`](assets/logo/LICENSE.txt), [`assets/wallpaper/LICENSE.txt`](assets/wallpaper/LICENSE.txt), [`assets/sounds/LICENSE.txt`](assets/sounds/LICENSE.txt), [`assets/icons/tinexus-file-icons/LICENSE.txt`](assets/icons/tinexus-file-icons/LICENSE.txt), and [`assets/icons/tinexus-monitor-icons/LICENSE.txt`](assets/icons/tinexus-monitor-icons/LICENSE.txt).
- **Security & full issue list:** Report vulnerabilities privately per [`SECURITY.md`](SECURITY.md) rather than public issues, and see [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md) for the complete list of known limitations.

---

## Overview

**"Everything starts with simplicity."**

Tinexus OS is an independent Wayland desktop distribution built around a custom `wlroots-0.19` compositor (`tinexus-comp`), pure C++20 system daemons supervised by `tinexus-serviced`, an `Alt+Space` command palette (`tinexus-launcher`), and a Qt 6 / QML + `LayerShellQt` desktop shell (`JellyFluid` design tokens).

Key architectural principles:
- **Process Isolation:** Compositor, supervision, search indexing, clipboard history, notifications, settings, wallpaper, lock screen, and shell UI run in separate processes.
- **Qt-Free Core Daemons:** `tinexus-comp`, `tinexus-serviced`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-session`, `tinexus-screenshot`, `tinexus-splash`, `tinexus-ipcd`, and `txapp-signer` (`tinexus-guard` static library) are pure C++20 with zero Qt dependencies.
- **Qt 6 / QML Desktop Layer:** `tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-screencast-chooser`, and first-party desktop apps use Qt Quick (Qt RHI) and `LayerShellQt`.
- **No Unsolicited Telemetry:** Core platform daemons make no background analytics or telemetry connections.

---

## Primary Shortcuts

Configured via [`src/comp/input/shortcut_engine.cpp`](src/comp/input/shortcut_engine.cpp) and `~/.config/tinexus/shortcuts.toml`:

- `Alt+Space`: Toggle `tinexus-launcher` command palette
- `Super` tap: Toggle `AppGridOverview`
- `Super+Tab`: Toggle Task View / workspace overview
- `Alt+Tab` / `Alt+Shift+Tab`: Interactive window switcher HUD (`AltTabHudWindow`)
- `Super+V`: Toggle clipboard history popover (`tinexus-clipd`)
- `Super+L`: Lock Wayland session (`tinexus-lock` via `ext-session-lock-v1`)
- `Super+1..9` / `Super+Ctrl+Left|Right`: Switch workspaces
- `Super+Left|Right|Up|Down|F`: Snap, maximize, restore, and fullscreen active window
- `Super+Return` / `Super+E`: Launch `tinexus-terminal` / `tinexus-files`
- `Print` / `Shift+Print`: Fullscreen or region screenshot (`tinexus-screenshot`)

---

## Project Status

- **Current State:** Pre-1.0 Alpha (`0.1.0`, see [`VERSION`](VERSION) and [`CHANGELOG.md`](CHANGELOG.md)).
- **Implemented:** `tinexus-comp` (`wlroots-0.19` + Dual-Kawase blur + XWayland), pure C++20 daemons, Qt 6 shell/dock/launcher/lock/polkit/screencast UI, first-party apps (`tinexus-files`, `tinexus-desktop`, `tinexus-terminal`, `tinexus-monitor`, `tinexus-settings-ui`, `tinexus-about`, `tinexus-edit`, `tinexus-photos`, `tinexus-calc`, `tinexus-user-admin`), `.deb` packager, APT repo generator, and hybrid UEFI+BIOS ISO scripts.
- **Stubbed / Not Yet Implemented:**
  - `tinexus-store` (`src/store/` does not exist yet; Flatpak/AppImage launcher readiness hooks are present).
  - `sdk/` (`libtinexus-sdk`) and `src/sdk/` remain early scaffolding; see [`docs/COMPONENTS.md`](docs/COMPONENTS.md).

---

## Quick Build

> **Platform Note:** Full builds require **Ubuntu 26.04 (Resolute)** or an equivalent environment providing **`wlroots-0.19`**, **Qt 6**, and **Qt 6 `LayerShellQt`**. Stock **Ubuntu 24.04 LTS** only ships `libwlroots-dev 0.17.x` and Qt 5 `LayerShellQt`, so full compositor/shell targets cannot compile cleanly on stock 24.04 without backported packages. See [`docs/BUILDING.md`](docs/BUILDING.md) for the exact dependency matrix.

```bash
# Out-of-tree CMake configure and build (Ninja when installed, or Unix Makefiles)
cmake -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/debug -j"$(nproc)"

# Run unit tests (or omit -R to run full CTest suite)
ctest --test-dir build/debug --output-on-failure -R "^unit_"
```

CMake options in [`CMakeLists.txt`](CMakeLists.txt):
- `TINEXUS_ENABLE_SANITIZERS` (default `OFF`; `ON` in `ci` preset)
- `TINEXUS_WARNINGS_AS_ERRORS` (default `OFF`; `ON` in `ci` preset)
- `TINEXUS_BUILD_QT_APPS` (default `OFF`; toggles `tests/qt6_popup_test`, while `src/` Qt targets build automatically when Qt 6 is found)
- `TINEXUS_ENABLE_LTO` (default `OFF`; `ON` in `release` preset)
- `BUILD_TESTING` (default `ON`)
- `ENABLE_LEGACY_IPCD` (default `ON` in `src/CMakeLists.txt`)

See [`docs/BUILDING.md`](docs/BUILDING.md) for packaging (`package_tinexus_debs.sh`), APT repo generation (`build_apt_repo.sh`), and ISO build instructions.

---

## Live ISO Credentials & Installed System Security

- **Live ISO default session user:** username `tinexus`, password `tinexus` (with live-session-only `NOPASSWD:ALL` sudo in `/etc/sudoers.d/tinexus-live` and serial debug autologin on `ttyS0`).
- **Installed system:** Calamares removes the live `tinexus` account, `/etc/sudoers.d/tinexus-live`, and `ttyS0` serial autologin via [`data/calamares/scripts/postinstall.sh`](data/calamares/scripts/postinstall.sh), locks `root`, and configures only the user account and password you choose during installation.

---

## Documentation

- Architecture overview: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)
- Build & packaging guide: [`docs/BUILDING.md`](docs/BUILDING.md)
- Component inventory: [`docs/COMPONENTS.md`](docs/COMPONENTS.md)
- Contributing guidelines: [`CONTRIBUTING.md`](CONTRIBUTING.md)
- Changelog: [`CHANGELOG.md`](CHANGELOG.md)
- Code of conduct: [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md)
- Security policy: [`SECURITY.md`](SECURITY.md)
- Third-party licenses: [`docs/THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md)
- Historical specs & superseded ADRs: [`docs/archive/`](docs/archive/)

---

## Licensing & Trademark Notice

Tinexus OS uses a per-directory open-source license split declared in [`LICENSE`](LICENSE):
- Core compositor, daemons, desktop shells, first-party apps, tests, and tooling: **GPL-2.0-or-later** ([`LICENSE-GPL-2.0`](LICENSE-GPL-2.0))
- Shared libraries and public interface directories (`sdk/`, `src/common/`, `src/indexer/`, `protocols/tinexus-*-v1.xml`): **Apache-2.0** ([`LICENSE-Apache-2.0`](LICENSE-Apache-2.0))

Linux is a registered trademark of Linus Torvalds. Ubuntu is a registered trademark of Canonical Ltd.; Tinexus OS is an independent distribution and is not affiliated with, sponsored by, or endorsed by Canonical Ltd.
