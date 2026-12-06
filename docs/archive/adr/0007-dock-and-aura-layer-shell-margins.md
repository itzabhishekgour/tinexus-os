# ADR 0007: Dock and TopBar Layer-Shell Margins

## Status
`[SUPERSEDED IN IMPLEMENTATION by LayerShellQt (ADR-0008)]` -- Principle retained: explicit anchor margins via `LayerShellQt::Window` in `src/dock/` and `src/shell/`; legacy `src/txui/window/Window.cpp` removed.

## Context
Early `libtxui` layer-shell surfaces (`tinexus-dock`, `tinexus-shell`) forced hardcoded top/bottom margins across every resize event, cropping bottom dock corners and drop shadows.

## Decision & Continuity
Margin allocation MUST remain edge-aware:
1. TopBar (`tinexus-shell`): anchored top edge with exclusive zone & zero unwanted bottom inset.
2. Dock (`tinexus-dock`): anchored bottom edge with independent `LayerShellQt::Window` margins (`src/dock/DockWindow.cpp`).

## Consequences

### Positive
- The `tinexus-dock` now correctly floats above the bottom screen edge, fully revealing its rounded corners and drop shadows without any clipping.
- The `tinexus-shell` (Aura) retains its correct top-center positioning.
- Text and logos within the Aura widget are now perfectly aligned.

### Negative
- `Window::resize` now contains hardcoded widget titles (`"shell"`, `"dock"`) to determine margin behavior. This is a slight architectural coupling between the UI library (`txui`) and specific applications. 
- **Future Tech Debt**: In the future, this hardcoded title check should be refactored into a configurable property on the `Window` class (e.g., `Window::set_margins(top, right, bottom, left)`) so that `txui` remains completely agnostic of the applications consuming it.
