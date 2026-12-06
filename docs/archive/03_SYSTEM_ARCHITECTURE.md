# Tinexus Platform -- System Architecture

> **Document:** `03_SYSTEM_ARCHITECTURE.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `01_VISION.md`, `02_REQUIREMENTS.md`, `00_ARCHITECTURE_REVIEW.md`

---

## Table of Contents

1. [Architectural Overview](#1-architectural-overview)
2. [Layered Architecture](#2-layered-architecture)
3. [Component Inventory](#3-component-inventory)
4. [Module Interaction Map](#4-module-interaction-map)
5. [Rendering Pipeline](#5-rendering-pipeline)
6. [Wayland Integration](#6-wayland-integration)
7. [Launcher & Search Architecture](#7-launcher-architecture)
8. [Wallpaper Engine](#8-wallpaper-engine)
9. [Notification Engine](#9-notification-engine)
10. [Window Management Architecture](#10-window-management-architecture)
11. [Search Engine Architecture (`tinexus-searchd`)](#11-search-engine-architecture)
12. [Supervisor & Session Architecture (`tinexus-serviced` & `tinexus-session`)](#12-session-manager-architecture)
13. [Settings Architecture](#13-settings-architecture)
14. [IPC Design](#14-ipc-design)
15. [Per-Process Thread & Memory Architecture](#15-thread-architecture)
16. [Memory & GPU Resource Strategy](#16-memory-strategy)
17. [Caching Strategy](#17-caching-strategy)
18. [Future Scope (Flatpak App Store & AI Plugins)](#18-future-ai-layer)
19. [Plugin Boundary Architecture](#19-plugin-architecture)
20. [Lifecycle Diagram](#20-lifecycle-diagram)

---

## 1. Architectural Overview

Tinexus Platform follows a **microservice-inspired platform process architecture**. Every subsystem is an independent, replaceable daemon communicating via `tinexus-ipcd` (IPC Broker) and D-Bus (`io.tinexus.shell.*`).

Process isolation is strictly enforced. The compositor contains ZERO UI code, ZERO plugin runtime logic, and ZERO network code.

### 1.1 Core Architectural Principles

1. **Process Isolation** — Each subsystem is a separate process. A crash in the notification daemon cannot affect the compositor.
2. **Interface Stability** — All inter-process communication is done through stable, versioned D-Bus interfaces.
3. **No Shared Memory Between Services** — Services share data only through explicit IPC. No shared memory regions between daemons.
4. **The Compositor is Sacred** — The compositor process has the least code and the fewest dependencies. It never loads plugins. It never executes user-defined code.
5. **Pluggable Search Providers** — The launcher's search system is designed as a registry of providers. Providers are isolated processes.

---

## 2. Layered Architecture

```mermaid
graph TB
    subgraph "Layer 0: Hardware"
        HW_GPU["GPU (Mesa/DRM)"]
        HW_INPUT["Input Devices (evdev)"]
        HW_DISP["Display (KMS/DRM)"]
        HW_AUDIO["Audio (PipeWire)"]
    end

    subgraph "Layer 1: Linux Kernel"
        K_DRM["DRM/KMS Subsystem"]
        K_INPUT["Input Subsystem (evdev)"]
        K_GBM["GBM Buffer Allocator"]
        K_WL["Kernel Wayland Sockets"]
    end

    subgraph "Layer 2: System Libraries"
        LIB_WLROOTS["wlroots 0.19"]
        LIB_LIBINPUT["libinput"]
        LIB_PIXMAN["pixman"]
        LIB_EGL["EGL / OpenGL ES"]
        LIB_VULKAN["Vulkan / SPIR-V"]
        LIB_DBUS["libsystemd (sd-bus)"]
        LIB_PAM["libpam"]
        LIB_SYSTEMD["libsystemd / libudev"]
    end

    subgraph "Layer 3: Tinexus Core"
        COMP["tinexus-comp (Wayland Compositor)"]
        SERVICED["tinexus-serviced (Supervisor)"]
        SESSION["tinexus-session (Session Lifecycle)"]
    end

    subgraph "Layer 4: Pure C++20 Platform Services"
        SETTINGS["tinexus-settings"]
        NOTIF["tinexus-notifications"]
        CLIP["tinexus-clipd"]
        SEARCHD["tinexus-searchd (+ tinexus_indexer)"]
        WALLPAPER["tinexus-wallpaper"]
        GUARD["tinexus-guard (+ OpenSSL)"]
    end

    subgraph "Layer 5: Qt 6 / QML Shell Pillars"
        SHELL["tinexus-shell (TopBar, Flyouts, Overviews)"]
        DOCK["tinexus-dock (Dock & Stacks)"]
        LAUNCHER["tinexus-launcher (Alt+Space Palette)"]
        LOCK["tinexus-lock / tinexus-polkit-agent"]
        SETTINGSUI["tinexus-settings-ui"]
    end

    subgraph "Layer 6: Native Qt 6 / QML Apps & Calamares Installer"
        TERMINAL["tinexus-terminal (Qt 6 + libvterm)"]
        FILES["tinexus-files (Qt 6 / QML)"]
        APPS_EXTRA["tinexus-{monitor,about,edit,photos,calc}"]
        INSTALLER["Calamares + tinexus-installer (Live ISO)"]
    end

    subgraph "Layer 7: Future Scope (Planned)"
        STORE["tinexus-store (Flatpak App Store -- Planned)"]
        PLUGINHOST["tinexus-plugin-host (Sandboxed Plugins)"]
    end

    subgraph "Layer 8: User Applications"
        APPS["Wayland / XWayland / AppImage Clients"]
    end

    HW_GPU --> K_DRM
    HW_INPUT --> K_INPUT
    HW_DISP --> K_DRM

    K_DRM --> LIB_WLROOTS
    K_INPUT --> LIB_LIBINPUT
    LIB_LIBINPUT --> LIB_WLROOTS

    LIB_WLROOTS --> COMP
    LIB_DBUS --> SERVICED
    LIB_SYSTEMD --> SESSION
    LIB_PAM --> LOCK

    SERVICED --> COMP
    SERVICED --> SETTINGS
    SERVICED --> NOTIF
    SERVICED --> CLIP
    SERVICED --> SEARCHD
    SERVICED --> WALLPAPER
    SERVICED --> SHELL
    SERVICED --> DOCK
    SERVICED --> LAUNCHER

    COMP --> LAUNCHER
    COMP --> LOCK
    COMP --> APPS
    COMP --> WALLPAPER

    INDEXER --> LAUNCHER
    NOTIF --> LAUNCHER
    CLIP --> LAUNCHER
    SETTINGS --> COMP
    SETTINGS --> LAUNCHER

    PLUGINHOST --> PLUGINS
    PLUGINHOST --> LAUNCHER
