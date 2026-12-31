<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Tinexus Compositor Split Plan (`wlroots_backend.cpp`)

This document defines the two-stage decomposition of `src/comp/backend/wlroots_backend.cpp` (originally 18,076 lines at commit `7f12df0`, with the entire `WlrootsBackend` class defined inline) into maintainable, modular C++20 compilation units.

## Goals & Non-Negotiable Constraints

1. **Stage 1 is purely mechanical.** Zero logic, symbol-name, or signature changes. Every extracted function body must match baseline `7f12df0` verbatim (the sole permitted difference is the `KI-090` `safe_remove_listener(ls->scene_tree_destroy);` fix from `da69523`).
2. **Automated equivalence verification.** `tools/verify_comp_split.py` compares every function body across the split `backend/` files against `git show 7f12df0:src/comp/backend/wlroots_backend.cpp` and fails on any missing, extra, or altered body.
3. **Warning isolation preserved during Stage 1.** Extracted `backend/wlroots_*.cpp` files keep the same `COMPILE_OPTIONS` suppressions as `backend/wlroots_backend.cpp` (`-Wno-conversion;-Wno-sign-conversion;-Wno-shadow;-Wno-double-promotion;-Wno-extra`). Warnings are re-enabled per file later in dedicated Stage 2 cleanup commits.
4. **Session lock is extracted last** because it enforces the screen-lock security boundary.
5. **No circular module dependencies** in the target Stage 2 design.

---

## Target Architecture (Stage 2)

Modeled on well-structured `wlroots` compositors (such as the modular design of `sway`): each subsystem owns its private state behind a narrow, explicit interface, communicates downward or via small observer callbacks, and never reaches into another subsystem's internal fields.

```mermaid
flowchart TD
    Core["Core / Server (lifecycle, wl_display, backend, renderer, scene root)"]
    Lock["SessionLockModule (ONLY owner & mutator of lock state)"]
    Output["OutputModule (outputs, layout, projection, DPMS, work area)"]
    Input["InputModule (seat, keyboards, pointers, switches, gestures, DnD)"]
    View["View (common interface over XDG toplevel & XWayland surface)"]
    Xdg["XdgShellModule (toplevels, popups, dialogs, foreign)"]
    XWay["XWaylandModule (server, managed & unmanaged surfaces)"]
    Layer["LayerShellModule (layer surfaces, exclusive zones)"]
    Focus["FocusWorkspaceModule (MRU, Alt+Tab, Show Desktop, workspaces)"]
    Decor["DecorationModule (SSD assets, hit-test, action handler)"]
    Effects["EffectsModule (blur regions, diffusion anims, live previews, thumbnails)"]
    ShellAux["ShellAuxModule (splash curtains, runtime env, idle/power, test hooks)"]

    Core --> Lock
    Core --> Output
    Core --> Input
    Core --> Xdg
    Core --> XWay
    Core --> Layer
    Core --> Focus
    Core --> Decor
    Core --> Effects
    Core --> ShellAux

    Xdg --> View
    XWay --> View
    Focus --> View
    Decor --> View
    Effects --> View
    Input --> Lock
    Input --> Focus
    Input --> Output
    Output --> Layer
    Output --> Lock
    Layer --> Lock
    Xdg --> Output
    Xdg --> Focus
    XWay --> Output
    XWay --> Focus
```

### Key Stage 2 Design Rules

- **Strict acyclic dependency graph:** lower-level utilities (`Output`, `View`, `Lock`) never include higher-level policy headers (`Xdg`, `XWay`, `Input`). Cross-module notifications use explicit function/delegate hooks wired during startup in `Core`.
- **Single lock-state owner (`SessionLockModule`):**
  - Today, `m_is_locked`, `m_ext_session_locked`, `m_greeter_locked`, `m_current_lock`, `m_lock_surface`, `m_lock_surfaces`, `m_lock_cover_rect`, and `m_lock_sm` are read and mutated directly from lifecycle, output hot-unplug, layer-shell, XDG shell, input, cursor, and diffusion code.
  - In Stage 2, **only `SessionLockModule` may mutate lock state**. Other modules query read-only predicates (`is_locked()`, `is_lock_surface(surface)`, `active_lock_surface()`) and emit events (`on_lock_surface_destroyed()`, `on_output_layout_changed()`, `request_lock(reason)`).
  - Fail-closed behavior (black cover stays raised if the lock client dies or cannot spawn) remains an invariant tested by `integration_test_comp_session_lock`.
