# ADR 0010: Adoption of SDDM Wayland Greeter & Calamares Installer

> **Status:** `ACCEPTED & IMPLEMENTED`  
> **Applies to:** `data/sddm/`, `tools/tinexus-greeter-comp`, `tools/tinexus-session-start`, `data/calamares/`

---

## Context

Earlier drafts considered a minimal `greetd` login setup and writing a custom `libtxui` graphical OS installer (`tinexus-app-installer`). Writing disk partitioning, GPT/EFI detection, LUKS unlock hooks, user provisioning, timezone configuration, and dual-boot GRUB generation from scratch carries extreme data-loss risk.

---

## Decision

1. **Display Manager -- SDDM on Wayland (`data/sddm/tinexus.conf`):**
   - Run SDDM in Wayland mode using `CompositorCommand=/usr/bin/tinexus-greeter-comp` and `Main.qml` branded login theme (`/usr/share/sddm/themes/tinexus/`).
   - Hand off authenticated sessions cleanly via `/usr/bin/tinexus-session-start`, setting `TINEXUS_DM_AUTHENTICATED=1`, starting `tinexus-comp`, exporting `WAYLAND_DISPLAY`, and spawning `tinexus-serviced`.
   - Retain `data/pam/greetd` legacy unit disabled on installed targets (`data/calamares/scripts/postinstall.sh`).
2. **OS Installer -- Calamares + `tinexus-installer` (`data/calamares/`):**
   - Standardize live ISO disk installation on **Calamares** (`GPL-3.0-or-later`) with Tinexus branding slides (`branding/tinexus/show.qml`), partitioning, LUKS, systemd/GRUB modules (`os-prober` enabled), and post-install setup (`postinstall.sh`).
   - Wrap launch via `data/calamares/scripts/tinexus-installer`, automatically synchronizing Light/Dark (`Daylight`/`Dusk`) QSS stylesheets and JS colors to the live user's active theme before starting Calamares.

---

## Consequences

- Safe, battle-tested disk partitioning and dual-boot UEFI/BIOS installation out of the box.
- Consistent Wayland display initialization from boot greeter (`tinexus-greeter-comp`) through desktop session handoff (`tinexus-comp`).
- Calamares `GPL-3.0-or-later` source correspondence requirements apply when distributing `Tinexus-x86_64.iso` (`docs/THIRD_PARTY_LICENSES.md`).
