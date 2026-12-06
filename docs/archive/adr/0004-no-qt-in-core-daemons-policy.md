# ADR 0004: Strict Pure C++20 Policy for Core Daemons

## Status
ACCEPTED & ACTIVE

## Context
GUI frameworks introduce unnecessary runtime dependencies and memory overhead inside low-level background daemons.

## Decision
Qt 6 / QML (`LayerShellQt`) is confined strictly to interactive UI binaries (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-screencast-chooser`, and first-party desktop apps). Core platform daemons (`comp`, `serviced`, `searchd`, `session`, `settings`, `notifications`, `clipd`, `wallpaper`, `guard`, `screenshot`, `splash`, `ipcd`) MUST remain pure C++20 using POSIX/Wayland/systemd (`sd-bus`) primitives with zero Qt headers.

## Consequences
- Minimal background memory footprint and zero QML runtime risk in compositor or supervisor paths.
- Clean separation verified automatically via packaging/CI target checks.