```

---

## 3. Component Inventory

| Component | Process Name | Language | Stack | Role |
|---|---|---|---|---|
| Compositor | `tinexus-comp` | C++20 | `wlroots-0.19` | Wayland compositor, damage tracking, blur, SSD, workspaces |
| Supervisor | `tinexus-serviced` | C++20 | `libsystemd` (`sd-bus`) | Service supervision tree, watchdog, power profiles |
| Session Manager | `tinexus-session` | C++20 | `libsystemd` / `libudev` | Session bootstrap, XDG env, sleep inhibitor |
| Search Engine | `tinexus-searchd` | C++20 | `tinexus_indexer` (static) | `.desktop` indexing, trigram ranking, calculator/system providers |
| IPC Broker (Legacy/Opt) | `tinexus-ipcd` | C++20 | POSIX epoll | Optional local Unix socket router (`ENABLE_LEGACY_IPCD`) |
| Security Guard | `tinexus-guard` / `txapp-signer` | C++20 | `OpenSSL::Crypto` | Ed25519 signature verification & SHA-256 checks |
| TopBar & Overviews | `tinexus-shell` | C++20 + QML | Qt 6 / `LayerShellQt` | TopBar, `AuraStatusCapsule`, flyouts, `AppGridOverview`, `AltTabHudWindow` |
| Floating Dock | `tinexus-dock` | C++20 + QML | Qt 6 / `LayerShellQt` | Application dock, `wlr-foreign-toplevel` tracker, Stacks |
| Command Palette | `tinexus-launcher` | C++20 + QML | Qt 6 / `LayerShellQt` | `Alt+Space` command palette interface |
| Notification Daemon | `tinexus-notifications` | C++20 | Pure C++20 (`sd-bus`) | `org.freedesktop.Notifications` service |
| Settings Daemon | `tinexus-settings` | C++20 | Pure C++20 (`sd-bus`) | Atomic TOML storage & `io.tinexus.shell.Settings` signals |
| Settings UI | `tinexus-settings-ui` | C++20 + QML | Qt 6 / QML | Unified graphical System Settings (`JellyFluid`) |
| Clipboard Daemon | `tinexus-clipd` | C++20 | Pure C++20 / Wayland | `wlr-data-control` clipboard persistence & hint filtering |
| Wallpaper Engine | `tinexus-wallpaper` | C++20 | Wayland SHM + `stb_image.h` | `wlr-layer-shell` wallpaper renderer & solar schedule |
| Lock Screen | `tinexus-lock` / `tinexus-switch-login` | C++20 + QML | Qt 6 + `LayerShellQt` + PAM | `ext-session-lock-v1` PAM lock screen |
| Polkit & Screen Cast | `tinexus-polkit-agent` / `tinexus-screencast-chooser` | C++20 + QML | Qt 6 / `PolkitQt6-1` | Graphical auth & PipeWire capture dialogs |
| Native App Suite | `tinexus-{files,terminal,monitor,about,edit,photos,calc}` | C++20 + QML | Qt 6 (`libvterm` in terminal) | First-party desktop productivity & system utilities |
| OS Installer | Calamares + `tinexus-installer` | C++ / QML / POSIX sh | `calamares` (`GPL-3.0+`) | Live ISO graphical installation & partitioning |
| App Store *(Planned)* | `tinexus-store` | Planned (`src/store/` TBD) | Qt 6 + `libflatpak` | **Future Scope:** Graphical Flatpak software storefront |

---

## 4. Module Interaction Map

```mermaid
graph LR
    subgraph "IPC: D-Bus"
        DBUS[("D-Bus\nSystem/Session Bus")]
    end

    COMP["tinexus-comp"]
    SERVICED["tinexus-serviced"]
    LAUNCHER["tinexus-launcher"]
    NOTIF["tinexus-notifications"]
    SETTINGS["tinexus-settings"]
    CLIP["tinexus-clipd"]
    SEARCHD["tinexus-searchd"]
    WALLPAPER["tinexus-wallpaper"]
    LOCK["tinexus-lock"]
    SYSTEMD["systemd/logind"]
    APPS["Applications"]

    COMP <-->|Wayland Protocol| APPS
    COMP <-->|Wayland Protocol| LAUNCHER
    COMP <-->|Wayland Protocol| LOCK
    COMP <-->|Wayland Protocol| WALLPAPER

    SERVICED <-->|D-Bus| DBUS
    LAUNCHER <-->|D-Bus| DBUS
    NOTIF <-->|D-Bus| DBUS
    SETTINGS <-->|D-Bus| DBUS
    CLIP <-->|D-Bus| DBUS
    SEARCHD <-->|D-Bus| DBUS
    WALLPAPER <-->|D-Bus| DBUS
    COMP <-->|D-Bus| DBUS
    SYSTEMD <-->|D-Bus| DBUS

    APPS -.->|freedesktop Notifications| NOTIF
    SETTINGS -.->|Config Change Events| COMP
    SETTINGS -.->|Config Change Events| LAUNCHER
    SEARCHD -.->|Search Results| LAUNCHER
    CLIP -.->|Clipboard History| LAUNCHER
    NOTIF -.->|Notification Data| LAUNCHER
