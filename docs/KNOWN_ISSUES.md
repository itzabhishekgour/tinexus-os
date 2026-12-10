# Known Issues

**Version:** `0.1.0` (experimental, source-only)

**Threat model:** The lock screen protects against someone with physical access to a locked session, not against malware running as the same user. Security vulnerabilities should be reported privately per [SECURITY.md](../SECURITY.md).

**Status legend:**
- `Open` — confirmed limitation or audit finding with no merged fix on `main`
- `Planned` — concrete follow-up documented in the repository or planned for a future release (no date promised)
- `Needs testing` — behavior not yet verified on matching hardware or configuration
- `Needs review` — current policy decision requires security or UX review
- `Won't fix` — known behavior accepted by design

---

## Security Limitations

| ID | Area | Severity | Impact today | Workaround | Status |
|---|---|---|---|---|---|
| KI-001 | Lock screen protocol (`tinexus-lock`) | Security | The lock client is a layer-shell client rather than an `ext-session-lock-v1` client, so another process running as the same user can draw a fake lock screen over it. | none known | Planned |
| KI-002 | Layer-shell keyboard focus (`tinexus-comp`) | Security | Any Wayland client can create an `OVERLAY` surface with exclusive keyboard focus because first-party binary restriction is deferred until testing completes. | none known | Planned |
| KI-003 | Sandboxing & AppArmor user namespaces | Security | AppArmor unprivileged user-namespace restriction is off because the ISO ships no `apparmor` package or profiles, and enabling it without profiles breaks Firefox, `bwrap`, and AppImages (plan: install `apparmor` and profiles, test each bundled app, then enable). | none known | Planned |
| KI-004 | Lock attempt rate-limiting (`tinexus-lock`) | Security | Lock attempt limiter is in-process (`AttemptLimiter`: 2 s doubling to 30 s after the third failure, plus a 2 s `pam_faildelay`). The counter resets if the lock client restarts. | none known | Open |
| KI-005 | Polkit power policy (`data/polkit/50-tinexus-power.rules`) | Security | Local active sessions are allowed to run `org.freedesktop.login1` `*-multiple-sessions` and `*-ignore-inhibit` actions without a Polkit prompt. | none known | Needs review |
| KI-006 | `ext-session-lock-v1` client disconnect (`tinexus-comp`) | Security | If an `ext-session-lock-v1` lock client dies without unlocking, `handle_session_lock_destroy()` preserves `m_is_locked = true` without respawning that client in `handle_session_lock_destroy()`, whereas the active layer-shell `tinexus-lock` path respawns via `LockStateMachine` and supports `wlr_session_change_vt()` VT switching. | Switch to a TTY (`Ctrl+Alt+F1`–`F12`). | Open |

---

## Compatibility & Hardware

| ID | Area | Severity | Impact today | Workaround | Status |
|---|---|---|---|---|---|
| KI-007 | Wired Ethernet Polkit policy (`data/polkit/50-tinexus-network.rules`) | Compatibility | Creating a system-wide wired Ethernet connection profile may trigger a Polkit authentication prompt because `org.freedesktop.NetworkManager.settings.modify.system` is no longer granted without authentication (not yet tested). | none known | Needs testing |
| KI-008 | Early boot initramfs (`udf`) | Compatibility | Early boot logs `udf: Unknown symbol crc_itu_t` because a `udf` module dependency is missing from the initramfs, with normal boot unaffected and whether it predated recent initramfs changes unchecked. | none known | Open |
| KI-009 | AMD GPU support (`amdgpu`) | Compatibility | The `amdgpu` initramfs path is verified only up to module load because the test machine has no AMD GPU, leaving real AMD display bring-up unverified. | A Safe Graphics (`nomodeset`) GRUB entry exists in the ISO boot configuration, but is untested on AMD GPUs. | Needs testing |
| KI-010 | NVIDIA & hybrid GPU probing (`GraphicsProbe`) | Compatibility | `GraphicsProbe` prefers Intel `i915` and ignores discrete NVIDIA (`0x10DE`), so NVIDIA-only or hybrid laptops can fall back to CPU `Pixman` rendering. | none known | Needs testing |
| KI-011 | Legacy systemd user services (`tinexus-{shell,dock,desktop}.service`) | Compatibility | Legacy systemd units hardcode `User=tinexus` and `XDG_RUNTIME_DIR=/run/user/1000`, so they fail for any account whose UID is not `1000`. | Use the active SDDM session path (`tinexus-session-start`). | Open |
| KI-026 | Wi-Fi details (`tinexus-settings-ui`) | Cosmetic | Wi-Fi connection details display `"-"` for the 802.11 protocol, and reported frequency and signal values come only from NetworkManager. | none known | Open |