- **Common `View` abstraction for XDG toplevel and XWayland:**
  - Today, nearly every operation in window state, focus, MRU, Alt+Tab, Show Desktop, placement, decorations, foreign toplevel, thumbnails, and diffusion duplicates branches for `ToplevelWrapper` and `XwaylandWrapper`.
  - Stage 2 introduces a small common `View` base/type holding shared geometry, workspace, minimized/maximized/fullscreen/snap state, MRU timestamp, scene tree handle, app_id/title, and virtual/ops hooks (`set_size`, `set_activated`, `set_maximized`, `set_fullscreen`, `set_minimized`, `request_close`, `base_surface`, `is_mapped`, `is_xwayland`).
  - `XdgView` and `XWaylandView` implement only protocol-specific details.
- **Narrow per-module state ownership:**
  - No module holds a raw pointer to a monolithic `WlrootsBackend` once migrated out of Stage 1.
  - Each module exposes an explicit `struct Config` / `struct Deps` of references/callbacks passed at construction and owns its own `wl_listener` wrappers and teardown order.

---

## Inventory of Existing `src/comp/` Files

Audited against `origin/feature/ui-refresh` (`7f12df0`). Files are classified by whether production code reachable from `main.cpp` / `wlroots_backend.cpp` references them:

| Status | File | Notes |
|---|---|---|
| **Used** | `animation/animation.cpp` | Transitive via `animation_manager.hpp` / `workspace_manager.hpp` |
| **Used** | `animation/animation_manager.cpp` | Used by `wlroots_backend.cpp`, `output.cpp` |
| **Used** | `backend/backend.cpp` | `Backend` base + `HeadlessBackend` |
| **Used** | `cursor/cursor_manager.cpp` | Used by `server.cpp`, `wlroots_backend.cpp` |
| **Used** | `focus/focus_manager.cpp` | Used by `server.cpp`, `wlroots_backend.cpp` |
| **Used** | `input/interaction_controller.cpp` | Transitive via `seat_manager.hpp` |
| **Used** | `input/keymap_engine.cpp` | Transitive via `seat_manager.hpp` |
| **Used** | `input/seat_manager.cpp` | Used by `server.cpp`, `wlroots_backend.cpp` |
| **Used** | `input/shortcut_engine.cpp` | Used by `server.cpp`, `wlroots_backend.cpp` |
| **Used** | `main.cpp` | Entry point |
| **Used** | `output/display_config_store.cpp` | Used by `wlroots_backend.cpp`, `output.cpp` |
| **Used** | `output/output.cpp` | Used by `wlroots_backend.cpp` |
| **Used** | `output/output_manager.cpp` | Used by `server.cpp`, `wlroots_backend.cpp`, `output.cpp`, `workspace_manager.cpp` |
| **Used** | `render/diffusion_gl_warp.cpp` | Used by `wlroots_backend.cpp` |
| **Used** | `render/frame_scheduler.cpp` | Used by `server.cpp`, `wlroots_backend.cpp`, `output.cpp` |
| **Used** | `server/global_registry.cpp` | Transitive via `server.hpp` |
| **Used** | `server/server.cpp` | Used by `main.cpp`, `wlroots_backend.cpp` |
| **Used** | `server/surface_tree.cpp` | Transitive via `server.hpp` |
| **Used** | `surface/blur_manager.cpp` | Used by `wlroots_backend.cpp`, `output.cpp` |
| **Used** | `surface/surface_manager.cpp` | Used by `wlroots_backend.cpp` |
| **Used** | `window/decoration_assets.cpp` | Used by `wlroots_backend.cpp`, `decoration_manager.hpp` |
| **Used** | `window/decoration_manager.cpp` | Used by `wlroots_backend.cpp` |
| **Used** | `workspace/workspace_manager.cpp` | Used by `server.cpp`, `wlroots_backend.cpp`, `output.cpp` |
| **Test-only (dead in prod)** | `input/udev_monitor.cpp` | Only `test_smoke_udev_hotplug.cpp` |
| **Test-only (dead in prod)** | `output/output_layout.cpp` | Only `test_smoke_*` tests |
| **Test-only (dead in prod)** | `render/damage_tracker.cpp` | Only `test_smoke_damage_tracker.cpp` |
| **Test-only (dead in prod)** | `server/protocol_dispatcher.cpp` | Only `test_smoke_protocol_dispatch.cpp` |
| **Test-only (dead in prod)** | `shell/shell_state.cpp` | Only `test_comp.cpp` |
| **Test-only (dead in prod)** | `surface/buffer_manager.cpp` | Only `test_first_client.cpp`, `test_buffer_commit.cpp` |
| **Test-only (dead in prod)** | `surface/configure_serial.cpp` | Only `test_configure_serial.cpp`, `test_first_client.cpp` |
| **Test-only (dead in prod)** | `surface/exclusive_zone_calculator.cpp` | Only via `layer_shell_manager.hpp` (test-only) |
| **Test-only (dead in prod)** | `surface/frame_callback.cpp` | Only `test_frame_callback.cpp`, `test_first_client.cpp` |
| **Test-only (dead in prod)** | `surface/layer_shell_manager.cpp` | Only `test_smoke_surface_lifecycle.cpp` |
| **Test-only (dead in prod)** | `surface/resource_cleanup.cpp` | Only `test_resource_cleanup.cpp`, `test_first_client.cpp` |
| **Test-only (dead in prod)** | `surface/surface_state.cpp` | Only via `buffer_manager.hpp` / `resource_cleanup.hpp` (test-only) |
| **Test-only (dead in prod)** | `window/window_rules.cpp` | Only `test_alpha_stress.cpp` |

