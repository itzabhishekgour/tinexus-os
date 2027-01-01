# Tinexus 0.1.0 Stable Release Checklist

Triage of all 62 non-fixed entries in [KNOWN_ISSUES.md](KNOWN_ISSUES.md) on branch `fix/pre-stable-bugs`.

> **Already fixed on this branch (excluded from triage):** `KI-002` (`OVERLAY` exclusive keyboard restriction, `9eadc4c`), `KI-005` (tightened polkit power rules, `e2322c8`), `KI-006` (`ext-session-lock-v1` crash respawn, `44a258d`), `KI-063` (`os-release` diversion verified live, `98ca988`), `KI-068` (`90-tinexus-power.rules` syntax, `5f5590c`), `KI-070` (`ipcd` peer executable auth, `1d38881`), `KI-086` (proxy config rollback, `1bf4967`), `KI-090` (`m_lock_surfaces` UAF), `KI-091` (`wlroots-0.19.2` `shm_buffer_destroy` missing `wlr_buffer_finish`, `533a42c` + `26e3f2d`), plus all earlier `Fixed` entries.

## Triage Categories

- **APT stable blocker:** Must be resolved (or explicitly waived with release notes) before promoting packages from `testing` to `stable` for existing installed users.
- **ISO blocker:** Must be resolved and VM/hardware-verified before publishing a public live/installer ISO (`Tinexus-x86_64.iso`).
- **Later:** Non-blocking polish, deferred features, future optimizations, or broader hardware-matrix coverage tracked for post-0.1.0 releases.
- **Close:** Already fixed, stale, or invalid in current code, with direct evidence. Nothing is closed without code or test evidence.

## Summary Counts

| Bucket | Count | IDs |
|---|---|---|
| **APT stable blocker** | 1 | `KI-067` |
| **ISO blocker** | 8 | `KI-003`, `KI-042`, `KI-048`, `KI-052`, `KI-054`, `KI-058`, `KI-060`, `KI-065` |
| **Later** | 50 | `KI-004`, `KI-007`, `KI-008`, `KI-009`, `KI-010`, `KI-011`, `KI-013`, `KI-014`, `KI-015`, `KI-016`, `KI-017`, `KI-018`, `KI-019`, `KI-021`, `KI-022`, `KI-023`, `KI-024`, `KI-025`, `KI-026`, `KI-027`, `KI-035`, `KI-037`, `KI-045`, `KI-049`, `KI-051`, `KI-056`, `KI-057`, `KI-059`, `KI-062`, `KI-064`, `KI-069`, `KI-071`, `KI-072`, `KI-073`, `KI-074`, `KI-075`, `KI-076`, `KI-077`, `KI-078`, `KI-079`, `KI-080`, `KI-081`, `KI-082`, `KI-083`, `KI-084`, `KI-085`, `KI-087`, `KI-088`, `KI-089`, `KI-092` |
| **Close** | 3 | `KI-001`, `KI-031`, `KI-066` |
| **Total** | **62** | Verified exact 1:1 match against `docs/KNOWN_ISSUES.md` |

## KI-067 Manual Test Steps (APT Stable Blocker)

Run on bare-metal hardware with an external HDMI/DP monitor attached:

1. **Lock client crash while locked with external monitor:**
   - Attach an external monitor, open a visible window on both displays, and lock the session.
   - From a TTY (`Ctrl+Alt+F3`), run `pkill -9 tinexus-lock`.
   - Switch back to the graphical VT: verify **both** monitors remain covered by the opaque black cover with zero desktop leakage, and `tinexus-lock` respawns automatically.
   - Enter your password and verify unlock succeeds and restores both displays.
2. **Hotplug / unplug while locked:**
   - Lock the session with only the internal panel connected.
   - Plug in the external monitor while locked: verify the external monitor stays covered by the lock screen or black cover (never exposes the desktop).
   - Unplug the external monitor while locked, then unlock: verify the internal panel remains usable with zero crashes or missing windows.
