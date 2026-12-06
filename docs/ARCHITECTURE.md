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

1. **Compositor (`tinexus-comp`, `src/comp/`):** Built directly on `wlroots-0.19`, `wlr_scene`, OpenGL ES2 Dual-Kawase backdrop blur (`org-kde-kwin-blur`), server-side window decorations (`SSD`), workspaces, shortcut routing, and rootless XWayland. Renders hardware-accelerated outputs without Qt or widget toolkits inside the compositor process.
2. **Process Supervision & Session (`tinexus-serviced`, `tinexus-session`):** Manages desktop daemon startup order, crash restarts, and environment propagation (`WAYLAND_DISPLAY`, `XDG_*`, `QT_QPA_PLATFORM`).
3. **IPC Surface:**
   - **Primary control plane:** System/Session D-Bus under reverse-domain bus names `io.tinexus.shell.*` defined in [`src/common/include/common/DBusNames.hpp`](../src/common/include/common/DBusNames.hpp).
   - **Legacy socket router:** `tinexus-ipcd` (`src/ipcd/`) using fixed **22-byte** binary packet headers (`sizeof(Header) == 22` in [`src/ipcd/include/ipcd/protocol/header.hpp`](../src/ipcd/include/ipcd/protocol/header.hpp)).
   - **Frame buffers & large data:** Wayland `wl_shm` and DMA-BUF surfaces.
4. **Wayland Protocols (`protocols/`):** Combines upstream specs (`xdg-shell`, `wlr-layer-shell-unstable-v1`, `wlr-foreign-toplevel-management-unstable-v1`, `wlr-data-control-unstable-v1`, `org-kde-kwin-blur`, plus system `ext-foreign-toplevel-list-v1` / `ext-image-copy-capture-v1` / `fractional-scale-v1` / `viewporter`) and Tinexus custom XML protocols (`tinexus-global-shortcut-v1.xml`, `tinexus-shell-helper-v1.xml`).
5. **Security Boundaries:**
   - Lock screen uses `ext-session-lock-v1` (`tinexus-lock`) with Linux-PAM verification; user switching uses setuid helper `tinexus-switch-login` (`SwitchLoginHelper.cpp`) with strict UID range checks and `explicit_bzero` credential wiping.
   - `tinexus-guard` static library and `txapp-signer` implement Ed25519 signing/verification via OpenSSL.
   - `tinexus-clipd` skips clipboard offers flagged with password-manager hint MIME types (`x-kde-passwordmanagerhint`).
6. **Configuration Storage:** Managed by `tinexus-settings` using TOML files written atomically (`*.tmp` -> `fsync()` -> `rename()`). Active config files include `settings.toml`, `shortcuts.toml`, `dock.toml`, `compositor.toml`, and `theme.toml`.

## Planned `wlroots_backend.cpp` Modularization

Currently [`src/comp/backend/wlroots_backend.cpp`](../src/comp/backend/wlroots_backend.cpp) (10,305 lines) concentrates compositor initialization, output compositing/blur, layer-shell/session-lock, native XDG windows, rootless XWayland, and seat/input/drag handling in one translation unit. Future refactoring will split it without changing runtime behavior as follows:

| Proposed File (`src/comp/backend/`) | Responsibilities | Current Line Ranges (approx.) |
|---|---|---|
| `backend_internal.hpp` | Internal `WlrootsBackend` state struct and `Wrapper` declarations shared only across backend TUs | `152–2075` |
| `wlroots_xwayland.cpp` | Rootless XWayland startup, managed/unmanaged map/configure/focus/SSD frames, X11 workareas | `2990–3073`, `3267–3463`, `5457–5474`, `5959–6317`, `6740–6790`, `7127–7372`, `8065–8630` |
| `wlroots_layer_lock.cpp` | `ext-session-lock-v1` lock/unlock/surface handling and `wlr-layer-shell-v1` arrangement/exclusive zones | `2465–2989`, `3464–3481`, `5494–5548` |
| `wlroots_input_seat.cpp` | Keyboard/pointer/switch setup, cursor visual/shake state, interactive move/resize drag, swipe gestures, selection/DnD | `4628–4693`, `8714–10305` |
| `wlroots_composite.cpp` | `IOutputCompositeDelegate`, Dual-Kawase dock/launcher/AppGrid blur regions, animations, display config/projection, screenshots, background fill | `1246–1705`, `3966–4226`, `4723–5110`, `5211–5593` |
| `wlroots_xdg_windows.cpp` | `xdg-shell` toplevels/popups, foreign-toplevel tracking, Alt-Tab MRU, workspaces, snap/maximize/minimize/fullscreen, SSD frames | `3074–3947`, `5111–5210`, `5594–7948` |
| `wlroots_lifecycle.cpp` | `wl_display` / `wlr_backend` / `wlr_scene` setup and teardown, DPMS/sleep wakeups, splash curtain, settings reload | `198–1040`, `1882–2000`, `4227–4693` |

**Extraction Order:**
1. Extract `backend_internal.hpp` (keep all CMake sources listed explicitly in [`src/comp/CMakeLists.txt`](../src/comp/CMakeLists.txt)).
2. Extract `wlroots_xwayland.cpp` (most isolated via `#ifdef` / XWayland listener callbacks).
3. Extract `wlroots_layer_lock.cpp`.
4. Extract `wlroots_input_seat.cpp`.
5. Extract `wlroots_composite.cpp`.
6. Extract `wlroots_xdg_windows.cpp`, leaving `wlroots_lifecycle.cpp` focused on startup/shutdown.

**Risks & Invariants to Preserve:**
- `wl_container_of` pointer arithmetic requires `wl_listener` fields to stay directly inside the struct named in each macro.
- Session-lock input gating (`m_is_locked` / `m_lock_surface`) crosses `wlroots_layer_lock.cpp` and `wlroots_input_seat.cpp`; verify input cannot leak during lock/hotplug transitions.
- Teardown order across `m_scene`, `m_xwayland`, `m_current_lock`, and outputs must remain intact to prevent use-after-free on compositor exit.

**Required Live Verification After Each Split:**
- **Wayland:** open/resize/snap/maximize/minimize/close native apps, check popups and Dock foreign-toplevel state, and run `ctest` compositor integration/smoke suites.
- **XWayland:** launch X11 windows and unmanaged popups/menus; verify focus, resize, workarea offsets, and clean window teardown.
- **Session lock:** lock with `Super+L` (`tinexus-lock`), verify blocked background input, failed auth handling, PAM unlock, and multi-output lock behavior.
- **Blur & overlay:** verify Dual-Kawase blur behind `tinexus-dock`, `tinexus-launcher` (`Alt+Space`), and `AppGridOverview` (`Super` tap).
- **Drag & input:** test interactive window move drag with snap preview, resize edges, cross-client DnD (`tinexus-files` <-> desktop), and touchpad swipe gestures.
