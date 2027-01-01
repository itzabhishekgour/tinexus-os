# Tinexus OS ("Aura") Architecture Overview

Tinexus OS separates display compositing, background system services, desktop chrome, and user applications into isolated Linux processes communicating over Wayland protocols, D-Bus, and POSIX shared memory / Unix domain sockets.

```
+-------------------------------------------------------------------------+
| User Applications (Wayland native, Qt 6, XWayland legacy compatibility) |
+------------------------------------+------------------------------------+
                                     | Wayland / LayerShellQt / D-Bus
+------------------------------------v------------------------------------+
| Qt 6 / QML Shell Layer (GPL-2.0-or-later)                               |
|  tinexus-shell | tinexus-dock | tinexus-launcher | tinexus-lock         |
|  tinexus-polkit-agent | tinexus-screencast-chooser                      |
+------------------------------------+------------------------------------+
                                     | D-Bus (io.tinexus.shell.*) + wl_shm
+------------------------------------v------------------------------------+
| Pure C++20 Platform Layer (No Qt Dependencies)                            |
|  tinexus-comp (wlroots-0.19)  <--> tinexus-serviced (supervision tree)  |
|  tinexus-session | tinexus-searchd | tinexus-settings | tinexus-clipd   |
|  tinexus-notifications | tinexus-wallpaper | tinexus-screenshot | ipcd  |
+-------------------------------------------------------------------------+
```

## Core Boundaries

1. **TArk Compositor (`tinexus-comp`, `src/comp/`):** Publicly branded as **Tinexus OS · TArk Compositor** (origin: *Tinexus + Arka* · *तर्क* · *Ark* — internal binary name `tinexus-comp` remains unchanged). Built directly on `wlroots-0.19`, `wlr_scene`, OpenGL ES2 Dual-Kawase backdrop blur (`org-kde-kwin-blur`), server-side window decorations (`SSD`), workspaces, shortcut routing, and rootless XWayland. Renders hardware-accelerated outputs without Qt or widget toolkits inside the compositor process.
2. **Process Supervision & Session (`tinexus-serviced`, `tinexus-session`):** Manages desktop daemon startup order, crash restarts, and environment propagation (`WAYLAND_DISPLAY`, `XDG_*`, `QT_QPA_PLATFORM`).
3. **IPC Surface:**
   - **Primary control plane:** System/Session D-Bus under reverse-domain bus names `io.tinexus.shell.*` defined in [`src/common/include/common/DBusNames.hpp`](../src/common/include/common/DBusNames.hpp).
   - **Legacy socket router:** `tinexus-ipcd` (`src/ipcd/`) using fixed **22-byte** binary packet headers (`sizeof(Header) == 22` in [`src/ipcd/include/ipcd/protocol/header.hpp`](../src/ipcd/include/ipcd/protocol/header.hpp)) and `DisplayMessageType` messages (`WORKSPACE_WINDOWS_STATE`, `MOVE_WINDOW_TO_WORKSPACE`, `WINDOW_THUMB_SHM_INFO`, `CLOSE_WINDOW_REQUEST` in [`src/ipcd/include/ipcd/protocol/display_protocol.hpp`](../src/ipcd/include/ipcd/protocol/display_protocol.hpp)).
   - **Frame buffers & large data:** Wayland `wl_shm`, DMA-BUF surfaces, and `0600` POSIX shared memory (`/tinexus-winthumbs-<pid>` in [`src/common/include/common/WindowThumbShm.hpp`](../src/common/include/common/WindowThumbShm.hpp)) for live window previews.
4. **Wayland Protocols (`protocols/`):** Combines upstream specs (`xdg-shell`, `wlr-layer-shell-unstable-v1`, `wlr-foreign-toplevel-management-unstable-v1`, `wlr-data-control-unstable-v1`, `org-kde-kwin-blur`, plus system `ext-foreign-toplevel-list-v1` / `ext-image-copy-capture-v1` / `fractional-scale-v1` / `viewporter`) and Tinexus custom XML protocols (`tinexus-global-shortcut-v1.xml`, `tinexus-shell-helper-v1.xml`).
   - UI material, elevation, blur-availability plumbing, and motion guidelines live in [`docs/JELLYFLUID.md`](JELLYFLUID.md).
5. **Security Boundaries:**
   - Lock screen uses `ext-session-lock-v1` (`tinexus-lock`) with Linux-PAM verification; user switching uses setuid helper `tinexus-switch-login` (`SwitchLoginHelper.cpp`) with strict UID range checks and `explicit_bzero` credential wiping.
   - `tinexus-guard` static library and `txapp-signer` implement Ed25519 signing/verification via OpenSSL.
   - `tinexus-clipd` skips clipboard offers flagged with password-manager hint MIME types (`x-kde-passwordmanagerhint`).
6. **Configuration Storage:** Managed by `tinexus-settings` using TOML files written atomically (`*.tmp` -> `fsync()` -> `rename()`). Active config files include `settings.toml`, `shortcuts.toml`, `dock.toml`, `compositor.toml`, and `theme.toml`.

## Planned `wlroots_backend.cpp` Modularization *(split deferred, not started)*

Currently [`src/comp/backend/wlroots_backend.cpp`](../src/comp/backend/wlroots_backend.cpp) (~10,350 lines) concentrates compositor initialization, screenshots, animations, output compositing/blur, layer-shell/session-lock, native XDG windows, rootless XWayland, and seat/input/drag handling in one translation unit (**status: split deferred, not started** — only minimal teardown/null-safety hardening is in place; tracked unfixed findings are listed in [`docs/KNOWN_ISSUES.md`](KNOWN_ISSUES.md)).

