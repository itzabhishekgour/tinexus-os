# Tinexus Architecture Decision Records (ADRs)

All major architectural shifts and non-reversible boundaries in the Tinexus Platform repository are recorded under `docs/adr/`.

---

## Active Core Platform ADRs

| ID | Title | Status | Summary |
|---|---|---|---|
| `0001` | [`0001-service-based-architecture.md`](0001-service-based-architecture.md) | `[ACCEPTED]` | Microservice daemon split (`serviced`, `searchd`, `settings`, `notifications`, `clipd`, `wallpaper`, `comp`) |
| `0002` | [`0002-versioned-ipc-protocol.md`](0002-versioned-ipc-protocol.md) | `[ACCEPTED]` | Versioned binary IPC header (`TNXS`) alongside canonical `io.tinexus.shell.*` D-Bus interfaces |
| `0003` | [`0003-wayland-only-compositor.md`](0003-wayland-only-compositor.md) | `[ACCEPTED]` | Wayland-native compositor (`wlroots-0.19` hardware auto-detect + `XWayland` compatibility) |
| `0004` | [`0004-no-qt-in-core-daemons-policy.md`](0004-no-qt-in-core-daemons-policy.md) | `[ACCEPTED]` | Core daemons stay pure C++20; Qt 6 / QML confined strictly to UI binaries |
| `0005` | [`0005-action-request-protocol.md`](0005-action-request-protocol.md) | `[ACCEPTED]` | Normalized launcher/action dispatch without `/bin/sh` execution |
| `0006` | [`0006-third-party-app-support.md`](0006-third-party-app-support.md) | `[ACCEPTED]` | Ubuntu Resolute `.deb` + `XWayland` + AppImage now; Flatpak Store deferred cleanly |
| `0007` | [`0007-dock-and-aura-layer-shell-margins.md`](0007-dock-and-aura-layer-shell-margins.md) | `[HISTORICAL / PRINCIPLE RETAINED]` | Layer-shell edge margin rules implemented cleanly via `LayerShellQt::Window` |
| `0008` | [`0008-qt6-qml-layershell-pivot.md`](0008-qt6-qml-layershell-pivot.md) | `[ACCEPTED]` | UI stack pivot from retired `libtxui` to Qt 6 / Qt Quick QML + `LayerShellQt` + `JellyFluid` |
| `0009` | [`0009-three-pillar-desktop-and-shortcuts.md`](0009-three-pillar-desktop-and-shortcuts.md) | `[ACCEPTED]` | Three-pillar shell (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`) & `Alt+Space` / `Super` / `Super+Tab` |
| `0010` | [`0010-sddm-wayland-and-calamares-installer.md`](0010-sddm-wayland-and-calamares-installer.md) | `[ACCEPTED]` | SDDM Wayland greeter (`tinexus-greeter-comp`) & Calamares graphical OS installer |
| `0011` | [`0011-deb-apt-ota-and-planned-flatpak-store.md`](0011-deb-apt-ota-and-planned-flatpak-store.md) | `[ACCEPTED]` | Modular `.deb` / GPG APT OTA updates now; `tinexus-store` Flatpak Store in Future Scope |

---

## Superseded / Historical UI Toolkit ADRs (`libtxui`)

Early repository ADRs numbered `0001`–`0005` authored specifically for the retired `libtxui` framework remain on disk strictly for audit provenance (`docs/audit/TXUI_AUDIT_2026-09.md`). They are superseded by [`0008-qt6-qml-layershell-pivot.md`](0008-qt6-qml-layershell-pivot.md):
- [`0001-command-buffer-rendering.md`](0001-command-buffer-rendering.md) -- `[SUPERSEDED]`
- [`0002-render-backend-abstraction.md`](0002-render-backend-abstraction.md) -- `[SUPERSEDED]`
- [`0003-widget-tree-ownership.md`](0003-widget-tree-ownership.md) -- `[SUPERSEDED]`
- [`0004-layout-engine-box-model.md`](0004-layout-engine-box-model.md) -- `[SUPERSEDED]`
- [`0005-theme-engine-tokens.md`](0005-theme-engine-tokens.md) -- `[SUPERSEDED]` (token concepts live on in `src/common/qml/Theme.qml`)