---

## Stability (compositor internals)

| ID | Area | Severity | Impact today | Workaround | Status |
|---|---|---|---|---|---|
| KI-012 | Compositor re-exec on tier change (`reexec_for_tier()`) | Compatibility | Resolved via `TinexusServer::release_display_for_reexec()` and `clear_fds_after_reexec_close()`. **Verification (headless wlroots, `ci` preset ASan/UBSan, Ubuntu 26.04 WSL):** `fallback_tier=3` and `TINEXUS_TEST_FAIL_EXEC=1` forced the `execv` failure path after display destroy and fd close; log shows the hook line, exit code `1` (expected, `initialize()` fails), no sanitizer reports, and `fallback_tier` file cleared. **Not tested:** real `execv` success path, real hardware tier fallback. | none known | Fixed |
| KI-013 | Pointer teardown order (`WlrootsBackend::shutdown()`) | Compatibility | Fix merged on branch (`m_pointers` and `m_keyboards` listeners detached, pointer devices detached from `m_cursor`, and vectors cleared before `wlr_cursor_destroy()`). **Verification:** uncompiled and not run with attached pointer devices under ASan/UBSan. | none known | Needs testing |
| KI-014 | Output layout & pointer state on teardown (`WlrootsBackend::shutdown()`) | Compatibility | Fix merged on branch (`m_outputs.clear()` moved before `wlr_output_layout_destroy()`; `m_cursor`, `m_output_layout`, and remaining manager/scene-tree pointers nulled in `shutdown()`). **Verification:** uncompiled and not run under ASan/UBSan. | none known | Needs testing |
| KI-015 | Layer-surface `map` listener cleanup (`WlrootsBackend::shutdown()`) | Compatibility | Fixed in `84c675f` (`w->map` listener removed and reset in `m_layer_surfaces` teardown loop). **Verification:** untested with an open layer-shell client under ASan/UBSan. | none known | Needs testing |
| KI-016 | Session-lock surface listener cleanup (`WlrootsBackend::shutdown()`) | Compatibility | Fix merged on branch (`ls->destroy` and `ls->commit` listeners detached before `m_lock_surfaces.clear()`). **Verification:** uncompiled and not run with an active `ext-session-lock-v1` client under ASan/UBSan. | none known | Needs testing |
| KI-017 | Singleton `[this]` callbacks after shutdown (`wlroots_backend.cpp`) | Compatibility | Fix merged on branch (`WorkspaceManager`, `FocusManager`, and `AnimationManager` callbacks cleared in `WlrootsBackend::shutdown()`). **Verification:** uncompiled and not run under ASan/UBSan. | none known | Needs testing |
| KI-018 | Async display-config callback lifetime (`apply_display_config()`) | Compatibility | Fix merged on branch (`m_alive_token` `weak_ptr` guard added to `apply_display_config()` callback and invalidated in `shutdown()`; `target` lifetime guaranteed by owning `TinexusOutput` and `m_outputs` scan). **Verification:** uncompiled and not run during in-flight display config / shutdown race. | none known | Needs testing |
| KI-019 | Untracked raw `wlroots` pointers (`wlroots_backend.cpp`) | Compatibility | Fix merged on branch (per-object destroy listeners added for `m_lock_surface`, `m_snap_preview_output`, `LayerSurfaceWrapper::layer_surface->output`, and `WindowStateMachine::assigned_output`). Only the XDG toplevel path ran under ASan (`ci` preset, headless with `foot`); layer surface, session lock, and output hot-unplug paths remain unverified. | none known | Open |
| KI-020 | Client socket cleanup on exit (`TinexusServer::~TinexusServer()`) | Compatibility | Fix merged on branch (`wl_display_destroy_clients(m_wl_display)` called before `wl_display_destroy(m_wl_display)`). **Verification:** uncompiled and not yet re-run under LeakSanitizer with connected clients. | none known | Needs testing |
| KI-021 | Unchecked `wlroots` object creation in `initialize()` | Compatibility | Fix merged and compiles under `ci` preset (ASan/UBSan); allocation/creation failure paths are untested. | none known | Needs testing |
| KI-022 | Unchecked XKB, input-destroy, and output logging paths (`wlroots_backend.cpp`) | Compatibility | Fix merged and compiles under `ci` preset (ASan/UBSan); failure and hotplug-destroy paths are untested. | none known | Needs testing |
| KI-023 | Silent `catch (...)` exception handlers (`wlroots_backend.cpp`) | Compatibility | Fix merged and compiles under `ci` preset (ASan/UBSan) (`propagate_display_env` already logged `std::exception`; `is_system_on_battery` uses `std::filesystem`/stream reads rather than `std::stoi`); exception/failure paths are untested. | none known | Needs testing |
| KI-027 | Compositor compiler warning suppressions (`src/comp/CMakeLists.txt`) | Cosmetic | No user-visible impact known; found by static review or sanitizers. **Details:** `src/comp/CMakeLists.txt` suppresses `-Wconversion`, `-Wsign-conversion`, `-Wshadow`, `-Wdouble-promotion`, and `-Wextra` exclusively on `backend/wlroots_backend.cpp`. | none known | Open |
| KI-028 | `ipcd` event source hangup loop & teardown (`TinexusServer`, `src/comp/server/server.cpp`) | Compatibility | Resolved via `m_ipc_source` tracking (`close_ipc_connection()` removes `wl_event_source` before closing `m_ipc_socket` and schedules `m_ipc_retry_timer` reconnect). **Verification (headless wlroots, Pixman, `ci` preset ASan/UBSan, Ubuntu 26.04):** `ipcd` killed with `kill -9` -> compositor CPU 0%, `"IPC socket"` log count 1 (was 99,703), log 14 KB (was 15 MB), exit code 0 (was 1, LeakSanitizer); `ipcd` restarted -> compositor reconnected (`"Connected to ipcd"` count 2), CPU 0%, exit code 0. **Real ISO (Tier-1 gles2, eDP-1):** `ipcd` killed with `kill -9` while the session ran; compositor PID unchanged, CPU 0.0% (one `top` snapshot), `serviced` restarted `ipcd` (new PID), compositor reconnected (verified by matching unix-socket peer inodes in `ss`, not by log). **Not tested:** long-running sessions; log-based count (see KI-032). | none known | Fixed |
| KI-029 | Misaligned reference binding (`src/ipcd/main.cpp:101`) | Stability | Resolved by copying packed `Header` fields to aligned local variables before logging (`src/ipcd/main.cpp:101` and 6 other log sites). **Verification (headless WSL Ubuntu 26.04, `ci` preset ASan/UBSan, 3 `ipcd` runs):** `"misaligned"` count `0` in all runs (was `1` per run before the fix). **Not tested:** the 6 other fixed log sites (broadcast, rejected binary, forward failure, missing `supervisor`, unhandled type, oversized payload) were not triggered; only the `:101` routing path ran. | none known | Fixed |
| KI-030 | `ipcd` ignores `SIGTERM` while epoll idle (`src/ipcd/main.cpp:529-533`) | Compatibility | Resolved by registering an `eventfd` wake fd in `EpollLoop` written by async-signal-safe `signal_handler()` on `SIGINT`/`SIGTERM` and drained/closed on shutdown. **Verification (headless WSL Ubuntu 26.04, `ci` preset ASan/UBSan):** idle `ipcd` with `SIGTERM` exited and logged `"Broker shutdown complete."`; same with `SIGINT`; with compositor connected, `SIGTERM` to `ipcd` exited cleanly, compositor CPU `0%`, compositor exit code `0`. **Not tested:** `SIGTERM` during heavy message traffic, `systemd`/`serviced` stop path. | none known | Fixed |
| KI-031 | `m_cursor_mgr` nulled without destroy (`WlrootsBackend::shutdown()`) | Stability | **Invalid:** code audit (`src/comp/backend/wlroots_backend.cpp:868-881,1394-1418`) confirmed `m_cursor_mgr` is strictly an alias to `m_cursor_size_mgrs[0]` (`:881`) and is never reassigned; `WlrootsBackend::shutdown()` destroys every `wlr_xcursor_manager*` in `m_cursor_size_mgrs` (`:1394-1399`) before setting `m_cursor_mgr = nullptr` (`:1418`). | none known | Invalid |
| KI-032 | Compositor logs lost in user SDDM session (`src/common/logger.cpp`, `tools/tinexus-session-start`) | Compatibility | On the live ISO, user-session `tinexus-comp` runs with `/proc/<pid>/fd/1 -> /dev/null` and `fd/2 -> ~/.local/share/sddm/wayland-session.log`. `tinexus::log::write_log()` (`src/common/logger.cpp:47-54`) writes JSON solely to `std::cout` (`fd 1`), while `wlroots_log_callback()` (`src/comp/backend/wlroots_backend.cpp:144-145`) writes `[wlr]` lines to `stderr` (`fd 2`), so only `[wlr]` lines reach `wayland-session.log`. Only `log_lock_ctl()` (`wlroots_backend.cpp:1578-1585`) calls `::sd_journal_print()`, so journal entries under `tinexus-comp` stop after `[LockCtl] Listening` (`:1858`); early JSON logs under `sddm-helper-start-wayland` match the pre-login greeter (`tools/tinexus-greeter-comp:46`) inheriting `StandardOutput=journal` (`data/systemd/sddm.service.d/10-tinexus.conf:7`), whereas `tools/tinexus-session-start:42` spawns `/usr/bin/tinexus-comp &` directly under `/usr/share/sddm/scripts/wayland-session` (`data/sddm/tinexus.conf:12`; `tinexus-comp.service` disabled at `tools/build_release_iso.sh:920`). | none known | Open |
| KI-033 | `tinexus-comp` starts before `tinexus-ipcd` (`tools/tinexus-session-start`, `src/session/main.cpp`) | Compatibility | `tools/tinexus-session-start:42,83-99` starts `/usr/bin/tinexus-comp &` before `/usr/bin/tinexus-serviced &`, `serviced` starts `tinexus-session` (`src/serviced/main.cpp:240-244,276`), and `tinexus-session` waits for `wayland-0`, `tinexus/display`, `DISPLAY`, and D-Bus (`src/session/main.cpp:367-411`) before `launch_component("ipcd")` (`:414`). `TinexusServer::initialize()` (`src/comp/server/server.cpp:575-582,685-744`) logs `[Server] Failed to connect to ipcd persistent socket` every 500 ms (`:643-662`) until `ipcd` binds (and the greeter `tinexus-greeter-comp` also hits this path because no `ipcd` runs in the greeter). Code inspection shows `src/ipcd/main.cpp:528-563` only needs `XDG_RUNTIME_DIR` and can start before `tinexus-comp`. | none known | Open |

