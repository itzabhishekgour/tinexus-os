# ADR 0011: Modular `.deb`/APT System Updates & Future Flatpak App Store

> **Status:** `ACCEPTED (APT/DEB Active Today; Flatpak Store Scoped for Future Releases)`  
> **Applies to:** `tools/package_tinexus_debs.sh`, `tools/build_apt_repo.sh`, `src/shell/qml/AptUpdateDialog.qml`, Planned `src/store/`

---

## Context

Tinexus OS ships on an Ubuntu Resolute base and requires:
1. Reliable, atomic over-the-air updates for first-party Tinexus OS components (`tinexus-comp`, daemons, Qt 6 shell, native apps) without rebuilding full ISOs for every bug fix.
2. A clear boundary separating base OS package updates from future graphical third-party software discovery.

---

## Decision

1. **System OTA Updates via Modular `.deb` Packages & Signed APT Repository (`[IMPLEMENTED]`):**
   - `tools/package_tinexus_debs.sh` bundles first-party artifacts cleanly into four Debian packages: `tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, and `tinexus-apps`.
   - `tools/build_apt_repo.sh` generates a static GPG-signed APT repository (`dists/stable/main/binary-amd64/`, `Release`, `InRelease`, `Release.gpg`, `tinexus-archive-keyring.gpg`) hostable on static HTTPS / CDN infrastructure.
   - `tinexus-shell` surfaces system package updates cleanly via `AptUpdateDialog.qml`.
2. **Flatpak Graphical App Store (`tinexus-store`) Deferred to Future Scope (`[PLANNED]`):**
   - `src/store/` (`tinexus-store`) is NOT yet implemented in v1.0.
   - Future v1.2+ releases will introduce `tinexus-store` backed by **Flatpak (`libflatpak`)** for sandboxed third-party app discovery, building on existing `.desktop` & icon export path readiness inside `DesktopEntryResolver.hpp`, `DockBridge.cpp`, and `ShellBridge.cpp`.

---

## Consequences

- Base OS packages upgrade cleanly using standard Debian/Ubuntu tooling (`apt update && apt upgrade`) with cryptographic GPG verification.
- Zero premature Flatpak daemon maintenance burden in v1.0, while maintaining clean architectural readiness for v1.2+.
- Both `.deb` system packages and future `libflatpak` (`LGPL-2.1-or-later`) integration remain 100% compatible under Tinexus's `GPL-2.0-or-later` licensing (`docs/THIRD_PARTY_LICENSES.md`).