```

### 4.1 Key Interaction Contracts

| Interaction | Protocol | Interface Name |
|---|---|---|
| Launcher <-> Compositor | Wayland / D-Bus | `io.tinexus.shell.Launcher`, `tinexus-global-shortcut-v1` |
| App -> Notification Daemon | D-Bus | `org.freedesktop.Notifications` / `io.tinexus.shell.Notifications` |
| Launcher / Shell <-> Search Engine | D-Bus / Socket | `io.tinexus.shell.Search` (`tinexus-searchd`) |
| Shell <-> Clipboard | D-Bus | `io.tinexus.shell.Clipboard` (`tinexus-clipd`) |
| Supervisor -> Systemd | D-Bus | `org.freedesktop.login1.Manager` / `io.tinexus.shell.Supervisor` |
| Settings Daemon -> All | D-Bus | `io.tinexus.shell.Settings` |
| Lock Screen <-> Session | D-Bus | `io.tinexus.shell.Session` |

---

## 5. Rendering Pipeline

### 5.1 Frame Production Pipeline

```mermaid
graph TD
    subgraph "Input"
        APP["Wayland Application"]
        DAMAGE["Damage Region (Dirty Rects)"]
    end

    subgraph "Compositor Core (tinexus-comp)"
        SCENE["wlroots Scene Graph"]
        LAYOUT["Layout Engine\n(window positions, workspaces)"]
        DAMAGE2["Damage Accumulator"]
        RENDERER["wlroots Renderer\n(Vulkan / GLES2)"]
    end

    subgraph "GPU"
        FRAMEBUF["Framebuffer\n(DRM/KMS)"]
        VBLANK["Vertical Blank\nInterrupt"]
    end

    subgraph "Display"
        MONITOR["Physical Monitor"]
    end

    APP -->|wl_surface.commit + wl_buffer| SCENE
    SCENE --> DAMAGE
    DAMAGE --> DAMAGE2
    LAYOUT --> SCENE
    DAMAGE2 --> RENDERER
    RENDERER -->|DMA-BUF / GBM| FRAMEBUF
    FRAMEBUF -->|DRM page flip| VBLANK
    VBLANK -->|send frame callbacks| APP
    VBLANK --> MONITOR
```

### 5.2 Rendering Backend Strategy

| Backend | Status | Use Case |
|---|---|---|
| **Vulkan** | Primary (v1.0) | Modern discrete and integrated GPUs |
| **OpenGL ES 3.2** | Fallback (v1.0) | Older hardware, virtual machines |
| **LLVMpipe (Software)** | Emergency Fallback | No GPU, CI testing, VMs |

### 5.3 Frame Scheduling

Tinexus Shell uses **vblank-synchronized frame scheduling**:

1. Compositor registers for DRM vblank interrupt
2. At each vblank, compositor scans accumulated damage from all surfaces
3. Only damaged regions are re-rendered (scissor optimization)
4. Frame is submitted via DRM page flip (atomic or legacy)
5. `wl_surface.frame` callbacks are sent to clients after flip confirmation

This ensures **tear-free rendering** and **minimal GPU work** (only damaged regions processed).

---

## 6. Wayland Integration

### 6.1 Supported Wayland Protocols

| Protocol | Status | Notes |
|---|---|---|
| `xdg-shell` | Required | Application windows |
| `xdg-decoration-unstable-v1` | Required | Server-side window decorations |
| `wlr-layer-shell-unstable-v1` | Required | TopBar, dock, launcher, wallpaper, lock overlays |
| `wlr-foreign-toplevel-management-unstable-v1` | Required | Dock window tracking & `AltTabHudWindow` |
| `wlr-data-control-unstable-v1` | Required | Background clipboard monitoring (`tinexus-clipd`) |
| `wlr-screencopy-unstable-v1` | Required | Screenshot utility support (`tinexus-screenshot`) |
| `org-kde-kwin-blur` | Required | Client-requested Dual-Kawase backdrop blur |
| `zwp-idle-inhibit-unstable-v1` | Required | Prevent sleep during fullscreen playback |
| `wlr-output-management-unstable-v1` | Required | Display configuration |
| `xdg-output-unstable-v1` | Required | Multi-monitor output geometry |
| `xwayland` | Required | Legacy X11 application compatibility |
| `ext-session-lock-v1` | Required | Secure Wayland screen lock protocol |

### 6.2 wlroots Integration Points

```mermaid
graph LR
    COMP["tinexus-comp"]

    subgraph "wlroots Subsystems"
        WL_BACKEND["wlr_backend\n(DRM/KMS, Headless, X11)"]
        WL_RENDERER["wlr_renderer\n(Vulkan/GLES)"]
        WL_ALLOCATOR["wlr_allocator\n(GBM/DMABUF)"]
        WL_SCENE["wlr_scene\n(Scene graph)"]
        WL_INPUT["wlr_input_device\n(libinput)"]
        WL_SEAT["wlr_seat\n(Input focus)"]
        WL_OUTPUT["wlr_output\n(Monitor management)"]
        WL_XWL["wlr_xwayland\n(XWayland integration)"]
    end

    COMP --> WL_BACKEND
    COMP --> WL_RENDERER
    COMP --> WL_ALLOCATOR
    COMP --> WL_SCENE
    COMP --> WL_INPUT
    COMP --> WL_SEAT
    COMP --> WL_OUTPUT
    COMP --> WL_XWL
