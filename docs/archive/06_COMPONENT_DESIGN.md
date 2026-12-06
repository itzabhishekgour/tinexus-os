# Tinexus Shell — Component Design Specification

> **Document:** 06_COMPONENT_DESIGN.md  
> **Version:** 1.0.0  
> **Status:** FROZEN  
> **Classification:** Public — Open Source  
> **Depends on:** 03_SYSTEM_ARCHITECTURE.md, 05_UI_UX_GUIDELINES.md

---

## Table of Contents

1. [Component Design Principles](#1-component-design-principles)
2. [Launcher Component](#2-launcher-component)
3. [Wallpaper Engine Component](#3-wallpaper-engine-component)
4. [Search Engine Component](#4-search-engine-component)
5. [Power/Session Component](#5-powersession-component)
6. [Notification Component](#6-notification-component)
7. [Settings Component](#7-settings-component)
8. [Animation Component](#8-animation-component)
9. [Theme Component](#9-theme-component)
10. [App Indexer Component](#10-app-indexer-component)
11. [Shortcut Manager Component](#11-shortcut-manager-component)
12. [Window Controller Component](#12-window-controller-component)
13. [Clipboard Component](#13-clipboard-component)
14. [Plugin System Component](#14-plugin-system-component)
15. [Future AI Component](#15-future-ai-component)
16. [Terminal Component](#16-terminal-component)
17. [File Manager Component](#17-file-manager-component)
18. [Dock Component](#18-dock-component)

---

## 1. Component Design Principles

### 1.1 Component Contract

Every Tinexus Shell component must:

1. **Have a clear single responsibility** — Components that do two things should be two components
2. **Expose a stable D-Bus interface** — Internal implementation may change; the D-Bus interface must not change without a version bump
3. **Be testable in isolation** — Every component must work without other components being available (graceful degradation)
4. **Produce structured logs** — All logs go to systemd journal in JSON format
5. **Respect its resource budget** — Memory and CPU budgets from `08_PERFORMANCE.md` are enforced

### 1.2 Component Documentation Template

Each component section follows this structure:
- **Responsibility** — What this component does and only this
- **Process model** — How it runs
- **Public API** — D-Bus interface
- **Internal design** — Key data structures and algorithms
- **State machine** — Lifecycle states
- **Dependencies** — What it needs to function
- **Error handling** — What can go wrong and how it's handled
- **Testing strategy** — How to verify it works

---

## 2. Launcher Component

### 2.1 Responsibility

The Launcher component (`tinexus-launcher`) is the **primary user interface** of Tinexus Shell. It is a Wayland surface that appears as an overlay on top of all applications when triggered. It provides:
- Application search and launch
- System action execution
- Clipboard history access
- Recent files access
- Inline calculation
- Notification history access

### 2.2 Process Model

```
tinexus-launcher (process)
├── Main Thread (Qt 6 / QML event loop)
│   ├── QML engine (LauncherWindow.qml + JellyFluid / Theme tokens)
│   ├── D-Bus service (io.tinexus.shell.Launcher)
│   └── Wayland surface management (LayerShellQt overlay)
└── IPC / D-Bus Client Bridge (LauncherBridge)
    ├── Queries tinexus-searchd (io.tinexus.shell.Search / search.sock)
    ├── Clipboard integration (io.tinexus.shell.Clipboard)
    └── Compositor shortcut triggers (Alt+Space)
```

### 2.3 D-Bus Interface

```xml
<!-- io.tinexus.shell.Launcher -->
<interface name="io.tinexus.shell.Launcher">

  <!-- Methods -->
  <method name="Open">
    <!-- Opens the launcher surface -->
  </method>
  
  <method name="Close">
    <!-- Closes/hides the launcher surface -->
  </method>
  
  <method name="OpenWithQuery">
    <arg name="query" type="s" direction="in"/>
    <!-- Opens launcher with pre-filled query -->
  </method>
  
  <!-- Signals -->
  <signal name="LauncherOpened"/>
  <signal name="LauncherClosed"/>
  <signal name="AppLaunched">
    <arg name="app_id" type="s"/>
    <arg name="exec_path" type="s"/>
  </signal>
  
  <!-- Properties -->
  <property name="IsVisible" type="b" access="read"/>
  <property name="CurrentQuery" type="s" access="read"/>
  
</interface>
```

### 2.4 Internal Design

#### 2.4.1 LauncherController Class

```
LauncherController
├── m_waylandSurface: LayerShellSurface
├── m_searchManager: SearchManager
├── m_resultRanker: ResultRanker
├── m_usageHistory: UsageHistory
├── m_dbusService: LauncherDBusService
│
├── open() → triggers surface visibility + focus
├── close() → hides surface, clears query
├── onQueryChanged(query: str) → triggers async search
├── onResultActivated(result: SearchResult) → executes result
└── onShortcutReceived() → D-Bus slot from compositor
```

#### 2.4.2 Search Flow

```
User types "term"
    |
[Main Thread] LauncherBridge relays query to tinexus-searchd
    |
[tinexus-searchd] ProviderManager fan-out:
    |-- AppProvider (backed by tinexus_indexer snapshot) -> [Tinexus Terminal, ...]
    |-- SystemProvider -> []
    |-- CalculatorProvider -> false
    |
[tinexus-searchd] RankingPipeline ranks candidates (trigram + prefix + recency)
    |
[Main Thread] LauncherBridge updates QML model -> LauncherWindow.qml renders
```

#### 2.4.3 Layer-Shell Surface Setup

```cpp
// Pseudocode: how launcher surface is configured
surface.setLayer(ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY);
surface.setAnchor(ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                  ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                  ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                  ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
surface.setKeyboardInteractivity(ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
surface.setSize(0, 0);  // Full screen passthrough (rendering handled by QML)
surface.setExclusiveZone(-1);  // Does not push other surfaces
```

### 2.5 State Machine

```mermaid
stateDiagram-v2
    [*] --> Initializing : Process start
    Initializing --> Idle : Surface ready, hidden
    Idle --> Open : Alt+Space / D-Bus Open()
    Open --> Searching : User types query
    Searching --> DisplayingResults : Results received
    DisplayingResults --> Executing : Enter pressed
    Executing --> Idle : Action complete, close
    Open --> Idle : Escape / outside click
    DisplayingResults --> Idle : Escape / outside click
    Idle --> [*] : Session end
```

### 2.6 Dependencies

| Dependency | Type | Required? | Fallback |
|---|---|---|---|
| `tinexus-comp` | D-Bus / Wayland (`Alt+Space`) | Yes | Cannot open without compositor |
| `tinexus-searchd` (+ `tinexus_indexer`) | D-Bus / Socket (search results) | Yes | Search disabled, show empty |
| `tinexus-clipd` | D-Bus (clipboard data) | No | Clipboard section hidden |
| `tinexus-settings` | D-Bus (theme, config) | No | Use built-in defaults |
| `org.freedesktop.Notifications` | D-Bus | No | Notification section hidden |

### 2.7 Error Handling

| Error | Behavior |
|---|---|
| Indexer not available | Show "Search unavailable" in result area |
| Search timeout (>200ms) | Show loading spinner, cancel after 500ms |
| App launch fails | Notification: "{App} failed to launch" |
| Layer-shell not supported | Fall back to regular window (center of screen) |

---

## 3. Wallpaper Engine Component

### 3.1 Responsibility

`tinexus-wallpaper` renders the desktop background as a Wayland layer-shell surface at the `BACKGROUND` layer. It handles:
- Loading and decoding wallpaper images
- Rendering at correct resolution and scaling mode
- Crossfade transitions when wallpaper changes
- Per-monitor wallpaper configuration

### 3.2 Process Model

```
tinexus-wallpaper (pure C++20 process)
├── Main Thread
│   ├── Wayland event loop
│   ├── wlr-layer-shell BACKGROUND surface per monitor
│   └── D-Bus service (io.tinexus.shell.Wallpaper)
├── Image Decoder & Cache
│   ├── Decode PNG/JPEG via vendored stb_image.h
│   └── ARGB8888 / SHM pixel buffer cache + SIMD crossfade_lerp
└── Schedule / Config Watcher
    └── TOML config & solar crossfade transitions
```

### 3.3 D-Bus Interface

```xml
<interface name="io.tinexus.shell.Wallpaper">
  <method name="SetWallpaper">
    <arg name="path" type="s" direction="in"/>
    <arg name="output_name" type="s" direction="in"/> <!-- empty = all monitors -->
    <arg name="mode" type="s" direction="in"/> <!-- fill/fit/stretch/center/tile -->
  </method>
  
  <method name="GetCurrentWallpaper">
    <arg name="output_name" type="s" direction="in"/>
    <arg name="path" type="s" direction="out"/>
  </method>
  
  <signal name="WallpaperChanged">
    <arg name="output_name" type="s"/>
    <arg name="new_path" type="s"/>
  </signal>
</interface>
```

### 3.4 Image Loading Pipeline

```
File path or solar transition received
    |
Validate path (exists, readable, valid image header)
    |
Decode image into ARGB8888 buffer via stb_image.h (no Qt dependency)
    |
Scale/fit to monitor dimensions and copy into Wayland wl_shm buffer
    |
Execute SIMD crossfade_lerp transition and attach/commit wlr-layer-shell surface
```

### 3.5 Performance Optimization

- Wallpaper texture is GPU-resident for the session duration (no re-uploading)
- If monitor resolution changes (mode change, DPI change), texture is re-rendered
- Image decode is never on the render thread (prevents frame drops)
- Large images (>4K) are downsampled before GPU upload if monitor is smaller

---

## 4. Search Engine Component (`tinexus-searchd`)

### 4.1 Responsibility

`tinexus-searchd` is an independent pure C++20 daemon (`io.tinexus.shell.Search`) separated from `tinexus-launcher` and `tinexus-shell`. It coordinates providers (`AppProvider`, `CalculatorProvider`, `SystemProvider`), queries the `tinexus_indexer` `.desktop` snapshot library, and executes `RankingPipeline`.

### 4.2 Search Result Model (`tinexus::searchd`)

```cpp
namespace tinexus::searchd {

// SearchResult type
struct SearchResult {
    std::string id;           // Unique ID (e.g., "app:tinexus-terminal")
    std::string title;        // Display name
    std::string subtitle;     // Description / hint
    std::string icon_name;    // Icon name (from icon theme)
    std::string icon_path;    // Absolute path (alternative to icon_name)
    std::string provider_id;  // Which provider produced this
    float base_score;         // Initial relevance score (0.0 - 1.0)
    std::map<std::string, std::string> metadata;  // Provider-specific data
};

// Provider interface
class ISearchProvider {
public:
    virtual ~ISearchProvider() = default;
    
    // Provider identity
    virtual std::string id() const = 0;         // e.g., "apps"
    virtual std::string displayName() const = 0; // e.g., "Applications"
    virtual std::string iconName() const = 0;    // Section icon
    virtual int priority() const = 0;            // Lower = higher priority
    
    // Query handling
    virtual bool canHandle(const std::string& query) const = 0;
    virtual std::vector<SearchResult> search(
        const std::string& query,
        int maxResults
    ) = 0;
    
    // Result activation
    virtual void activate(const SearchResult& result) = 0;
    
    // Secondary action (Alt+Enter)
    virtual bool hasSecondaryAction(const SearchResult& result) const;
    virtual void activateSecondary(const SearchResult& result);
    
    // Optional: async search support
    virtual bool supportsAsync() const { return false; }
    virtual void searchAsync(
        const std::string& query,
        int maxResults,
        std::function<void(std::vector<SearchResult>)> callback
    ) {}
};

} // namespace tinexus::searchd
```

### 4.3 Built-in Providers

#### AppProvider

```
Data source: src/indexer/ (tinexus_indexer static library compiled into searchd)
Algorithm: Trigram search + prefix + recency bonus
Result type: App launch
Activation: fork/exec via sanitized command argv
```

#### SystemProvider

```
Data source: Built-in system power & control actions
Actions: Lock, Sleep, Restart, Shutdown, Log Out
Algorithm: Fuzzy match on action names
Activation: D-Bus call to io.tinexus.shell.Session / Supervisor / systemd-logind
```

#### CalculatorProvider

```
Data source: In-process pure C++20 expression evaluator
Detection: Query matches arithmetic expression
Result type: Computed numeric result
Activation: Copies computed answer cleanly to clipboard
```

#### Clipboard History Integration

```
Data source: tinexus-clipd (io.tinexus.shell.Clipboard)
Algorithm: Substring search on recent clipboard entries
Trigger: Super+V clipboard history popover or launcher filter
```

#### RecentFilesProvider

```
Data source: ~/.local/share/recently-used.xbel (XDG spec)
Algorithm: Fuzzy match on filename
Result type: File open
Activation: Opens file with default application (xdg-open equivalent)
Only active: When user has selected "Files" tab
```

---

## 5. Supervisor & Session Components (`tinexus-serviced` & `tinexus-session`)

### 5.1 Responsibility

- **`tinexus-serviced`** (`io.tinexus.shell.Supervisor`): Platform daemon supervisor managing dependency graph startup (`dep_graph.cpp`), heartbeat watchdog, crash restart backoff, power profile switching, and `logind` integration.
- **`tinexus-session`** (`io.tinexus.shell.Session`): Session environment lifecycle, XDG runtime provisioning, `udev` listeners, and sleep inhibition.

### 5.2 D-Bus Interface

```xml
<interface name="io.tinexus.shell.Supervisor">
  <!-- System power actions -->
  <method name="RequestShutdown">
    <arg name="delay_seconds" type="u" direction="in"/> <!-- confirmation delay -->
  </method>
  <method name="RequestRestart"/>
  <method name="RequestSuspend"/>
  <method name="RequestHibernate"/>
  <method name="RequestLogout"/>
  <method name="CancelPowerAction"/>
  
  <!-- Lock screen -->
  <method name="LockScreen"/>
  <method name="UnlockScreen">
    <arg name="auth_token" type="s" direction="in"/>
    <arg name="success" type="b" direction="out"/>
  </method>
  
  <!-- Daemon management -->
  <method name="GetDaemonStatus">
    <arg name="daemon_name" type="s" direction="in"/>
    <arg name="status" type="s" direction="out"/> <!-- running/stopped/failed -->
  </method>
  
  <!-- Signals -->
  <signal name="SessionLocked"/>
  <signal name="SessionUnlocked"/>
  <signal name="ShutdownImminent">
    <arg name="seconds_remaining" type="u"/>
  </signal>
  <signal name="DaemonStatusChanged">
    <arg name="daemon_name" type="s"/>
    <arg name="new_status" type="s"/>
  </signal>
</interface>
```

### 5.3 Daemon Supervision Engine

```
DaemonSupervisor
├── m_daemons: Map<name, DaemonState>
│   └── DaemonState { pid, status, restartCount, lastRestartTime }
├── Start(name, cmd, deps) → fork + exec with dependency wait
├── Stop(name) → SIGTERM + 5s timeout + SIGKILL
├── OnChildDied(pid, status) → determine if restart needed
│   └── RestartPolicy:
│       └── max 3 restarts in 60 seconds
│       └── Exponential backoff: 0s, 2s, 8s
│       └── After 3 failures: mark FAILED, send notification
└── Watchdog: daemons send heartbeat D-Bus signal every 30s
    └── If no heartbeat in 60s: treat as crashed
```

### 5.4 Shutdown Flow

```
1. RequestShutdown(5) called
2. ShutdownImminent signal emitted every second (5, 4, 3, 2, 1)
3. CancelPowerAction() can abort during countdown
4. After countdown: save session state
5. Stop all daemons (reverse start order):
   - `tinexus-launcher` -> stop
   - `tinexus-shell` & `tinexus-dock` -> stop
   - `tinexus-wallpaper` -> stop
   - `tinexus-notifications` -> stop (flush pending)
   - `tinexus-clipd` -> stop (flush history)
   - `tinexus-searchd` -> stop
   - `tinexus-settings` -> stop (flush pending writes)
   - `tinexus-comp` -> stop
6. Call `org.freedesktop.login1.Manager.PowerOff()` via D-Bus
7. systemd handles actual shutdown
```

---

## 6. Notification Component

### 6.1 Responsibility

`tinexus-notifications` implements `org.freedesktop.Notifications` D-Bus interface (`src/notifications/`). Applications send notifications to this service. It manages the display queue, applies suppression rules, and renders notifications across `tinexus-shell`.

### 6.2 Notification Data Model

```cpp
struct Notification {
    uint32_t id;                    // Unique ID (returned to sender)
    std::string app_name;           // Sending application name
    std::string app_icon;           // Icon name or path
    std::string summary;            // Title (required)
    std::string body;               // Body text (optional)
    std::vector<Action> actions;    // Button actions
    Urgency urgency;                // Low / Normal / Critical
    int32_t timeout_ms;            // -1 = use default, 0 = no timeout
    std::chrono::time_point<> received_at;
};

enum class Urgency { Low = 0, Normal = 1, Critical = 2 };

struct Action {
    std::string key;        // Action identifier (sent back to app)
    std::string label;      // Display text
};
```

### 6.3 Notification Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Received : org.freedesktop.Notifications.Notify()
    Received --> Suppressed : DND active + not Critical
    Received --> Queued : DND off or Critical
    Suppressed --> [*] : Added to history only
    Queued --> Displaying : Previous notification dismissed or no current
    Queued --> Queued : Waiting for display slot
    Displaying --> TimedOut : Timeout expired (non-critical)
    Displaying --> Dismissed : User closed
    Displaying --> ActionActivated : User clicked action
    TimedOut --> [*] : Stored in history
    Dismissed --> [*] : Stored in history
    ActionActivated --> [*] : ActionInvoked signal sent to app
```

### 6.4 Suppression Rules Engine

```toml
# notifications.toml
[dnd]
enabled = false
schedule_enabled = true
schedule_start = "22:00"  # 10 PM
schedule_end = "08:00"    # 8 AM

[[per_app_rules]]
app_name = "Messages"
allowed_in_dnd = true     # Critical + Messages always shown

[[per_app_rules]]
app_name = "Media Player"
max_urgency = "low"       # Downgrade background media notifications to Low
```

---

## 7. Settings Component

### 7.1 Responsibility

`tinexus-settings` is the **single source of truth** for all Tinexus Shell configuration. It provides:
- Atomic read/write of TOML config files
- Config schema validation
- Change event broadcasting via D-Bus
- Default config generation for first-run

### 7.2 Settings Schema System

Every config key has a schema entry:

```cpp
struct SettingSchema {
    std::string key;              // Dot-separated key path (e.g., "theme.accent_color")
    std::string type;             // "string" | "int" | "float" | "bool" | "color"
    std::variant<...> default_value;
    std::optional<Validator> validator;  // Range check, regex, enum values
    std::string description;      // Human-readable description
    std::string since_version;    // When this setting was introduced
};
```

### 7.3 Atomic Write Algorithm

```cpp
void ConfigStore::writeAtomic(const std::string& path, const std::string& content) {
    std::string tmp_path = path + ".tmp." + std::to_string(getpid());
    
    // Write to temp file
    writeFile(tmp_path, content);
    
    // fsync to ensure kernel flushes to disk
    fsync(tmp_path);
    
    // Atomic rename (POSIX guarantee: rename is atomic within same filesystem)
    rename(tmp_path, path);
    
    // Notify watchers
    emitChangeSignal(path);
}
```

### 7.4 First-Run Behavior

On first launch (no config directory exists):
1. Create `~/.config/tinexus/`
2. Copy system defaults from `/etc/tinexus/settings.toml` (or `/etc/tinexus/defaults/`) to user config
3. If system defaults don't exist, use compiled-in defaults
4. Broadcast `io.tinexus.shell.Settings` readiness signal

---

## 8. Shared UI & Animation System (`src/common/qml/`)

### 8.1 Responsibility

Rather than duplicating per-app QML widget helpers, Tinexus centralizes visual tokens and `JellyFluid` frosted-surface shaders inside `src/common/qml/` (shared across `tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, and first-party desktop apps).

### 8.2 Shared QML Components & Motion Rules

```
src/common/qml/
├── Theme.qml               # Tinexus Daylight/Dusk palettes, 6 accent swatches, motion & radius
├── JellyFluid.qml          # Specular glass surface presets (>= 22px compositor blur)
├── RoundedWindowFrame.qml  # Unified framed window shell
├── TinexusSlider.qml       # Styled control slider
└── WindowControls.qml      # Unified geometric close/min/max controls
```

Animations respect `Theme.reducedMotion` (`durationInstant: 0` when reduced motion is enabled, `150ms`–`350ms` otherwise).

---

## 9. Theme Component

### 9.1 Responsibility

The Theme Component provides the `Theme` singleton to all QML files. It loads the active theme file and exposes all tokens as QML-accessible properties.

### 9.2 Theme Singleton Design

```qml
// Theme.qml (QML singleton, auto-imported)
pragma Singleton
import QtQuick 2.0

QtObject {
    id: root
    
    // Color tokens
    readonly property var color: ({
        background: {
            desktop: "#0A0A0E",
            surface: "#13131A",
            surface_alt: "#1A1A24",
            overlay: "#0A0A0E99",
            input: "#1E1E2A"
        },
        text: {
            primary: "#F0F0F8",
            secondary: "#9090A8",
            disabled: "#505060"
        },
        accent: {
            primary: accentColor,  // from user settings
            hover: Qt.lighter(accentColor, 1.15),
            pressed: Qt.darker(accentColor, 1.15)
        }
        // ...
    })
    
    // User-configurable accent
    property color accentColor: "#6B8CEF"
    
    // Typography
    readonly property var typography: ({
        fontFamily: "Inter",
        monoFontFamily: "monospace",
        titleMd: { size: 17, weight: Font.SemiBold, lineHeight: 24 },
        bodyMd: { size: 14, weight: Font.Normal, lineHeight: 20 }
        // ...
    })
    
    // Spacing
    readonly property var spacing: ({
        s1: 4, s2: 8, s3: 12, s4: 16, s5: 20, s6: 24
    })
    
    // Motion
    readonly property var motion: ({
        durationFast: 80,
        durationNormal: 150,
        durationMedium: 250,
        durationSlow: 400,
        durationXSlow: 600,
        reducedMotion: false,
        easingStandard: Easing.Bezier,
        easingDecelerate: Easing.Bezier
    })
    
    // Radius
    readonly property var radius: ({
        xs: 4, sm: 6, md: 8, lg: 12, xl: 16, xxl: 24, full: 999
    })
    
    // Called when theme file changes
    function reload(themeData) {
        // Update all properties from new theme data
    }
}
```

### 9.3 Theme Change Propagation

```
Settings changed: theme.accent_color
    ↓
tinexus-settings emits D-Bus signal: SettingChanged("theme.accent_color", "#FF6B35")
    ↓
ThemeManager C++ class receives signal
    ↓
ThemeManager updates Theme QML singleton property
    ↓
QML bindings auto-update (Qt property system)
    ↓
All visible components re-render with new color
Total propagation time: < 16ms (one frame)
```

---

## 10. App Indexer Library (`src/indexer/`)

### 10.1 Responsibility

`src/indexer/` compiles to `tinexus_indexer`, an `Apache-2.0` shared parser library consumed directly by `tinexus-searchd` and shell resolvers (`DesktopEntryResolver.hpp`). It:
- Parses `.desktop` files from standard XDG directories and Flatpak export paths (readiness for future App Store)
- Builds an in-memory application snapshot (`ram_snapshot.cpp`)
- Tracks launches and desktop filtering rules safely without shelling out

### 10.2 XDG Application Directories

1. `~/.local/share/applications/` (user-installed apps)
2. `/usr/local/share/applications/` (locally installed apps)
3. `/usr/share/applications/` (system apps)
4. `~/.local/share/flatpak/exports/share/applications/` & `/var/lib/flatpak/exports/share/applications/` (Flatpak export readiness)

### 10.3 `.desktop` File Parsing

```
Keys parsed:
  Name            -> display name
  GenericName     -> category/generic name
  Comment         -> description
  Exec            -> execution command (sanitized before fork/exec)
  Icon            -> icon name or path
  Categories      -> semicolon-separated categories
  Keywords        -> additional search terms
  NoDisplay       -> exclude if true
  Hidden          -> exclude if true
  OnlyShowIn      -> show if matches Tinexus
  NotShowIn       -> exclude if matches Tinexus
```

### 10.4 Search D-Bus Interface (`io.tinexus.shell.Search`)

```xml
<interface name="io.tinexus.shell.Search">
  <method name="Search">
    <arg name="query" type="s" direction="in"/>
    <arg name="max_results" type="u" direction="in"/>
    <arg name="results" type="aa{sv}" direction="out"/>
  </method>
  <method name="RecordLaunch">
    <arg name="app_id" type="s" direction="in"/>
  </method>
  <signal name="IndexUpdated">
    <arg name="change_type" type="s"/>
    <arg name="app_id" type="s"/>
  </signal>
</interface>
```

---

## 11. Shortcut Manager Component

### 11.1 Responsibility

`ShortcutEngine` (`src/comp/input/shortcut_engine.cpp`) inside `tinexus-comp` intercepts global keybindings consistently across Wayland clients.

### 11.2 Global Shortcut Registration

Components subscribe via `tinexus-global-shortcut-v1` and D-Bus `io.tinexus.shell.Compositor`:

```xml
<interface name="io.tinexus.shell.Compositor">
  <method name="RegisterShortcut">
    <arg name="shortcut_id" type="s" direction="in"/>    <!-- e.g. "launcher_toggle" (Alt+Space) -->
    <arg name="description" type="s" direction="in"/>
    <arg name="owner_service" type="s" direction="in"/>
  </method>
  <signal name="ShortcutActivated">
    <arg name="shortcut_id" type="s"/>
    <arg name="timestamp" type="t"/>
  </signal>
</interface>
```

### 11.3 Shortcut Processing Flow

```
libinput keyboard event
    ↓
Compositor input handler receives raw key + modifiers
    ↓
ShortcutManager::processKey(key, modifiers, time)
    ↓
Check against registered shortcuts (hash map lookup, O(1))
    ↓
If match: emit D-Bus signal ShortcutActivated to registered owner
If no match: forward to focused surface via wlr_seat_keyboard_notify_key()
```

### 11.4 Shortcut Conflict Resolution

- First-registered shortcut wins
- System shortcuts (`Alt+Space`, `Super` tap, `Super+Tab`, `Alt+Tab`, `Super+L`) are built in via `ShortcutEngine` and customizable in `~/.config/tinexus/shortcuts.toml`
- User configuration can rebind system shortcuts only to other keys, not to no-key (cannot disable)

---

## 12. Window Controller Component

### 12.1 Responsibility

The Window Controller is the component within `tinexus-comp` that manages the state of all application windows. It:
- Tracks all xdg-toplevel surfaces
- Manages window positions and sizes
- Implements window snap zones
- Manages workspace assignment
- Handles window focus transitions

### 12.2 Window State

```cpp
struct Window {
    wlr_xdg_toplevel* xdg_surface;
    
    struct {
        int x, y;           // Position in output coordinates
        int width, height;  // Size in logical pixels
    } geometry;
    
    WindowState state;          // Normal, Maximized, Fullscreen, Minimized
    uint32_t workspace_id;      // Which workspace
    bool focused;
    
    std::string app_id;         // From xdg-toplevel (e.g., "tinexus-terminal")
    std::string title;          // Window title
};

enum class WindowState {
    Normal,
    Maximized,
    Fullscreen,
    Minimized,
    Snapped_Left,
    Snapped_Right,
    Snapped_TopLeft,    // Future: quadrant snapping
    Snapped_TopRight,
    Snapped_BottomLeft,
    Snapped_BottomRight
};
```

### 12.3 Snap Zone Detection

When a window is dragged to a screen edge:

```
Edge detection zones (16px from edge):
├── Left edge → Snap Left (50% width)
├── Right edge → Snap Right (50% width)
├── Top edge → Maximize
├── Top-left corner → Snap Top-Left (25% width, 50% height)
└── Top-right corner → Snap Top-Right

Visual feedback: Ghost overlay shows target position while dragging
```

---

## 13. Clipboard Component (`tinexus-clipd`)

### 13.1 Responsibility

`tinexus-clipd` monitors Wayland clipboard state via `wlr-data-control-unstable-v1` and maintains an isolated in-session history (triggered in UI via `Super+V`).

### 13.2 Sensitive Data & Password Manager Filtering

`tinexus-clipd` excludes selections marked with password-manager MIME hints (`x-kde-passwordManagerHint`) and common credential/private-key formats before inserting into history:

```cpp
// Sensitive patterns excluded from history storage
static const std::vector<std::regex> SENSITIVE_PATTERNS = {
    std::regex(R"((?i)password\s*[:=]\s*\S+)"),
    std::regex(R"([A-Za-z0-9+/]{40,}={0,2})"),
    std::regex(R"((?i)bearer\s+[A-Za-z0-9._-]+)"),
    std::regex(R"(-----BEGIN\s+(?:RSA\s+)?PRIVATE\s+KEY-----)"),
};
```

### 13.3 D-Bus Interface

```xml
<interface name="io.tinexus.shell.Clipboard">
  <method name="GetHistory">
    <arg name="max_entries" type="u" direction="in"/>
    <arg name="entries" type="aa{sv}" direction="out"/>
    <!-- each entry: { id, text_preview (first 200 chars), timestamp } -->
  </method>
  
  <method name="GetEntry">
    <arg name="entry_id" type="s" direction="in"/>
    <arg name="text" type="s" direction="out"/>
  </method>
  
  <method name="ClearHistory"/>
  
  <method name="DeleteEntry">
    <arg name="entry_id" type="s" direction="in"/>
  </method>
  
  <signal name="HistoryChanged"/>
</interface>
```

---

## 14. Plugin System Component

### 14.1 Responsibility

`tinexus-plugin-host` (v2.0) manages the lifecycle of plugin processes. It:
- Loads plugin manifests
- Validates plugin permissions
- Spawns isolated plugin processes
- Proxies search queries to plugin processes
- Monitors plugin health

### 14.2 Plugin Isolation Architecture

```
tinexus-plugin-host process
│
├── PluginRegistry: loaded plugin manifests
├── PluginSandbox: per-plugin process management
│
└── Per plugin:
    ├── Plugin Process (separate binary, separate UID preferred)
    │   ├── Seccomp filter: no fork(), no exec(), no network (unless permitted)
    │   ├── Filesystem: only plugin's data directory + declared paths
    │   └── IPC: Unix domain socket to plugin-host
    │
    └── PluginProxy (in plugin-host):
        ├── Forwards search queries (JSON) to plugin process
        ├── Receives results with 200ms timeout
        └── If timeout: return empty results (never block launcher)
```

### 14.3 Plugin API (v2.0 Draft)

Plugins receive and send JSON messages over a Unix domain socket:

**Incoming: Search request**
```json
{
  "type": "search",
  "query": "github",
  "max_results": 5,
  "request_id": "abc123"
}
```

**Outgoing: Search response**
```json
{
  "type": "search_response",
  "request_id": "abc123",
  "results": [
    {
      "id": "plugin:io.example.MyPlugin:repo-open",
      "title": "Open Repository",
      "subtitle": "Launch local git repository",
      "icon_name": "folder-code",
      "score": 0.9
    }
  ]
}
```

**Incoming: Activate**
```json
{
  "type": "activate",
  "result_id": "plugin:io.example.MyPlugin:repo-open"
}
```

---

## 15. Future AI & App Store Capabilities

### 15.1 Planned Tinexus App Store (`tinexus-store`) -- Future Scope

Graphical third-party software installation (`src/store/`) is deferred cleanly to post-v1.0 releases and will integrate **Flatpak / `libflatpak`** (`LGPL-2.1-or-later`) with `JellyFluid` Qt 6 / QML interfaces. System updates currently ship as native `.deb` streams (`AptUpdateDialog.qml`).

### 15.2 Future Local-Only AI Search Provider (Optional Plugin Slot)

Any future optional AI search provider runs strictly as an isolated local child plugin (`<= 2 GB` GGUF model, lazy-loaded, zero outbound cloud calls) triggered only on explicit prefix queries (`?`).

- Queries execute asynchronously via `tinexus-searchd` without adding dependencies to `tinexus-comp` or `tinexus-launcher`.

---

## 16. Terminal Component (`tinexus-terminal`)

### 16.1 Responsibility
`tinexus-terminal` is a Qt 6 / QML + `libvterm` Wayland terminal emulator.
- Fast PTY spawning (`pty_process.cpp`) executing the user login shell (`/bin/bash` or configured shell).
- Full ANSI/VT100 state machine backed by `libvterm` (`TerminalEmulator.cpp`).
- Hardware-accelerated Qt Quick surface (`TerminalCanvas.cpp` + `TerminalBridge.cpp`).

---

## 17. File Manager Component (`tinexus-files`)

### 17.1 Responsibility
`tinexus-files` is a Qt 6 / QML file manager (`src/files/`) with:
- Indexed/tabbed directory navigation, tags (`TagManager.cpp`), trash management (`TrashManager.cpp`), and async copy/conflict dialogs.
- Unified `Theme.qml` & `JellyFluid` design tokens.

---

## 18. Desktop Shell, Dock & Security UI (`tinexus-shell`, `tinexus-dock`, `tinexus-guard`)

- **`tinexus-shell` (`src/shell/`):** Anchored TopBar (`TopBar.qml`), `AuraStatusCapsule`, quick control flyouts, `AppGridOverview` (`Super` tap & `Super+Tab`), `AltTabHudWindow` (`Alt+Tab`), notification toasts, and `AptUpdateDialog`.
- **`tinexus-dock` (`src/dock/`):** Layer-shell bottom dock using `wlr-foreign-toplevel-management-unstable-v1`, hover magnification, drag-and-drop pinning, and directory `Stacks`.
- **`tinexus-guard` (`src/guard/`):** Static C++20 cryptographic validator (`Ed25519` + `SHA-256` over `OpenSSL::Crypto`) and `txapp-signer` CLI.

---

*Document End: `06_COMPONENT_DESIGN.md`*  
*Next: `07_SECURITY.md`*
