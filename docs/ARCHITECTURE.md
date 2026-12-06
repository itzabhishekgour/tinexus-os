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
