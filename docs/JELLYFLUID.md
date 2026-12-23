# JellyFluid v1 — Material, Elevation & Motion Specification

**Status:** Draft (Phase 2/3 prototype on `feat/jellyfluid-motion`, not yet rolled out across all surfaces).

JellyFluid v1 is Tinexus OS's opt-in translucent glass material and tactile motion system. It lives **only** on chrome, floating surfaces, and controls — never on app content, file lists, text areas, terminal/editor views, Settings page bodies, or window close/minimize/maximize buttons.

## 1. Surface Scope & Stacking Rule

**Included (`YES`):**
- `TopBar`, `Rest in Tray` capsule, and `RestInTrayPopup`
- Flyouts: Logo menu, Applications, Volume, Brightness, Wi-Fi, Calendar, Clipboard, Notifications, Aura Hub, Aura Status Popover
- Notification toast
- Launcher search card, App Grid search pill & folder popover, Alt-Tab HUD
- Power confirmation dialog, APT update dialog, Lock Screen password card & account switcher card
- Shared controls: `TinexusSwitch`, `TinexusSlider`

**Excluded (`NO`):**
- App window content, file lists, text areas, terminal, editor, Settings page bodies
- Window close/minimize/maximize controls (`WindowControls.qml`)
- `AuraStatusCapsule` (flat translucent pill inside `TopBar`), App Grid trash drop zone, Lock action pill buttons
- Full-screen backdrops (`AppGridOverview`, `LockWindow` become plain blur scrims)
- Confirmation modals over already-blurred surfaces (Launcher and Lock confirm modals use plain cards over a dim)

**No stacking rule:** Never place a `JellyFluid` surface directly on top of another `JellyFluid` surface.

## 2. Colours & Tokens (`src/common/qml/Theme.qml`)

All colours derive from `Theme.qml` tokens (no hardcoded consumer colours):
- Surface tint: `Theme.palette(isDark).glassTint` (Dusk / Daylight warm stone)
- Text: `Theme.palette(isDark).textPrimary` / `textSecondary`
- Accent: `Theme.accent(isDark, accentIndex)` — all 6 swatches (`Cobalt`, `Rose`, `Ember`, `Olive`, `Indigo`, `Graphite`)
- Shadows: warm stone (`#1A1917`), **no blue-grey**. Light mode uses `~55%` of dark-mode alphas.
- Accent treatments:
  - Lower inner glow: `~8%` accent alpha
  - Lower gradient rim stop: `~30%` accent alpha
  - Elevation 2 & 3 deepest shadow layer: `~35%` mix toward accent primary
- Switches & sliders: track fill = `accent.primary` when active; knob = near-white top with light accent shade at bottom.
- Text contrast on glass: secondary text/`%` values use `glassTextSecondary` (`#DDDAD2` dark / `#2E2C28` light), badge/Restore chips use `textPrimary` with `accent.primary` border (`>= 4.5:1` across all 6 swatches).

## 3. Material & Geometry

- Corner radius: `28` for popups/cards, `15` for inner rows (`28 - 13`), equal top/bottom/side padding `13`, spacing steps strictly `8 / 13 / 21`. Flyouts sit `8px` below the TopBar.
- Highlights: soft white radius-following inner top highlight (no straight horizontal lines on switches or cards), faint side inner light.
- Rim: `1.2px` vertical gradient stroke (bright top → faint middle → accent bottom) rendered via an event-driven `Canvas` (repaints only on resize/radius/theme/accent change, never per frame) with transparent interior so translucent fills are never double-tinted and no extra `QtQuick.Shapes` ISO module is required.
- Fill opacity:
  - **Compositor blur active (`compositorBlurActive == true` and `!reduceTransparency`):** `0.30` dark / `0.36` light.
  - **No blur (Pixman / software / missing state file) or `reduceTransparency == true`:** `0.82` dark / `0.86` light (solid fallback).
  - Readability verified against both `tinexus-glass-dark.png` and `tinexus-glass-light.png` during Phase 3/4 hardware proof.

## 4. Elevation Shadows (`elevation: 1 | 2 | 3`)

Format: `y-offset / blur / alpha` (dark). Light mode multiplies alphas by `0.55`.