```

### 6.3 Compositor Process Isolation Rule

> **CRITICAL RULE (enforced via code review):** The compositor process (`tinexus-comp`) MUST NOT:
> - Load any user-provided shared libraries (.so files)
> - Execute any shell commands
> - Load plugin code
> - Open network connections
> - Parse complex user-provided data (except settings via the settings daemon)

The compositor's attack surface must remain minimal.

---

## 7. Launcher Architecture

### 7.1 Launcher Process Architecture

```mermaid
graph TD
    subgraph "tinexus-launcher Process"
        QML["QML UI Layer\n(animations, layout, visual)"]
        CONTROLLER["Launcher Controller\n(C++ - orchestrator)"]
        SEARCH_MGR["Search Manager\n(provider registry)"]
        RESULT_RANKER["Result Ranker\n(frequency + relevance scoring)"]
        HISTORY["Usage History\n(SQLite, local)"]

        subgraph "Built-in Search Providers (tinexus-searchd)"
            SP_APPS["App Provider\n(reads tinexus_indexer snapshot)"]
            SP_SYS["System Actions Provider"]
            SP_CALC["Calculator Provider"]
            SP_CLIP["Clipboard Integration\n(D-Bus -> tinexus-clipd)"]
            SP_FILES["Recent Files Provider"]
            SP_NOTIF["Notifications Provider"]
        end

        subgraph "External Search Providers (Future)"
            SP_AI["AI/NLP Provider\n(v2.0, local model)"]
            SP_PLUGIN["Plugin Providers\n(sandboxed processes)"]
        end
    end

    subgraph "Wayland Integration"
        LAYER_SHELL["zwlr_layer_shell_v1\n(appear above all windows)"]
        GLOBAL_SHORTCUT["Global Shortcut\n(compositor D-Bus signal)"]
    end

    USER_INPUT["User Input (keyboard)"]
    USER_INPUT --> QML
    QML --> CONTROLLER
    CONTROLLER --> SEARCH_MGR
    SEARCH_MGR --> SP_APPS
    SEARCH_MGR --> SP_SYS
    SEARCH_MGR --> SP_CALC
    SEARCH_MGR --> SP_CLIP
    SEARCH_MGR --> SP_FILES
    SEARCH_MGR --> SP_NOTIF
    SEARCH_MGR --> SP_AI
    SEARCH_MGR --> SP_PLUGIN

    SP_APPS --> RESULT_RANKER
    SP_SYS --> RESULT_RANKER
    SP_CALC --> RESULT_RANKER
    SP_CLIP --> RESULT_RANKER
    SP_FILES --> RESULT_RANKER

    RESULT_RANKER --> HISTORY
    RESULT_RANKER --> QML

    GLOBAL_SHORTCUT --> CONTROLLER
    CONTROLLER --> LAYER_SHELL
```

### 7.2 Search Provider Interface

All search providers implement the `ISearchProvider` interface:

```
interface ISearchProvider {
    name()          → string
    icon()          → string (icon name)
    priority()      → int (lower = higher priority)
    canHandle(query: string)  → bool
    search(query: string, maxResults: int) → SearchResultList
    activate(result: SearchResult) → void
}
```

This interface is the **most critical architectural contract** in the launcher. All future providers (AI, plugins) must implement this interface exactly.

### 7.3 Result Ranking Algorithm

```
score = base_relevance_score
      + (launch_frequency_bonus × log(launches + 1))
      + (recency_bonus × (1 / days_since_last_use))
      + (exact_match_bonus × is_exact_match)
      + (prefix_match_bonus × is_prefix_match)
```

Results are sorted by `score` descending. The ranking algorithm is:
1. **Deterministic** — Same query always produces same ordering (no randomness)
2. **Personalizable** — Frequency/recency bonuses adapt to user behavior
3. **Category-aware** — System actions always appear before app results for action-typed queries

### 7.4 Launcher Open/Close Animation Sequence

```
Alt+Space pressed
  |
  v