None of the test-only files are deleted in Stage 1; Stage 2 should either wire them into the real modules (e.g. `damage_tracker`, `layer_shell_manager`, `exclusive_zone_calculator`, `window_rules`) or retire them with their legacy tests.

---

## Stage 1: Mechanical Split (Zero Logic Change)

### Step 0a: Move inline method bodies out of `class WlrootsBackend`
Within `src/comp/backend/wlroots_backend.cpp`, convert every inline member function inside `class WlrootsBackend` into a pure declaration and place its verbatim body below the class closing brace as an out-of-line `WlrootsBackend::...` definition (keeping constructors with member initializer lists/trivial bodies, nested structs, and lambdas intact). Commits are grouped by area from lowest coupling to highest, with session lock last.

### Step 0b: Move class declaration to internal header
Move the `WlrootsBackend` class declaration, common includes, `extern "C"` wlroots shims, and shared nested types into `src/comp/backend/wlroots_backend_internal.hpp`. Keep `tools/verify_comp_split.py` passing with zero body diffs against `7f12df0` (except the single `KI-090` line).

### Step 1..24: File Extraction Order (One Commit Per File)

| Step | Target File | Original Line Ranges (`7f12df0`) | Risk |
|---:|---|---|---|
| 1 | `backend/wlroots_runtime_env.cpp` | `6210-6337` | Very low |
| 2 | `backend/wlroots_touchpad.cpp` | `7978-8087` | Very low |
| 3 | `backend/wlroots_splash.cpp` | `8097-8537` (+ `3893-3922`) | Low |
| 4 | `backend/wlroots_test_hooks.cpp` | `7788-7907` | Low |
| 5 | `backend/wlroots_foreign_toplevel.cpp` | `10487-10653` | Low |
| 6 | `backend/wlroots_cursor_helpers.cpp` | `14779-14978`, `15124-15166`, `16790-16812` | Low |
| 7 | `backend/wlroots_dnd_clipboard.cpp` | `18001-18070` | Low |
| 8 | `backend/wlroots_cursor_visuals.cpp` | `16813-17235` | Low-Med |
| 9 | `backend/wlroots_gestures.cpp` | `17850-18000` | Low-Med |
| 10 | `backend/wlroots_placement.cpp` | `4572-4783`, `9933-10032` | Low-Med |
| 11 | `backend/wlroots_thumbnails.cpp` | `3717-3720`, `4300-4539`, `5044-5552` | Med |
| 12 | `backend/wlroots_composite.cpp` | `2378-3715`, `4239-4299`, `4541-4570` | Med |
| 13 | `backend/wlroots_diffusion.cpp` | `14980-15122`, `15168-16788` | Med |
| 14 | `backend/wlroots_decorations.cpp` | `12209-12449` | Med |
| 15 | `backend/wlroots_idle_power.cpp` | `3999-4136`, `8539-8839` | Med |
| 16 | `backend/wlroots_outputs.cpp` | `7908-7976`, `8089-8095`, `8841-9932`, `10033-10486`, `14128-14274` | Med-High |
| 17 | `backend/wlroots_xwayland.cpp` | `13345-14127` | Med-High |
| 18 | `backend/wlroots_window_state.cpp` | `10654-12208` | High |
| 19 | `backend/wlroots_focus_alttab.cpp` | `6339-7786` | High |
| 20 | `backend/wlroots_layer_shell.cpp` | `5719-6208` | High |
| 21 | `backend/wlroots_xdg_shell.cpp` | `12450-13344` | High |
| 22 | `backend/wlroots_input.cpp` | `14275-14778`, `17236-17849` | High |
| 23 | `backend/wlroots_lifecycle.cpp` | `181-1746` | High |
| 24 | `backend/wlroots_session_lock.cpp` | `1747-2376`, `4137-4172`, `5554-5717` | **Last (security boundary)** |