---

## Testing Gaps

| ID | Area | Severity | Impact today | Workaround | Status |
|---|---|---|---|---|---|
| KI-024 | Disabled & unbuilt compositor tests (`tests/`, `tools/`) | Compatibility | Zero active CTest targets exercise `wlroots_backend.cpp` (`integration_test_wayland_session` and `integration_test_first_client` are disabled behind `TINEXUS_ENABLE_LEGACY_COMP_TESTS=OFF` in `tests/CMakeLists.txt`, and `tools/test_session_lock_security.c` / `tools/test_x11_client.c` are unbuilt in `tools/CMakeLists.txt`), causing `tools/run_session_lock_security_test.sh` and `tools/test_x11_e2e.sh` to fail with missing binaries. | none known | Open |
| KI-025 | Uncovered compositor functional clusters & log-grep regression (`tools/`) | Compatibility | `tools/run_full_platform_regression.sh` sections 4, 5, and 7 grep historical `build/comp_*.log` files instead of launching `tinexus-comp`, and all 10 functional clusters in `wlroots_backend.cpp` lack automated CTest assertions covering cursor shake, DnD/paste synthesis, trackpad swipe gestures, display projection switching, output hot-unplug, and `shutdown()` ordering. | none known | Open |

---

## Release Blockers

The items below block public binary or ISO distribution of `0.1.0` (experimental, source-only):

- **No published ISO or `.deb` artifacts:** No binary ISO image (`Tinexus-x86_64.iso`) or `.deb` packages are published yet; repository artifacts remain source-only.
- **Incomplete `.deb` packaging lifecycle & conffiles:** `tools/package_tinexus_debs.sh` generates `DEBIAN/postinst` only (for `tinexus-core`) and does not provide package uninstall scripts (`prerm` / `postrm`) or `DEBIAN/conffiles` declarations for installed configuration files.
- **GPL corresponding-source obligations for ISO distribution:** Public ISO distribution requires offering Complete Corresponding Source for GPL-licensed components (`GPL-2.0-or-later` / `GPL-3.0+`), including capturing the exact `dpkg-query -W` chroot package manifest and archiving or offering matching Ubuntu, Mozilla, and Tinexus source packages per [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
