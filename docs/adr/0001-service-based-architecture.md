# ADR 0001: Microservice-Based Desktop Platform Architecture

## Status
ACCEPTED (Architecture Freeze v1.1)

## Context
Monolithic desktop stacks often accumulate tight process coupling between rendering, search, session management, and configuration.

## Decision
Tinexus Platform adopts a strict microservice architecture where core platform responsibilities are split into isolated binary daemons:
- `tinexus-serviced` (Platform Supervisor Authority)
- `tinexus-ipcd` (Optional Legacy IPC Broker alongside D-Bus `io.tinexus.shell.*`)
- `tinexus-searchd` (Search Engine + embedded `tinexus_indexer`)
- `tinexus-comp` (Wayland Compositor)
- `tinexus-shell` / `tinexus-dock` / `tinexus-launcher` (Qt 6 / QML Shell UI Surfaces)

## Consequences
- **Positive**: Isolated process crash boundaries (if `searchd` crashes, `serviced` restarts it in < 50ms without crashing the compositor or launcher).
- **Positive**: Strict memory caps (< 50MB RSS total core footprint).
- **Negative**: Requires versioned binary IPC messaging overhead across processes.
