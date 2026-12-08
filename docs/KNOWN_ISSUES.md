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
| KI-012 | Compositor re-exec on tier change (`reexec_for_tier()`) | Compatibility | No user-visible impact known unless `execv` fails during renderer fallback; found by static review. **Details:** `reexec_for_tier()` destroys caller-owned `m_display` (`wl_display_destroy(m_display)`) right before `::execv()`, leaving `TinexusServer::m_wl_display` dangling if `::execv()` fails. | none known | Open |
| KI-013 | Pointer teardown order (`WlrootsBackend::shutdown()`) | Compatibility | Potential compositor crash on shutdown when pointer devices are attached (not reproduced without input devices). **Details:** `WlrootsBackend::shutdown()` destroys `m_cursor` before `wlr_backend_destroy(m_wlr_backend)`, which would call `wlr_cursor_detach_input_device(self->m_cursor, ...)` in `handle_pointer_destroy()` (`WLR_LIBINPUT_NO_DEVICES=1` left this unreproduced). | none known | Open |
| KI-014 | Output layout & pointer state on teardown (`WlrootsBackend::shutdown()`) | Compatibility | No user-visible impact known; found by static review. **Details:** `WlrootsBackend::shutdown()` destroys `m_output_layout` before `m_outputs.clear()` and leaves `m_cursor`, `m_output_layout`, and 19 manager/scene-tree pointers non-null after display teardown. | none known | Open |
| KI-015 | Layer-surface `map` listener cleanup (`WlrootsBackend::shutdown()`) | Compatibility | No user-visible impact known; found by static review. **Details:** `WlrootsBackend::shutdown()` omits `w->map` listener removal in the `m_layer_surfaces` teardown loop (not reproduced without an open layer-shell client). | none known | Open |
| KI-016 | Session-lock surface listener cleanup (`WlrootsBackend::shutdown()`) | Compatibility | No user-visible impact known; found by static review. **Details:** `WlrootsBackend::shutdown()` clears `m_lock_surfaces` without first detaching `SessionLockSurfaceWrapper::destroy` and `commit` listeners (not reproduced without an active `ext-session-lock-v1` client). | none known | Open |
| KI-017 | Singleton `[this]` callbacks after shutdown (`wlroots_backend.cpp`) | Compatibility | No user-visible impact known in single-instance exit; found by static review. **Details:** Process-global singletons retain raw `[this]` callbacks after `shutdown()` (`WorkspaceManager::set_frame_scheduler`, `WorkspaceManager::set_scene_tree_destroy_callback`, `FocusManager::set_pointer_client_changed_callback`, `AnimationManager::set_frame_scheduler`). | none known | Open |
| KI-018 | Async display-config callback lifetime (`apply_display_config()`) | Compatibility | Potential crash if the compositor shuts down while a display configuration change is in flight; found by static review. **Details:** `apply_display_config()` captures raw `[this, target]` into an async callback without backend cancellation tracking. | none known | Open |
| KI-019 | Untracked raw `wlroots` pointers (`wlroots_backend.cpp`) | Compatibility | Potential compositor crash if an output hot-unplugs or a lock or layer surface disappears while still referenced; found by static review. **Details:** `m_lock_surface`, `m_snap_preview_output`, `LayerSurfaceWrapper::layer_surface->output`, and `WindowStateMachine::assigned_output` hold raw `wlroots` pointers without per-object destroy listeners. | none known | Open |
| KI-020 | Client socket cleanup on exit (`TinexusServer::~TinexusServer()`) | Compatibility | No user-visible impact known; found by static review or sanitizers. **Details:** `TinexusServer::~TinexusServer()` (`src/comp/server/server.cpp`) calls `wl_display_destroy()` without `wl_display_destroy_clients()`, leaving connected client sockets and resources flagged by LeakSanitizer on exit. | none known | Open |
| KI-021 | Unchecked `wlroots` object creation in `initialize()` | Compatibility | Compositor startup can crash instead of exiting cleanly if graphics or Wayland object allocation fails; found by static review. **Details:** `initialize()` does not null-check `wlr_subcompositor_create`, `wlr_output_layout_create`, `wlr_scene_create`, the 8 `wlr_scene_tree_create` calls, `wlr_seat_create`, `wlr_cursor_create`, `wlr_layer_shell_v1_create`, `wlr_session_lock_manager_v1_create`, or `wlr_xdg_shell_create`. | none known | Open |
| KI-022 | Unchecked XKB, input-destroy, and output logging paths (`wlroots_backend.cpp`) | Compatibility | Potential compositor crash during keyboard/keymap setup failure or input/output hotplug and teardown edge cases; found by static review. **Details:** `setup_keyboard()` omits null checks on `xkb_context_new()` and `xkb_keymap_new_from_names()`, `handle_pointer_destroy()` omits null checks on `self` and `wrapper->device->name` before `wl_list_remove(&wrapper->destroy.link)`, `handle_keyboard_destroy()` calls `wl_list_remove()` on `modifiers`/`key`/`destroy` without `.link.next` guards or null resets, and `handle_new_output()` logs `wlr_out->name` without checking for null. | none known | Open |
| KI-023 | Silent `catch (...)` exception handlers (`wlroots_backend.cpp`) | Compatibility | Display configuration, battery detection, or environment propagation failures can occur silently without error logs; found by static review. **Details:** Silent `catch (...)` blocks swallow exceptions in `write_fallback_tier`, `initialize` renderer runtime file writes, `propagate_display_env`, `reload_runtime_settings`, `is_system_on_battery` (`std::stoi`/filesystem/parse), `publish_display_telemetry`, `finish_apply_display_config`, `apply_display_config`, and `apply_display_projection`. | none known | Open |
| KI-027 | Compositor compiler warning suppressions (`src/comp/CMakeLists.txt`) | Cosmetic | No user-visible impact known; found by static review or sanitizers. **Details:** `src/comp/CMakeLists.txt` suppresses `-Wconversion`, `-Wsign-conversion`, `-Wshadow`, `-Wdouble-promotion`, and `-Wextra` exclusively on `backend/wlroots_backend.cpp`. | none known | Open |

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
