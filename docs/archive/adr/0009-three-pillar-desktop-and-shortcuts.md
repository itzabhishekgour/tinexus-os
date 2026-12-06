# ADR 0009: Three-Pillar Desktop Shell & Standardized Shortcut Map

> **Status:** `ACCEPTED & IMPLEMENTED`  
> **Applies to:** `tinexus-comp`, `tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-searchd`

---

## Context

Early architectural drafts assumed an empty desktop with zero persistent top bar or dock and used `Ctrl+K` as the primary global launcher hotkey. In day-to-day testing:
1. `Ctrl+K` conflicted directly with web browsers (address bar search), IDEs/editors (command chords), and terminal readline kills (`kill-line`).
2. Users needed immediate ambient awareness (active window/workspace context, battery, Wi-Fi, audio, notifications, clock, clipboard history) and clickable task management alongside fast keyboard workflows.

---

## Decision

1. **Three-Pillar Desktop Architecture:**
   - **`tinexus-shell` (`src/shell/`):** Persistent anchored TopBar (`TopBar.qml`), dynamic `AuraStatusCapsule`, LogoMenu/Applications/Calendar/Wi-Fi/Volume/Brightness/Notification/Clipboard flyouts, fullscreen-friendly `AppGridOverview`, and `AltTabHudWindow`.
   - **`tinexus-dock` (`src/dock/`):** Floating anchored application dock tracking live windows over `wlr-foreign-toplevel-management-unstable-v1`, hover magnification, pinning, and interactive directory `Stacks`.
   - **`tinexus-launcher` (`src/launcher/`):** Persistent pre-warmed command palette querying `tinexus-searchd`.
2. **Conflict-Free Global Shortcut Map (`src/comp/input/shortcut_engine.cpp`):**
   - `Alt+Space`: Toggle `tinexus-launcher` command palette (replaces `Ctrl+K` cleanly without blocking client apps).
   - Single `Super` key tap: Toggle `AppGridOverview` application launcher grid.
   - `Super+Tab`: Toggle Task View / workspace & live window overview.
   - `Alt+Tab` / `Alt+Shift+Tab`: Cycle windows through `AltTabHudWindow`.
   - `Super+V`: Toggle clipboard history popover (`tinexus-clipd`).
   - `Super+L`: Lock Wayland session (`tinexus-lock`).
   - `Super+1..9` / `Super+Ctrl+Left|Right`: Switch virtual workspaces.

---

## Consequences

- Client applications keep `Ctrl+K` and `Ctrl+Space` unobstructed.
- Shell overlays remain decoupled in independent processes communicating with `tinexus-comp` and `tinexus-serviced` over Wayland protocols and `io.tinexus.shell.*` D-Bus APIs.
