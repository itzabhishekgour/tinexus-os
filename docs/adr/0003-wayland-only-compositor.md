# ADR 0003: Wayland-Native Compositor (`wlroots-0.19`)

## Status
ACCEPTED & ACTIVE

## Context
Legacy X11 lacks per-window buffer and input isolation across client applications.

## Decision
`tinexus-comp` is built strictly as a Wayland-native compositor on top of `wlroots-0.19` with hardware auto-detection (`wlr_renderer_autocreate` selecting Vulkan/GLES2/Pixman) and `wlr_scene_output_commit`.
It exposes `/run/user/$UID/wayland-0` for native Wayland clients (`xdg-shell`, `wlr-layer-shell-v1`, `ext-session-lock-v1`), while supporting rootless `XWayland` solely for backward compatibility with legacy X11 user applications.

## Consequences
- Zero legacy X11 code in first-party Tinexus core daemons or shell clients.
- Hardware-accelerated compositing with clean `XWayland` compatibility bridge and damage tracking.