Compositor detects global shortcut (ShortcutEngine)
  |
  v
D-Bus signal / activation: io.tinexus.shell.Launcher ("launcher_toggle")
  |
  v
tinexus-launcher receives signal (< 5ms)
  |
  v
QML Liquid Drop transition (opacity 0 -> 1, JellyFluid blur >= 22px)
  |
  v
Launcher visible, search field focused; queries tinexus-searchd (< 50ms)
```

---

## 8. Wallpaper Engine

### 8.1 Architecture

```mermaid
graph TD
    subgraph "tinexus-wallpaper Process (Pure C++20)"
        WP_LOADER["Image Loader\n(stb_image.h)"]
        WP_CACHE["Decoded Pixel Cache\n(ARGB8888 / SHM)"]
        WP_RENDERER["Wayland SHM Surface\n(wlr-layer-shell BACKGROUND)"]
        WP_ANIM["Solar Crossfade Engine\n(SIMD crossfade_lerp)"]
        WP_CONFIG["Settings Watcher\n(io.tinexus.shell.Settings / TOML)"]
    end

    subgraph "Compositor Interface"
        LAYER["zwlr_layer_shell_v1\n(BACKGROUND layer)"]
        OUTPUT["wlr_output (per monitor)"]
    end

    WP_LOADER --> WP_CACHE
    WP_CACHE --> WP_RENDERER
    WP_RENDERER --> WP_ANIM
    WP_ANIM --> LAYER
    LAYER --> OUTPUT
    WP_CONFIG --> WP_LOADER
```

### 8.2 Wallpaper Surface Properties

- **Layer:** `ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND` (below all windows)
- **Anchor:** All edges (fills entire output)
- **Exclusive Zone:** 0 (no space reserved — full screen)
- **One surface per output** — independent wallpaper per monitor is supported

### 8.3 Wallpaper Change Transition

When a new wallpaper is selected:
1. New image loaded and decoded to GPU texture (async, off render thread)
2. Crossfade animation: 600ms ease-in-out opacity transition
3. Old texture released after transition complete

---

## 9. Notification Engine

### 9.1 Architecture

```mermaid
graph TD
    subgraph "Applications"
        APP1["App 1"]
        APP2["App 2"]
        APP3["App N"]
    end

    DBUS_IFACE["D-Bus: org.freedesktop.Notifications"]

    subgraph "tinexus-notifications Process"
        NOTIF_SRV["Notification Server\n(D-Bus service)"]
        NOTIF_QUEUE["Notification Queue\n(priority-sorted)"]
        NOTIF_HIST["Notification History\n(session-scoped)"]
        NOTIF_RULES["Suppression Rules\n(DND, per-app)"]
    end

    NOTIF_SURFACE["Notification Surface\n(QML, layer-shell OVERLAY)"]

    APP1 -->|D-Bus Notify()| DBUS_IFACE
    APP2 -->|D-Bus Notify()| DBUS_IFACE
    APP3 -->|D-Bus Notify()| DBUS_IFACE

    DBUS_IFACE --> NOTIF_SRV
    NOTIF_SRV --> NOTIF_RULES
    NOTIF_RULES --> NOTIF_QUEUE
    NOTIF_QUEUE --> NOTIF_HIST
    NOTIF_QUEUE --> NOTIF_SURFACE
```

### 9.2 Notification Priority Handling

| Urgency | Auto-dismiss | DND Override | Position |
|---|---|---|---|
| Low | 3 seconds | Suppressed in DND | Top-right |
| Normal | 5 seconds | Suppressed in DND | Top-right |
| Critical | Never | Always shown | Top-right, red accent |

### 9.3 Notification Surface Properties

- **Layer:** `ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY` (above all windows, below lock screen)
- **Anchor:** Top + Right
- **Exclusive Zone:** Notification height (pushes content down)
- **One notification stack per output**

---

## 10. Window Management Architecture

### 10.1 Window Manager State Machine

```mermaid
stateDiagram-v2
    [*] --> Mapped : App creates xdg_surface + xdg_toplevel
    Mapped --> Focused : User click or Alt+Tab
    Focused --> Unfocused : Another window focused
    Focused --> Minimized : User minimizes
    Minimized --> Focused : User restores from launcher
    Focused --> Maximized : User maximizes
    Maximized --> Focused : User restores
    Focused --> Fullscreen : App requests fullscreen
    Fullscreen --> Focused : App exits fullscreen
    Focused --> [*] : App closes xdg_toplevel
    Unfocused --> [*] : App closes
    Minimized --> [*] : App closes
```

### 10.2 Workspace Model

```
Workspace Array (dynamic, 1–10)
│
├── Workspace 1 (default)
│   ├── Window: Web Browser
│   ├── Window: Terminal
│   └── Window: Code Editor (focused)
│
├── Workspace 2
│   └── Window: Chat Client
│
└── Workspace N (...)
```

**Workspace Rules:**
- Workspaces are created on demand (first window sent to new workspace)
- Empty workspaces are automatically removed (except the last one)
- Workspace switch animations: slide left/right, 200ms ease-in-out

### 10.3 Window Decoration Strategy

- Default: Server-side decorations (compositor draws title bar)
- Per-app override: Client-side decorations for GTK/Qt apps that prefer it
- Title bar design: Minimal (title text, close/min/max buttons)
- Title bar height: 32px (scaled for HiDPI)

---

## 11. Search Engine Architecture

### 11.1 App Index Structure

```
AppIndex {
    entries: HashMap<AppId, AppEntry>
    trigram_index: TrigramIndex<AppId>
    display_order: Vec<AppId>
}