3. **Suspend / resume with external monitor:**
   - Close the lid (or suspend from Settings) with the external monitor connected, wait 10 seconds, then resume.
   - Verify the lock screen appears on resume, unlocking restores both monitors, and `coredumpctl list --since boot` shows zero Tinexus coredumps.
   - Repeat once with the external monitor disconnected.
4. **DPMS off/on and 15 s display-layout auto-revert:**
   - Let the screen blank or toggle DPMS off/on and confirm both outputs wake cleanly.
   - In Settings -> Display, change resolution or scale without clicking Keep and wait 15 seconds; verify the layout reverts cleanly on real DRM hardware (including secondary GPU outputs).

## Complete Triage Table

| ID | Current Status | Bucket | Rationale / Evidence |
|---|---|---|---|
| KI-001 | Planned | **Close** | **Stale:** `src/lock/main.cpp:83,126-128` actively probes `ext_session_lock_manager_v1` and runs `ExtSessionLockClient` (layer-shell is only the fallback when `!probe_ext_session_lock_available()`). Live `ext-session-lock-v1` path is confirmed in `KI-065` (its `QRhi` fallback is tracked separately under `KI-065`). |
| KI-003 | Planned | **ISO blocker** | Fresh Calamares install, live ISO, and AppImage behavior with `tinexus-no-snap`, `apparmor`, `99-tinexus-userns.conf` (`= 0`), and `bwrap` undivert are not yet VM-verified. |
| KI-004 | Open | **Later** | In-process `AttemptLimiter` counter resets on lock client restart; low-severity hardening against physical retry loops (compositor stays locked). |
| KI-007 | Needs testing | **Later** | Wired Ethernet system-wide profile prompt behavior is untested; user can still authenticate via Polkit when prompted. |
| KI-008 | Open | **Later** | `udf: Unknown symbol crc_itu_t` early-boot message does not affect normal boot. |
| KI-009 | Needs testing | **Later** | Hardware-matrix testing on real AMD GPUs; Safe Graphics (`nomodeset`) fallback exists. |
| KI-010 | Needs testing | **Later** | Hardware-matrix testing on NVIDIA-only / iGPU-disconnected configs; hybrid Intel+NVIDIA is verified (`KI-038`). |
| KI-011 | Needs testing | **Later** | Legacy standalone systemd units are unused by the active SDDM session path (`tinexus-session-start`). |
| KI-013 | Needs testing | **Later** | Fix merged on branch; needs bare-metal input hot-unplug verification (covered headlessly by ASan shutdown tests). |
| KI-014 | Needs testing | **Later** | Fix merged on branch; needs bare-metal output hot-unplug verification (covered headlessly by `test_comp_multi_output` and ASan). |
| KI-015 | Needs testing | **Later** | Fix merged in `84c675f`; needs bare-metal launcher/hot-unplug verification (covered headlessly under ASan). |
| KI-016 | Needs testing | **Later** | Fix merged on branch and reinforced by `KI-090`; active `ext-session-lock-v1` client is covered under ASan by `test_comp_session_lock`, pending bare-metal re-check. |
| KI-017 | Needs testing | **Later** | Fix merged on branch; needs ASan double init/shutdown test if ever supported in-process. |
| KI-018 | Needs testing | **Later** | Fix merged on branch (`m_alive_token` guard); needs stress-test of in-flight display config vs shutdown. |
| KI-019 | Open | **Later** | Destroy listeners are merged; remaining untracked hot-unplug matrix checks belong to post-0.1.0 hardware testing. |
| KI-021 | Needs testing | **Later** | Creation-failure paths in `initialize()` are guarded; fault-injection tests are deferred. |
| KI-022 | Needs testing | **Later** | XKB/input/output failure logging paths are guarded; fault-injection tests are deferred. |
| KI-023 | Needs testing | **Later** | Exception paths compile cleanly; fault-injection tests are deferred. |
| KI-024 | Open | **Later** | Legacy disabled compositor test binaries are superseded by active `integration_test_comp_*` targets. |
| KI-025 | Open | **Later** | Historical log-grep script (`run_full_platform_regression.sh`) still needs migration; core safety nets now exist. |
| KI-026 | Open | **Later** | Cosmetic Wi-Fi detail (`"-"` for 802.11 protocol in Settings). |
| KI-027 | Open | **Later** | Warning suppressions on compositor backend files (`src/comp/CMakeLists.txt`); code-quality cleanup scheduled after Stage 2 split. |
| KI-031 | Invalid | **Close** | **Invalid:** Already audited as invalid in `docs/KNOWN_ISSUES.md` (`m_cursor_mgr` is a non-owning alias to `m_cursor_size_mgrs[0]`, destroyed before nulling). |
| KI-035 | Open | **Later** | Rest-in-Tray mode is intentional current design unless full dock mode is requested. |
| KI-037 | Needs testing | **Later** | Crash exit-status logging in `tinexus-session-start` is syntax-checked; ISO crash-time test deferred. |
| KI-042 | Open | **ISO blocker** | `tools/build_release_iso.sh` still calls `dpkg -i` instead of `apt-get install -f`, risking broken installs whenever runtime dependencies change. |
| KI-045 | Mitigated | **Later** | Cold-boot `ALC256` analog profile race is mitigated reliably by `tinexus-audio-recovery.service`; root cause still unconfirmed. |
| KI-048 | Needs testing | **ISO blocker** | Installed systems pin `linux-image-7.0.0-48-generic` without `linux-image-generic`; kernel-bump `apt upgrade` path is untested and must be verified before public ISO release. |
| KI-049 | Needs testing | **Later** | `libspa-0.2-bluetooth` and `libspa-0.2-libcamera` are installed; Bluetooth audio playback still needs a manual hardware check. |
| KI-051 | Open | **Later** | Only reachable if `tinexus-serviced` runs as `root` replacing `systemd-logind` (shipped ISO uses `systemd-logind` and `power-profiles-daemon`, and `serviced` skips system-bus claims when `geteuid() != 0`). Must fix before any non-systemd image. |
| KI-052 | Open | **ISO blocker** | Live ISO `BOOTX64.EFI` falls back to unsigned `grub-mkimage` because of the chroot absolute symlink `shimx64.efi.signed`, breaking UEFI Secure Boot on live media. |
| KI-054 | Needs testing | **ISO blocker** | `esp.img` shrunk to `16 MiB` (`524ff26`) for VirtualBox UEFI DVD boot; needs rebuild and VM boot verification. |
| KI-056 | Needs testing | **Later** | SDDM greeter `ipcd` retry fix is headless-verified (`0` warnings); pending next installed-disk greeter re-check. |
| KI-057 | Needs testing | **Later** | `WLR_INFO` default log level fix is headless-verified; cosmetic journal volume check pending next live desktop test. |
| KI-058 | Needs testing | **ISO blocker** | Dual-boot RTC local-time handling needs one real Windows reboot confirmation before claiming dual-boot safety on public ISOs. |
| KI-059 | Needs testing | **Later** | Bounded `1 MiB` non-blocking IPC write queue is merged; saturation stress test deferred. |
| KI-060 | Needs testing | **ISO blocker** | Data-safety guard `tools/tinexus-ntfsresize-guard` (`7c3224f`) is merged but needs rebuild and VM verification against dirty/BitLocker NTFS resize attempts. |
| KI-062 | Open | **Later** | Minor UX focus transfer when an inactive fullscreen Space exits fullscreen. |
| KI-064 | Open | **Later** | Agreed Option (b) per-display workspace architecture is a major multi-display feature deferred past 0.1.0. |
| KI-065 | Open | **ISO blocker** | `ExtSessionLockClient` falls back to `QPainter` because `QRhi` initialization fails; verify or fix before public ISO release so the shipped lock UI renders as designed. |
| KI-066 | Open | **Close** | **Fixed / stale:** `src/ipcd/include/ipcd/protocol/display_protocol.hpp:431-439` defines `kLegacyProjectionBuiltInOnly = 3` and `normalize_projection_mode_value()`, and both `src/comp/backend/wlroots_outputs.cpp:578` and `src/settings-ui/qt/controllers/DisplayController.cpp:429,593,692` now normalize against `DisplayProjectionMode::Single`. |
| KI-067 | Needs testing | **APT stable blocker** | Real bare-metal multi-monitor lock crash, hotplug-while-locked, suspend/resume, and 15 s display auto-revert must pass before APT stable (see **KI-067 Manual Test Steps** above). |
| KI-069 | Open | **Later** | Performance optimization: skip redundant modesets on position-only layout changes. |
| KI-071 | Open | **Later** | Deferred Desktop feature (Quick Look preview in `tinexus-desktop`). |
| KI-072 | Open | **Later** | Deferred Desktop feature (Stacks grouping). |
| KI-073 | Open | **Later** | Deferred Desktop feature (color Tags in Desktop menu). |
| KI-074 | Open | **Later** | Deferred Desktop feature (Compress action in Desktop menu). |
| KI-075 | Open | **Later** | Deferred multi-display feature (per-display wallpapers). |
| KI-076 | Mitigated | **Later** | Upstream `xdg-desktop-portal` 1.21.1 fallback limitation is mitigated by `tinexus-portal-chooser`'s internal GTK proxy fallback. |
| KI-077 | Open | **Later** | Deferred Text Editor enhancements. |
| KI-078 | Open | **Later** | Deferred Photos enhancements. |
| KI-079 | Open | **Later** | Deferred Calculator extra modes and persistent history. |
| KI-080 | Open | **Later** | Non-mandatory browser portal defaults remain on disk after package downgrade (accepted by design). |
| KI-081 | Open | **Later** | Upstream GTK3 fallback chooser lacks `xdg-dialog-v1` modal flag; primary `tinexus-chooser-ui` enforces full modality. |
| KI-082 | Open | **Later** | Harmless duplicate `xdg-desktop-portal-gtk` process from manual launch in `src/session/main.cpp:782-790`. |
| KI-083 | Open | **Later** | Pre-existing `ci` test harness and Qt LSan leaks (does not affect non-ASan runtime packages; clean up for CI gating). |
| KI-084 | Open | **Later** | VirtualBox `VMSVGA` + 3D accel driver incompatibility (workaround: disable 3D acceleration; splash pacing fix already present in `wlroots_splash.cpp:159-174`). |
| KI-085 | Planned | **Later** | Deferred touch drag-scrolling `DragHandler` in `tinexus-files` views. |
| KI-087 | Planned | **Later** | Deferred authenticated proxy and CIDR/suffix bypass support pending credential-storage design. |
| KI-088 | Open | **Later** | `xdg_activation_v1` protocol implementation; first-party apps use `comp-ctl.sock`. |
| KI-089 | Planned | **Later** | Deferred idle GPU/wallpaper RAM optimization and default `zram` evaluation. |
| KI-092 | Open | **Later** | Accepted Option A trade-off: if `tinexus-comp` itself is frozen/unresponsive, `systemd-logind` suspends after `InhibitDelayMaxSec=5` (default). |

## Additional Non-KI Release Blockers

From [KNOWN_ISSUES.md](KNOWN_ISSUES.md):
- **APT / ISO publishing:** Complete corresponding-source obligations for GPL-licensed packages (`dpkg-query -W` manifest + matching Ubuntu, Mozilla, and Tinexus sources per [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)).
- **Package removal lifecycle:** Add `prerm` / `postrm` scripts for clean uninstall across `tinexus-{core,compositor,desktop,apps}` in `tools/package_tinexus_debs.sh`.
- **Upgrades from `0.1.0+20261230.888.g386be38`:** Build 888's `AptUpgradeHelper` runs `apt-get upgrade` without `--with-new-pkgs`, so `tinexus-core`'s new `libnss-myhostname` dependency keeps all 4 runtime packages back. Release notes must instruct existing testing installs to run `sudo apt update && sudo apt upgrade` once (see [UPGRADE_VM_TEST.md](UPGRADE_VM_TEST.md)).