When modularization begins, split out-of-line member definitions of `WlrootsBackend` in dependency/coupling order from smallest and least coupled to most coupled, keeping all sources listed explicitly in [`src/comp/CMakeLists.txt`](../src/comp/CMakeLists.txt) and addressing compiler warnings per extracted TU (`-DTINEXUS_WARNINGS_AS_ERRORS=ON`):

| Step & Proposed File (`src/comp/backend/`) | Responsibilities | Risk |
|---|---|---|
| 1. `backend_internal.hpp` | Shared `WlrootsBackend` class/state declarations and nested `Wrapper` / `Output` structs across backend TUs (`wlroots_backend.cpp` lines `152–2463+`) | Low |
| 2. `wlroots_screenshot.cpp` | `dump_screenshot()` framebuffer capture (read-only over `m_outputs`, `m_scene`, `m_wlr_renderer`) | Low |
| 3. `wlroots_animations.cpp` | Global/overlay anim clocks, snap preview spring, window geometry morphs/fade helpers, and self-contained KMS splash curtain | Low |
| 4. `wlroots_outputs.cpp` | `TinexusOutput` hotplug/unplug, `m_output_layout`, display config & projection (`Extend`/`Mirror`/`ExternalOnly`/`BuiltInOnly`), work areas, background fill | Medium |
| 5. `wlroots_input_seat.cpp` | Keyboard/pointer/switch setup, cursor visual/shake state (`m_shake_*`), swipe gestures, interactive move/resize pointer handling, selection/DnD | Medium |
| 6. `wlroots_xdg_windows.cpp` | `xdg-shell` toplevels/popups, foreign-toplevel tracking, Alt-Tab MRU, workspaces, snap/maximize/minimize/fullscreen, SSD frames | High |
| 7. `wlroots_composite.cpp` | `IOutputCompositeDelegate::query_output_composite_info()` and Dual-Kawase dock/launcher/AppGrid blur regions | Medium |
| 8. `wlroots_layer_lock.cpp` | `ext-session-lock-v1` lock/unlock/surface handling and `wlr-layer-shell-v1` arrangement/exclusive zones (`m_is_locked`, `m_lock_surface`) | High |
| 9. `wlroots_xwayland.cpp` | Rootless XWayland startup, managed/unmanaged map/configure/focus/SSD frames, X11 workareas (shares focus/grab/Alt-Tab/lock state) | High |
| 10. `wlroots_lifecycle.cpp` | `initialize()`, `start()`, `stop()`, `shutdown()`, tier fallback re-exec, `sd_bus` sleep/VT handlers, idle/settings timers | High |

**Risks & Invariants to Preserve:**
- `wl_container_of` pointer arithmetic requires `wl_listener` fields to stay directly inside the struct named in each macro.
- Session-lock input gating (`m_is_locked` / `m_lock_surface`) touches 7–8 clusters across `wlroots_layer_lock.cpp`, `wlroots_input_seat.cpp`, `wlroots_xdg_windows.cpp`, `wlroots_composite.cpp`, and `wlroots_xwayland.cpp`; verify input cannot leak during lock/hotplug transitions.
- Teardown order across `m_toplevels`, `m_layer_surfaces`, `m_lock_surfaces`, `m_xwayland_surfaces`, `m_pointers`, `m_cursor`, `m_scene`, and `m_wlr_backend` must preserve safe listener removal before freeing wrappers or wlroots objects.

**Required Live Verification After Each Split:**
- **Step 1 (`backend_internal.hpp`):** Strict `-DTINEXUS_WARNINGS_AS_ERRORS=ON` build, `ctest`, headless `tinexus-comp` startup.
- **Step 2 (`wlroots_screenshot.cpp`):** `tools/test_grim_screencopy.sh` + FIFO screenshot PPM capture (`tools/test_visual_render.sh`).
- **Step 3 (`wlroots_animations.cpp`):** Boot splash handover dismissal, window close fade, and snap preview visual render check.
- **Step 4 (`wlroots_outputs.cpp`):** `tools/test_multi_output.sh` (`WLR_HEADLESS_OUTPUTS=3`) + output hot-unplug and projection mode switching.
- **Step 5 (`wlroots_input_seat.cpp`):** Keyboard shortcuts / Alt-Tab, resize cursor shapes, move/resize drags, 3/4-finger trackpad swipes, clipboard & cross-client DnD.
- **Step 6 (`wlroots_xdg_windows.cpp`):** `tools/test_window_management_runtime.sh`, `tools/test_native_app.sh`, `tests/qt6_popup_test/run_test.sh`.
- **Step 7 (`wlroots_composite.cpp`):** `tools/test_dock_real_session.sh`, `tools/test_search_visual.sh`, `tools/test_conflict_visual.sh` (Dual-Kawase blur behind Dock/Launcher/AppGrid/Lock).
- **Step 8 (`wlroots_layer_lock.cpp`):** `tools/run_session_lock_security_test.sh` + live `Super+L` lock, failed PAM auth retry, PAM unlock, and multi-output lock behavior.
- **Step 9 (`wlroots_xwayland.cpp`):** `tools/test_x11_e2e.sh`, `tools/test_xeyes_window.sh`, `tools/test_vlc_window.sh` (managed/unmanaged X11 popups, SSD, resize, workarea offsets, clean teardown).
- **Step 10 (`wlroots_lifecycle.cpp`):** ASAN/UBSAN SIGTERM shutdown with active native + XWayland windows, sleep/VT wake output restore.