AppEntry {
    id: AppId (e.g., "org.mozilla.firefox")
    name: String
    description: String
    exec: String
    icon_name: String
    categories: Vec<String>
    launch_count: u32
    last_launched: Timestamp
}
```

### 11.2 Trigram Search Algorithm

Tinexus Shell uses **trigram decomposition with edit-distance scoring** for search:

```
Query: "fire"
Trigrams: ["fir", "ire"]

For each AppEntry:
  entry_trigrams = decompose(entry.name + entry.description)
  intersection = query_trigrams ∩ entry_trigrams
  score = |intersection| / |query_trigrams|  (Jaccard similarity)
  
If score > threshold: candidate
Sort candidates by: score DESC, frequency DESC, recency DESC
```

**Why not a full-text search library (Xapian)?**
- Xapian is excellent but is an additional dependency
- Our search corpus is small (≤10,000 apps)
- Custom trigram index fits entirely in L2 cache
- No disk I/O during search (index is RAM-resident)
- Re-evaluate at v2.0 if AI/NLP integration requires more sophisticated indexing

### 11.3 Index Rebuild Strategy

| Trigger | Action |
|---|---|
| Startup | Full rebuild in background thread |
| New .desktop file detected (inotify) | Incremental update (add/remove) |
| .desktop file modified (inotify) | Update that entry |
| App launched | Update frequency counter (async) |

---

## 12. Session Manager Architecture

### 12.1 Session Manager Responsibilities

```mermaid
graph TD
    SM["tinexus-serviced"]
    
    SM -->|"Start (ordered)"| SRV_SETTINGS["tinexus-settings"]
    SM -->|"Start (ordered)"| SRV_SEARCH["tinexus-searchd"]
    SM -->|"Start (parallel)"| SRV_NOTIF["tinexus-notifications"]
    SM -->|"Start (parallel)"| SRV_CLIP["tinexus-clipd"]
    SM -->|"Start (after comp)"| SRV_SHELL["tinexus-shell + tinexus-dock"]
    SM -->|"Start (after comp)"| SRV_LAUNCHER["tinexus-launcher"]
    SM -->|"Start (after comp)"| SRV_WALLPAPER["tinexus-wallpaper"]
    
    SM -->|"Monitor + restart on crash"| SRV_NOTIF
    SM -->|"Monitor + restart on crash"| SRV_CLIP
    SM -->|"Monitor + restart on crash"| SRV_LAUNCHER
    
    SM -->|"logind integration"| SYSTEMD["systemd-logind"]
    SM -->|"idle protocol"| IDLE["ext-idle-notify / Session Guard"]
```

### 12.2 Daemon Supervision

Each daemon registers with the session manager via D-Bus at startup. The session manager:
1. Tracks each daemon's PID
2. Monitors process health via SIGCHLD / D-Bus watchdog heartbeats
3. Attempts restart (up to 3 times in 60 seconds) on crash
4. After 3 failures, marks daemon as "failed" and shows notification
5. If compositor fails: session is abandoned (cannot recover from compositor crash safely)

---

## 13. Settings Architecture

### 13.1 Settings Storage

```
~/.config/tinexus/
├── settings.toml       # Unified appearance, accent, dock & desktop preferences
├── shortcuts.toml      # Global keybinding overrides
├── compositor.toml     # Display, workspaces, input tuning
├── launcher.toml       # Launcher behavior
└── notifications.toml  # Per-app & DND settings
```

### 13.2 Settings Change Flow

```mermaid
sequenceDiagram
    participant UI as Settings UI
    participant Daemon as tinexus-settings
    participant Comp as tinexus-comp
    participant Launcher as tinexus-launcher

    UI->>Daemon: SetValue("theme.accent_color", "#FF6B35")
    Daemon->>Daemon: Validate value
    Daemon->>Daemon: Write to TOML file (atomic write)
    Daemon->>Comp: SettingChanged signal (D-Bus)
    Daemon->>Launcher: SettingChanged signal (D-Bus)
    Comp->>Comp: Apply new accent color
    Launcher->>Launcher: Apply new accent color
    Note over UI: Change visible immediately