| Level | Surfaces | Layers |
|---|---|---|
| `1` | TopBar, Rest in Tray capsule | `1/2/0.30`, `4/12/0.20` |
| `2` | Flyouts, popups, toast | `1/2/0.34`, `8/18/0.24`, `24/48/0.42` (accent mix `35%`) |
| `3` | Dialogs, launcher, app grid, Alt-Tab, lock card | `2/4/0.36`, `16/32/0.30`, `48/96/0.60` (accent mix `35%`) |

Full-strength shadows are preserved without silent weakening. Because Qt 6 `MultiEffect { source: shadowSource }` also draws the opaque source inside the card on GPU RHI (`gles2`), `JellyFluid.qml` renders native SDF `RectangularShadow` layers into a cached outer-only group masked with `MultiEffect { maskEnabled: true; maskInverted: true }` so zero opaque fill or shadow pixels darken the translucent glass interior.

## 5. Motion

- **Popup open:** starts from `13px` offset toward opening edge and clamped scale (`~420ms`, single small overshoot, origin at opening edge).
  - **Edge clamp (`≤ 6px` inward per edge):**
    - Centred axis: `scale >= 1.0 - 12.0 / dimension`
    - Edge-anchored axis (top/bottom): `scale >= 1.0 - 6.0 / dimension`
- **Press:** ONLY the pressed control reacts; parent surface never moves.
  - Button: `0.92 × 0.86`, list row: `0.97 × 0.88`, `90ms` in, elastic release `~600ms`.
- **Switch (`TinexusSwitch`):** `52 × 32` track, `26px` knob (`32px` wide while pressed), `480ms` travel with overshoot, squash keyframes over `600ms`: `1.42×0.78 (30%)`, `0.86×1.14 (58%)`, `1.07×0.94 (78%)`, `1×1 (100%)`.
- **Slider (`TinexusSlider`):** `6px` track, `21px` knob, `1.4 × 0.86` while dragging.
- **Text/icon integrity:** Deform the material layer only. Text and icons never squash or stretch.
- **Accessibility:**
  - `reducedMotion` (`Theme.motion.reducedMotion || bridge.reducedMotion`): disables deformation/travel animations cleanly. *(Note: no user-facing reduced-motion toggle exists yet in `src/settings-ui/`.)*
  - `reduceTransparency`: switches fill opacity to solid fallback (`0.82/0.86`) and **does not disable motion**.

## 6. Compositor Blur Plumbing (No Shader Rewrite)

- `tinexus-comp` writes `$XDG_RUNTIME_DIR/tinexus/compositor_blur_active` atomically (`"1"` only after `BlurManager::init_gl()` succeeds, `"0"` otherwise; removed on shutdown).
- `DockBridge::compositorBlurActive` and `ShellBridge::compositorBlurActive` default to `false` and read this state file.
- `RestInTrayPopup` uses scope `"tinexus-tray-popup"` (intentionally **not** in `BlurManager::m_blurred_namespaces` so a missing custom region can never blur the full screen) and sends a tight `org_kde_kwin_blur` region via `WaylandBlurHelper`.
- **Compositor tint consumers (verified before lowering tint on JellyFluid surfaces):**
  - `topbar`, `tinexus-shell`, `tinexus-panel` (QML already tints `0.62–0.90`; Phase 3 removes compositor tint on `tinexus-shell` / `tinexus-tray-popup` custom regions only when QML owns tint)
  - `dock`, `tinexus-dock`, `dock-menu`, `dock-stacks` (QML already tints `0.80–0.86`)
  - `launcher`, `tinexus-launcher` (backdrop has its own tint; card QML tints `0.82–0.84`)
  - `notifications`, `tinexus-notifications` (QML tints `0.82–0.84`)
  - Non-layer-shell `org_kde_kwin_blur` toplevels: retain `BlurManager::m_config.tint` (`0x1A1917D1` / `0xF8F7F3D6`) so third-party windows remain readable.
- **Out of scope:** liquid wave refraction and droplet merging require compositor GLES2 shader extensions and per-frame SDF metadata; deferred past JellyFluid v1.

## 7. Real-Hardware Frame Timing Diagnostics

Set `TINEXUS_JELLY_FRAME_TRACE=1` before launching `tinexus-dock` or `tinexus-shell` to emit per-frame open animation timings (`[jelly-trace] ... dt=...ms elapsed=...ms scaleX=... scaleY=...`). Off by default with zero logging overhead.
