# Tinexus OS Component Inventory

All targets below reflect the actual CMake definitions and source directories in [`src/`](../src/), [`sdk/`](../sdk/), [`protocols/`](../protocols/), [`data/`](../data/), and [`tools/`](../tools/).

## Core Daemons & Compositor (`GPL-2.0-or-later`, Pure C++20)

| Component | Source Dir | Target / Binary | D-Bus Name (`DBusNames.hpp`) | Status |
|---|---|---|---|---|
| Compositor (`TArk Compositor`) | `src/comp/` | `tinexus-comp` | `io.tinexus.shell.Compositor` | Active (`wlroots-0.19`; public display: `Tinexus OS · TArk Compositor`) |
| Supervisor | `src/serviced/` | `tinexus-serviced` | `io.tinexus.shell.Supervisor` | Active |
| Session Manager | `src/session/` | `tinexus-session` | `io.tinexus.shell.Session` | Active |
| Search Engine | `src/searchd/` | `tinexus-searchd` | `io.tinexus.shell.Search` | Active |
| Settings Daemon | `src/settings/` | `tinexus-settings` | `io.tinexus.shell.Settings` | Active |
| Notifications | `src/notifications/` | `tinexus-notifications` | `io.tinexus.shell.Notifications` | Active |
| Clipboard | `src/clipd/` | `tinexus-clipd` | `io.tinexus.shell.Clipboard` | Active |
| Wallpaper | `src/wallpaper/` | `tinexus-wallpaper` | `io.tinexus.shell.Wallpaper` | Active |
| Screenshot | `src/screenshot/` | `tinexus-screenshot` | — | Active |
| Boot Splash | `src/splash/` | `tinexus-splash` | — | Active |
| Legacy IPC Broker | `src/ipcd/` | `tinexus-ipcd` | `io.tinexus.shell.IPC` | Active (`ENABLE_LEGACY_IPCD`) |
| App Signing / Guard | `src/guard/` | `tinexus-guard` (static lib), `txapp-signer` (CLI) | — | Active |

## Desktop Shell & Security UI (`GPL-2.0-or-later`, C++20 + Qt 6 / QML)

| Component | Source Dir | Binary | D-Bus / Protocol | Status |
|---|---|---|---|---|
| Shell Chrome & Flyouts | `src/shell/` | `tinexus-shell` | `io.tinexus.shell` / `LayerShellQt` | Active |
| Dock & Tray Popup | `src/dock/` | `tinexus-dock` | `io.tinexus.shell.Dock` / `LayerShellQt` | Active |
| Command Palette | `src/launcher/` | `tinexus-launcher` | `io.tinexus.shell.Launcher` / `LayerShellQt` | Active |
| Lock Screen & Switcher | `src/lock/` | `tinexus-lock`, `tinexus-switch-login` (SUID) | `ext-session-lock-v1` / PAM | Active |
| Polkit Agent | `src/polkit-agent/` | `tinexus-polkit-agent` | `PolkitQt6-1` | Active |
| Screencast Chooser | `src/screencast-chooser/` | `tinexus-screencast-chooser` | `LayerShellQt` | Active |

## First-Party Applications (`GPL-2.0-or-later`, C++20 + Qt 6 / QML)

| Application | Source Dir | Binary |
|---|---|---|
| Files & Desktop Icons | `src/files/` | `tinexus-files`, `tinexus-desktop` |
| Terminal Emulator | `src/terminal/` | `tinexus-terminal` (`libvterm`) |
| System & Process Monitor | `src/monitor/` | `tinexus-monitor` |
| Settings UI & Users Admin | `src/settings-ui/` | `tinexus-settings-ui`, `tinexus-user-admin`, `tinexus-apt-refresh`, `tinexus-apt-upgrade`, `tinexus-proxy-admin` |
| About System | `src/about/` | `tinexus-about` |
| Text Editor | `src/editor/` | `tinexus-edit` |
| Image Viewer | `src/photos/` | `tinexus-photos` |
| Calculator | `src/calc/` | `tinexus-calc` |
| App Installer | `src/app-installer/` | `tinexus-app-installer` (`libarchive`, `squashfs-tools`; `.deb` via PackageKit `>= 1.3.4-3ubuntu1.1` + polkit, planned final phase) |

## Shared Libraries, SDK & Protocols (`Apache-2.0`)

| Component | Path | Target | Notes |
|---|---|---|---|
| Common Runtime & Theme | `src/common/` | `tinexus_common` | Shared logging, runtime paths, D-Bus names, TOML helpers, `Theme.qml` / `JellyFluid.qml` |
| Desktop Entry Indexer | `src/indexer/` | `tinexus_indexer` | `.desktop` parser & RAM snapshot |
| Public Client SDK | `sdk/` | `tinexus-sdk`, `hello_sdk` | Real POSIX `AF_UNIX` `Client::connect()` lifecycle; `SearchService` and `ActionService` return `ENOTCONN`/`ENOTSUP` pending D-Bus client bindings |
| Wayland Protocol Codegen | `protocols/` | `tinexus_protocols`, `tinexus_protocols_client` | Custom `tinexus-*-v1.xml` + adopted Wayland XMLs |
| UI Helpers | `src/ui_helpers/` | `tinexus_ui_helpers` (`GPL-2.0-or-later`) | Qt 6 icon provider (`TinexusAppIconProvider.hpp`) & Wayland blur helper (`WaylandBlurHelper.hpp`) |

## Planned / Unimplemented

- **`tinexus-store` (`src/store/`):** Planned Flatpak storefront; no implementation exists yet.

## Active TOML Configuration Files

User configs reside under `${XDG_CONFIG_HOME:-~/.config}/tinexus/` and system defaults under `/etc/tinexus/`:
- `settings.toml`
- `shortcuts.toml`
- `dock.toml`
- `compositor.toml`
- `theme.toml`