```

### 13.3 Atomic Settings Write

To prevent settings corruption:
1. Write new config to `filename.toml.tmp`
2. fsync `filename.toml.tmp`
3. Rename `filename.toml.tmp` → `filename.toml` (atomic on POSIX)
4. Never write directly to the live file

---

## 14. IPC Design

### 14.1 D-Bus Service Registry

| Bus Name | Type | Service |
|---|---|---|
| `io.tinexus.shell.Compositor` | Session | `tinexus-comp` |
| `io.tinexus.shell.Supervisor` | Session | `tinexus-serviced` |
| `io.tinexus.shell.Session` | Session | `tinexus-session` |
| `io.tinexus.shell.Search` | Session | `tinexus-searchd` |
| `io.tinexus.shell.Launcher` | Session | `tinexus-launcher` |
| `io.tinexus.shell.Dock` | Session | `tinexus-dock` |
| `io.tinexus.shell.Settings` | Session | `tinexus-settings` |
| `io.tinexus.shell.Notifications` | Session | `tinexus-notifications` |
| `io.tinexus.shell.Clipboard` | Session | `tinexus-clipd` |
| `io.tinexus.shell.Wallpaper` | Session | `tinexus-wallpaper` |
| `org.freedesktop.Notifications` | Session | `tinexus-notifications` (standard alias) |

### 14.2 High-Frequency IPC: Unix Domain Sockets

For sub-millisecond transfers and optional legacy broker compatibility, Unix domain sockets reside under `/run/user/{uid}/tinexus/`:
- `/run/user/{uid}/tinexus/ipc.sock` (`tinexus-ipcd` broker)
- `/run/user/{uid}/tinexus/search.sock` (`tinexus-searchd` stream endpoint)

**Message format (binary, little-endian):**
```
[4 bytes: message type]
[4 bytes: payload length]
[N bytes: payload (MessagePack encoded)]
```

### 14.3 IPC Security

- All D-Bus services use **Unix socket peer credentials** for caller identification
- Services check UID of caller before executing privileged operations
- `polkit` used for system-level actions (shutdown, restart) requiring privilege escalation
- No network sockets — all IPC is local only

---

## 15. Thread Model

### 15.1 tinexus-comp Thread Model

| Thread | Name | Role |
|---|---|---|
| Main | `comp-main` | Wayland event loop, protocol handling |
| Render | `comp-render` | GPU rendering, frame submission |
| Input | `comp-input` | libinput event processing |
| Backend | `comp-backend` | DRM/KMS, hotplug detection |

**Rule:** No UI work on non-main threads. No GPU calls outside the render thread.

### 15.2 tinexus-launcher Thread Model

| Thread | Name | Role |
|---|---|---|
| Main/UI | `launcher-ui` | Qt event loop, QML rendering |
| Search | `launcher-search` | Search provider queries (async) |
| Indexer Client | `launcher-idx` | D-Bus communication with indexer |
| D-Bus | `launcher-dbus` | D-Bus event handling (Qt D-Bus) |

**Rule:** All search is performed off the UI thread. Results are delivered to UI thread via Qt signals.

### 15.3 tinexus-indexer Thread Model

| Thread | Name | Role |
|---|---|---|
| Main | `indexer-main` | D-Bus event loop, result serving |
| FS Watcher | `indexer-watch` | inotify event processing |
| Index Builder | `indexer-build` | Background index construction/update |

---

## 16. Memory Strategy

### 16.1 C++ Memory Management Rules

1. **No raw `new`/`delete`** in Tinexus Shell code (except RAII wrappers for C library types)
2. **Ownership:** Use `std::unique_ptr<T>` for exclusive ownership
3. **Shared ownership:** Use `std::shared_ptr<T>` only when truly required; document why
4. **C library handles:** Always wrapped in RAII:
   ```cpp
   struct WlrOutputDeleter {
       void operator()(wlr_output* o) { wlr_output_destroy(o); }
   };
   using UniqueOutput = std::unique_ptr<wlr_output, WlrOutputDeleter>;
   ```
5. **Compositor buffers:** Buffer lifecycle managed by wlroots. Never hold references across frame boundaries.

### 16.2 GPU Memory Management

- Wallpaper textures: Load on demand, release on wallpaper change
- App icon textures: Loaded into GPU on first display, cached in GPU memory (LRU, max 64MB)
- Launcher blur texture: Recomputed when launcher opens (or cached if compositor provides snapshot)

### 16.3 App Index Memory Budget

| Component | Memory Target |
|---|---|
| Raw app index (10,000 entries) | ≤ 5MB |
| Trigram index | ≤ 3MB |
| Icon name cache | ≤ 1MB |
| Frequency/recency data | ≤ 512KB |
| **Total indexer** | **≤ 10MB** |

---

## 17. Caching Strategy

### 17.1 Cache Taxonomy

| Cache | Location | Persistence | Eviction |
|---|---|---|---|
| App index | RAM (tinexus-indexer) | Rebuilt on start | N/A — full rebuild |
| Icon cache | `~/.cache/tinexus/icons/` | Persistent | LRU, max 200MB |
| Thumbnail cache | `~/.cache/tinexus/thumbnails/` | Persistent | LRU, max 500MB |
| Clipboard history | `~/.local/share/tinexus/clipboard.db` | Session (cleared on logout) | 50 entries FIFO |
| Usage history | `~/.local/share/tinexus/usage.db` | Persistent | Compact log |
| Wallpaper texture | GPU VRAM | Session | Replaced on change |

### 17.2 Cache Invalidation Rules

- **App index:** Invalidated by inotify events on `/usr/share/applications/` and `~/.local/share/applications/`
- **Icon cache:** Invalidated by mtime change on source icon file
- **Thumbnail cache:** Invalidated by mtime change on source file

---

## 18. Future AI Layer

> This section documents the architecture for the v2.0 AI Layer to ensure v1.0 design does not preclude it.

### 18.1 Design Constraints

1. AI must run entirely **locally** (no cloud API calls)
2. AI model must use **≤2GB RAM** and **≤2GB disk**
3. AI response time target: **≤500ms** for command parsing
4. AI must be implemented as a **search provider plugin** — no changes to launcher core
5. AI model loading must be **lazy** (only when user first uses AI feature)

### 18.2 AI Provider Architecture

```mermaid
graph TD
    USER["User: 'open my Python project'"]
    LAUNCHER_SEARCH["Launcher Search Manager"]
    AI_PROVIDER["AI Search Provider\n(ISearchProvider implementation)"]
    
    subgraph "tinexus-ai-service Process"
        NLP["NLP Command Parser\n(llama.cpp / local model)"]
        INTENT["Intent Classifier\n(open, search, calculate, system)"]
        CONTEXT["Context Manager\n(recent apps, time, workspace)"]
    end
    
    RESULT["SearchResult: Open Editor in ~/projects/python"]
    
    USER --> LAUNCHER_SEARCH
    LAUNCHER_SEARCH --> AI_PROVIDER
    AI_PROVIDER --> NLP
    NLP --> INTENT
    INTENT --> CONTEXT
    CONTEXT --> RESULT
    RESULT --> LAUNCHER_SEARCH
