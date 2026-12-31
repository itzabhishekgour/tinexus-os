# Changelog

All notable changes to Tinexus OS ("Aura") are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project uses pre-1.0 semantic versioning tracked in [`VERSION`](VERSION).

## [Unreleased]

### Fixed
- **Device Name / local hostname resolution:** `tinexus-core` now depends on `libnss-myhostname` (and `tools/build_release_iso.sh` installs and asserts it) so renaming the computer in Settings -> General -> Device Name resolves cleanly after reboot without touching `/etc/hosts`.
- **In-app updater new dependencies:** `tinexus-apt-upgrade` and Settings update simulation now pass `--with-new-pkgs` to `apt-get upgrade`, so upgrades that introduce a new dependency (such as `libnss-myhostname`) are no longer kept back.
- **Upgrade note for existing installs:** Existing installs on `0.1.0+20261230.888.g386be38` or earlier run `apt-get upgrade` without `--with-new-pkgs` in the older in-app updater, which keeps back `tinexus-core`, `tinexus-compositor`, `tinexus-desktop`, and `tinexus-apps` (only `tinexus-archive-keyring` upgrades) because `tinexus-core` now depends on `libnss-myhostname`. Run `sudo apt update && sudo apt upgrade` once in a terminal to install `libnss-myhostname` and upgrade all 5 packages (after that, the updated in-app updater passes `--with-new-pkgs` automatically).
- Compositor multi-output animation pacing, idle frame-0 tick, Dual-Kawase blur pyramid cache invalidation, and spring overshoot behavior.
- Smooth CSD/SSD/XWayland maximize, unmaximize, and snap frame morphs plus maximized titlebar control hit-testing.
- Wayland lock-screen (`ext-session-lock-v1`) surface isolation, Wayland/launcher socket `0600` permissions, lock fork FD cleanup, and smooth unlock fade-out.
- Wallpaper fractional/integer scale re-rendering, shell SVG `?color=` tint encoding, dock/tray close transitions, and Power/Polkit shadow padding.
- Dirty-tab close confirmation in `tinexus-edit`, continuous rotation & bounds handling in `tinexus-photos`, `Alt+<key>` & UTF-32 selection in `tinexus-terminal`, hidden dotfile filtering & safe trash restore in `tinexus-files`, and `sd_bus_message` leak fixes in core daemons.
- XWayland SSD maximize work-area sizing, Qt5 `qt5ct` theme synchronization for legacy Qt apps, and `Super+V` clipboard auto-paste flow.

## [0.1.0] - 2026-12-03

### Added
- Initial public alpha baseline for Tinexus OS ("Aura").
- Custom C++20 / `wlroots-0.19` Wayland compositor (`tinexus-comp`) with Dual-Kawase blur, XWayland integration, SSD chrome, workspaces, and global shortcuts.
- Pure C++20 platform daemons (`tinexus-serviced`, `tinexus-session`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-screenshot`, `tinexus-splash`, `tinexus-ipcd`).
- Qt 6 / QML + `LayerShellQt` desktop pillars (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-screencast-chooser`).
- First-party desktop applications (`tinexus-files`, `tinexus-terminal`, `tinexus-monitor`, `tinexus-settings-ui`, `tinexus-about`, `tinexus-edit`, `tinexus-photos`, `tinexus-calc`, `tinexus-desktop`).
- Modular `.deb` packager (`tools/package_tinexus_debs.sh`), APT repository tooling (`tools/build_apt_repo.sh`), and hybrid UEFI/BIOS live ISO tooling.