### Verification Gate After Every Stage 1 Commit
1. `python3 tools/verify_comp_split.py` passes (zero missing/extra/changed bodies vs `7f12df0`, except `KI-090`).
2. `build/debug` compiles with zero new warnings.
3. Full `ctest` suite passes on `build/debug`.
4. All `integration_test_comp_*` tests pass under ASan/UBSan (`build/comp-asan`).

---

## Stage 2 Migration Order (Decoupling into Sway-Style Modules)

After Stage 1 finishes with `wlroots_backend.cpp` emptied of business logic:

1. **Introduce `View` abstraction** (`src/comp/view/view.hpp`): define shared state and virtual/delegate operations; adapt `ToplevelWrapper` and `XwaylandWrapper` incrementally with zero behavior change.
2. **Isolate stateless helpers & re-enable `-Werror` per file:** `runtime_env`, `touchpad`, `test_hooks`, `placement`, `gestures`, `cursor_helpers`, `dnd_clipboard`.
3. **Extract `EffectsModule`:** consolidate `thumbnails`, `composite`, `diffusion`, and existing `blur_manager` / `diffusion_gl_warp` behind an explicit delegate interface.
4. **Extract `DecorationModule`:** unify `decorations` with `decoration_manager` / `decoration_assets` over `View`.
5. **Extract `OutputModule`:** own `m_outputs`, `m_output_layout`, `m_projection_*`, `m_display_*`, work area, and `wlr_output_manager_v1`; integrate `display_config_store` and `output.cpp`; notify subscribers via hooks on output add/remove/reconfigure.
6. **Extract `LayerShellModule`:** wire real exclusive-zone calculation (evaluating `surface/layer_shell_manager.cpp` + `exclusive_zone_calculator.cpp`).
7. **Extract `FocusWorkspaceModule`:** own `m_focus_mru`, `m_alttab_*`, `m_show_desktop`, active `View*`; replace duplicated XDG/XWayland loops with `View*` operations.
8. **Extract `XdgShellModule` and `XWaylandModule`:** both emit `View` lifecycle events to `FocusWorkspaceModule`, `DecorationModule`, `EffectsModule`, and `OutputModule`.
9. **Extract `InputModule`:** own seat, keyboard/pointer/switch listeners, lock-key state, drag-and-drop, clipboard, cursor visuals/shake, and gesture dispatch; query `SessionLockModule::is_locked()` rather than raw booleans.
10. **Extract `SessionLockModule` (last):** encapsulate `m_is_locked`, `m_ext_session_locked`, `m_greeter_locked`, `m_current_lock`, `m_lock_surface`, `m_lock_surfaces`, `m_lock_cover_rect`, `m_lock_sm`, and `lock-ctl` socket behind read-only queries and narrow event entry points. Remove all direct writes to lock fields from other modules.
11. **Retire or integrate test-only legacy files** listed in the inventory above.
12. **Remove `set_source_files_properties(... -Wno-...)`** once every migrated file compiles cleanly under `tinexus_warnings`.

---

## Manual Verification Checklist (Cannot Be Verified Headless)

- Trackpad gestures: 3-finger down (show desktop) / up (restore only gesture-minimized), 4-finger up/down (App Grid), 3/4-finger left/right (workspace switch).
- Screen lock & unlock: real `tinexus-lock` UI, PAM unlock, focus return, wrong password, competing lock rejection.
- Suspend / resume / lid close / DPMS blank & wake / VT switch (`Ctrl+Alt+F*`).
- XWayland apps: legacy popups, window titles/classes, clipboard, drag-and-drop, fullscreen games.
- Hardware GPU rendering: GLES2/Vulkan, Dual-Kawase blur, GL warp diffusion, Zink fallback.
- Animations: open/close/minimize/maximize/snap transitions and reduced-motion mode.
- Second monitor: physical hot-plug/hot-unplug, mixed HiDPI fractional scaling, projection switching (`Extend`/`Mirror`/`External`), identify overlay.