```

### 18.3 v1.0 AI Preparation Checklist

These items in v1.0 must be designed to support the future AI layer without modifications:

- [ ] `ISearchProvider` interface must be finalized and stable
- [ ] Launcher search manager must support **async providers** with timeout
- [ ] Result type system must support **AI-generated actions** (not just app launches)
- [ ] Usage history API must be accessible to the AI context manager

---

## 19. Future Plugin Layer

### 19.1 Plugin Architecture Philosophy

> Plugins MUST NOT run in the compositor or launcher process. Ever.

```mermaid
graph TD
    LAUNCHER["tinexus-launcher"]
    
    subgraph "Plugin Host Process (tinexus-plugin-host)"
        PLUGIN_REGISTRY["Plugin Registry"]
        PLUGIN_SANDBOX["Sandbox Manager"]
        
        subgraph "Plugin Process A (isolated)"
            P_MANIFEST["Plugin Manifest Parser"]
            P_API["Plugin API Handler"]
            P_LOGIC["Plugin Logic"]
        end
        
        subgraph "Plugin Process B (isolated)"
            P2_MANIFEST["Plugin Manifest Parser"]
            P2_API["Plugin API Handler"]
            P2_LOGIC["Plugin Logic"]
        end
    end
    
    LAUNCHER -->|"D-Bus: search(query)"| PLUGIN_REGISTRY
    PLUGIN_REGISTRY --> PLUGIN_SANDBOX
    PLUGIN_SANDBOX --> P_LOGIC
    P_LOGIC --> P_API
    P_API -->|"D-Bus: results"| LAUNCHER
```

### 19.2 Plugin Security Model

- Plugin process has restricted filesystem access (only its own data directory)
- Plugin process cannot call `exec()` or `fork()` (seccomp-bpf filter)
- Plugin process has no network access by default (requires explicit permission grant)
- Plugin communication with launcher: JSON over Unix domain socket (timeout: 200ms)
- Plugin crash: Plugin host marks it failed, notifies launcher, continues operating

### 19.3 Plugin Manifest Format (v2.0 Draft)

```toml
[plugin]
id = "io.example.MyPlugin"
name = "My Plugin"
version = "1.0.0"
author = "Example Developer"
description = "Does something useful"
min_platform_version = "1.0.0"

[permissions]
network = false
filesystem = ["~/.local/share/my-plugin"]
clipboard_read = false
clipboard_write = false

[search]
provides_search = true
query_prefix = "!my"  # optional, narrows when this plugin is queried

[executable]
binary = "my-plugin-binary"
```

---

## 20. Lifecycle Diagram

### 20.1 Component Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Initializing : Session manager starts component

    Initializing --> Ready : D-Bus "Ready" signal sent
    Initializing --> Failed : Init error (3x retry)

    Ready --> Active : Receives work
    Active --> Ready : Work complete, idle

    Ready --> Degraded : Non-critical subsystem fails
    Degraded --> Ready : Subsystem recovered

    Ready --> Stopping : Session shutdown signal
    Active --> Stopping : Session shutdown signal

    Stopping --> [*] : Clean shutdown complete
    Failed --> [*] : Session manager gives up (notification shown)
```

### 20.2 Full Session Lifecycle

```mermaid
sequenceDiagram
    participant Login as Display Manager
    participant SM as tinexus-session
    participant Core as Core Services
    participant UI as UI Components
    participant User

    Login->>SM: Exec session (PAM auth complete)
    SM->>Core: Start in dependency order
    Core-->>SM: All ready
    SM->>UI: Start compositor + wallpaper + launcher
    UI-->>SM: All ready
    SM-->>Login: Session running
    User->>UI: Interact (Alt+Space, Super+Tab, Alt+Tab, apps)
    Note over User,UI: Session active (seconds to days)
    User->>UI: Shutdown action
    UI->>SM: RequestShutdown()
    SM->>UI: Stop all UI components
    SM->>Core: Stop all services (reverse order)
    SM->>Login: Session ended
    Login->>Login: Return to login screen
```

---

*Document End: 03_SYSTEM_ARCHITECTURE.md*  
*Next: 04_FOLDER_STRUCTURE.md*
