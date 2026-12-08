# Known Issues — `src/comp/backend/wlroots_backend.cpp` Audit

Unfixed findings from the `wlroots_backend.cpp` audit (Tier 6a fixed only the ASAN/LSAN-reproduced teardown issues plus `L2542`/`L2730` null guards):

## Unreproduced Teardown & Lifetime Hazards

- `WlrootsBackend::shutdown()` destroys `m_cursor` before `wlr_backend_destroy(m_wlr_backend)` (`L1247`, `L1264`), which would call `wlr_cursor_detach_input_device(self->m_cursor, ...)` in `handle_pointer_destroy()` (`L8974`) if pointer devices exist (not reproduced under headless `WLR_LIBINPUT_NO_DEVICES=1`).
- `WlrootsBackend::shutdown()` destroys `m_output_layout` (`L1248`) before `m_outputs.clear()` (`L1255`) and leaves `m_cursor`, `m_output_layout`, and 19 manager/scene-tree pointers non-null after display teardown (not reproduced).
- `WlrootsBackend::shutdown()` omits `w->map` listener removal in the `m_layer_surfaces` teardown loop (`L1098-L1100`, registered at `L2821`) — not reproduced without an open layer-shell client.
- `WlrootsBackend::shutdown()` clears `m_lock_surfaces` (`L1075`) without first detaching `SessionLockSurfaceWrapper::destroy` / `commit` listeners (`L2579`, `L2592`) — not reproduced without an active `ext-session-lock-v1` client.
- Process-global singletons retain raw `[this]` callbacks after `shutdown()`: `WorkspaceManager::set_frame_scheduler` (`L743`), `WorkspaceManager::set_scene_tree_destroy_callback` (`L750`), `FocusManager::set_pointer_client_changed_callback` (`L815`), and `AnimationManager::set_frame_scheduler` (`L1009`) — not reproduced in single-instance exit.
- `apply_display_config()` captures raw `[this, target]` into an async callback (`L4995`) without backend cancellation tracking.
- `m_lock_surface` (`L2015`), `m_snap_preview_output` (`L2072`), `LayerSurfaceWrapper::layer_surface->output`, and `WindowStateMachine` `assigned_output` are stored as raw `wlroots` pointers without per-object destroy listeners.
- `TinexusServer::~TinexusServer()` (`src/comp/server/server.cpp:106-109`) calls `wl_display_destroy()` without `wl_display_destroy_clients()`, leaving connected client sockets/resources flagged by LeakSanitizer on exit (`server.cpp:131,160,590`).

## Session Lock & Startup Recovery Behavior

- **P2:** Lock client is a layer-shell client, not `ext-session-lock-v1`; a fake lock screen from another app of the same user is still possible.
- **P2:** Any client can create an `OVERLAY` surface with exclusive keyboard focus; to be restricted to first-party binaries after testing.
- `handle_session_lock_destroy()` (`L2617-L2633`) preserves `m_is_locked = true` per `ext-session-lock-v1` if the lock client dies without unlocking; no lock supervisor respawns `tinexus-lock` after double-fork and `handle_keyboard_key()` (`L8838-L8954`) has no `wlr_session_change_vt()` VT-switch handler.
- `reexec_for_tier()` (`L264-L322`) destroys caller-owned `m_display` (`wl_display_destroy(m_display)` at `L282`) intentionally right before `::execv()`, which leaves `TinexusServer::m_wl_display` dangling only if `execv` fails (`L318-L321`).

## Unchecked Return Values & Null Dereference Risks

