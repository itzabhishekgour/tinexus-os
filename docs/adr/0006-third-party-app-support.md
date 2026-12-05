# ADR-006: Third-Party Application Support Strategy

> **Status:** `ACCEPTED & ACTIVE (v2.0 -- Updated for Ubuntu Resolute Base & Future Flatpak Store)`  
> **Date:** 2026-08-09 (Updated: 2026-12-05)  
> **Deciders:** Tinexus Core Team  

---

## Context

To operate cleanly as a daily-driver Linux desktop operating system, Tinexus OS requires compatibility with standard GUI toolkits (Qt, GTK, Wayland/X11 clients), browsers, developer IDEs, multimedia tools, and portable runtimes alongside native Tinexus first-party applications.

Three primary distribution layers were evaluated:
1. **Ubuntu Resolute Base (`debootstrap` + APT `.deb`)** paired with `XWayland` and hardware drivers (`Mesa`, `PipeWire`).
2. **Flatpak + XDG Desktop Portals** for sandboxed third-party graphical application installation.
3. **AppImage FUSE 3 Execution (`tx-appimage`)** for standalone portable upstream packages.

Direct unmediated container Wayland socket bind-mounting without protocol filtering was rejected cleanly due to cross-client input/screen security isolation requirements.

---

## Decision

Tinexus adopts a **two-stage compatibility strategy**:

### Stage 1 (`v1.0` Current Production Architecture): Ubuntu Base + `XWayland` + AppImage Compatibility
1. **Base OS Userland:** Built atop **Ubuntu Resolute (`minbase`)** via `debootstrap` (`tools/build_release_iso.sh`), maintaining the `glibc 2.43` ABI baseline (`docs/10b_GLIBC_BASELINE.md`), APT ecosystem (without Snap container overhead), `Mesa` GPU drivers, `PipeWire`, and `xdg-desktop-portal-{wlr,gtk}`.
2. **Legacy X11 Bridge:** `tinexus-comp` runs rootless **`XWayland`** natively through `wlroots-0.19` for compatibility with X11-only software.
3. **Portable AppImages:** Ships FUSE 3 (`fuse3`, `libfuse3-4`) and `/usr/bin/tx-appimage` (`tools/tinexus-appimage-runner.sh`).
4. **Desktop Portal & Path Readiness:** `DesktopEntryResolver.hpp`, `LauncherBridge`, `DockBridge`, `ShellBridge`, and icon providers already scan both standard XDG paths (`/usr/share/applications`) and Flatpak export paths (`/var/lib/flatpak/exports/...`, `~/.local/share/flatpak/exports/...`).

### Stage 2 (`v1.2+` Future Scope -- Not Yet Built): Graphical Flatpak App Store (`tinexus-store`)
1. Graphical third-party app discovery and sandboxed runtime delivery (`src/store/` / `tinexus-store`) powered by **Flatpak / `libflatpak`** (`LGPL-2.1-or-later`) is deferred explicitly to **Future Scope**.
2. Separating Flatpak App Store delivery from v1.0 ensures the core compositor, three-pillar Qt 6 / QML shell, installer, and `.deb` OTA system reach rock-solid release stability first.

---

## Consequences

### Positive
- Broad compatibility with standard Linux `.deb` applications, Wayland/XWayland clients, and AppImages immediately in `v1.0`.
- Clean separation between system updates (`.deb` / APT via `apt.tinexus.*`) and planned sandboxed desktop apps (Flatpak `tinexus-store`).
- Upstream Debian/Ubuntu copyright and source compliance preserved via `docs/THIRD_PARTY_LICENSES.md`.

### Negative & Obligations
- Larger base ISO footprint than a bare micro-rootfs (`SquashFS` image carries Ubuntu userland and `linux-firmware`).
- ISO distribution must uphold upstream GPL/LGPL source correspondence and Ubuntu trademark separation (`docs/THIRD_PARTY_LICENSES.md`).