- `initialize()` does not null-check `wlr_subcompositor_create` (`L683`), `wlr_output_layout_create` (`L695`), `wlr_scene_create` (`L707`, `L710`), or all 8 `wlr_scene_tree_create` calls (`L713-L720`) before dereferencing them.
- `initialize()` does not null-check `wlr_seat_create` (`L760`, used at `L764`) or `wlr_cursor_create` (`L784`, used at `L785`).
- `initialize()` does not null-check `wlr_layer_shell_v1_create` (`L824`), `wlr_session_lock_manager_v1_create` (`L829`), or `wlr_xdg_shell_create` (`L833`) before attaching listeners.
- `setup_keyboard()` does not null-check `xkb_context_new()` or `xkb_keymap_new_from_names()` (`L8809-L8814`) before passing them to wlroots/xkbcommon.
- `handle_pointer_destroy()` (`L8969-L8983`) does not null-check `self` or `wrapper->device->name` before logging/detaching, and calls unguarded `wl_list_remove(&wrapper->destroy.link)`.
- `handle_keyboard_destroy()` (`L8985-L9001`) calls `wl_list_remove()` on `modifiers`, `key`, and `destroy` without `.link.next` guards or null resets.
- `handle_new_output()` (`L8688`, `L8693`, `L8701`, `L8756`) logs `wlr_out->name` without checking for null.

## Silent Exception Handlers (`catch (...)`)

- `L261` (`write_fallback_tier` in `initialize`), `L672` (renderer runtime file writes in `initialize`), and `L3083` (`propagate_display_env`) swallow exceptions via empty `catch (...) {}`.
- `L4474`, `L4476`, `L4478`, `L4507`, and `L4536` (`reload_runtime_settings` / `is_system_on_battery`) swallow `std::stoi` / filesystem / parse exceptions silently.
- `L4837`, `L4859`, `L4963`, `L4999`, and `L5152` (`publish_display_telemetry`, `finish_apply_display_config`, `apply_display_config`, `apply_display_projection`) swallow exceptions cleanly or return `false` without diagnostic logging.

## Build Warnings & Test Coverage Gaps

- `src/comp/CMakeLists.txt:66-68` suppresses `-Wconversion`, `-Wsign-conversion`, `-Wshadow`, `-Wdouble-promotion`, and `-Wextra` exclusively on `backend/wlroots_backend.cpp`.
- Zero active CTest targets exercise `wlroots_backend.cpp` (`integration_test_wayland_session` and `integration_test_first_client` are disabled behind `TINEXUS_ENABLE_LEGACY_COMP_TESTS=OFF` in `tests/CMakeLists.txt:9`).
- Standalone C test sources `tools/test_session_lock_security.c` and `tools/test_x11_client.c` are unbuilt in `tools/CMakeLists.txt`, causing `tools/run_session_lock_security_test.sh` and `tools/test_x11_e2e.sh` to fail with missing binaries.
- `tools/run_full_platform_regression.sh` sections 4, 5, and 7 grep historical `build/comp_*.log` files rather than running a live `tinexus-comp` instance.
- All 10 functional clusters in `wlroots_backend.cpp` lack automated CTest assertions covering cursor shake, DnD/paste synthesis, trackpad swipe gestures, display projection switching, output hot-unplug, and `shutdown()` ordering.

## Legacy Systemd Units

- Legacy units `tinexus-{shell,dock,desktop}.service` hardcode `User=tinexus` and `XDG_RUNTIME_DIR=/run/user/1000`; only correct for UID 1000. Active SDDM path (`tinexus-session-start`) is not affected.

## Security Baseline & Multi-User Polkit

- AppArmor unprivileged userns restriction is off: the ISO ships no apparmor package or profiles; enabling it without profiles breaks Firefox/bwrap/AppImages. Plan: install apparmor + profiles, test each bundled app, then enable.
- polkit `50-tinexus-network.rules` and `50-tinexus-power.rules` reference user `'tinexus'`; reviewed in Round 2.

## Graphics & Hardware Compatibility

- **P2:** GraphicsProbe prefers Intel i915 and ignores discrete NVIDIA (0x10DE); NVIDIA-only/hybrid laptops may fall back to Pixman. To test on non-Intel hardware.
- **P2:** Early boot logs `'udf: Unknown symbol crc_itu_t'`; `udf` dependency missing from initramfs, boot unaffected. Check whether pre-existing.
- **P2:** `amdgpu` path verified only up to module load (no AMD GPU on the test machine).

## Authentication Rate-Limiting

- **P2:** Lock screen has no attempt counter/lockout; planned: in-process delay in `LockBridge` + `pam_faildelay` in `tinexus-lock` PAM file (not `pam_faillock`, lock client is unprivileged).
