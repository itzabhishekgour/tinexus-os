# ADR 0008: Pivot from Custom `libtxui` to Qt 6 / QML + `LayerShellQt`

> **Status:** `ACCEPTED & IMPLEMENTED`  
> **Supersedes:** `22_LIBTXUI_SPECIFICATION.md`, `23_ADR_UI_FOUNDATION_FREEZE.md`, legacy `txui` ADRs (`0001`–`0005`), and resolves `docs/audit/TXUI_AUDIT_2026-09.md`

---

## Context

The September 2026 architectural audit (`TXUI_AUDIT_2026-09.md`) demonstrated that maintaining a bespoke C++20 Pixman software UI toolkit (`libtxui`) required duplicating fundamental UI primitives (text shaping/metrics, text inputs, sliders, accessibility trees, SVG icon caches, layout solvers) across every first-party desktop application (`settings-ui`, `files`, `terminal`, `shell`, `dock`, `about`). Applications were bypassing widgets and hand-painting multi-thousand-line imperative monoliths.

Meanwhile, `libtxui` still did not provide GPU hardware acceleration or smooth multi-layer compositor effects cleanly across high-DPI screens.

---

## Decision

1. **Retire `libtxui`:** Remove `src/txui/` and `include/txui/` completely and forbid reintroducing `txui::` symbols into release binaries (enforced by `tools/package_tinexus_debs.sh` pre-packaging sanity checks).
2. **Adopt Qt 6 / Qt Quick QML (Qt RHI) for All Interactive UI Binaries:** Migrate `tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-screencast-chooser`, and all 8 core desktop applications (`settings-ui`, `about`, `files`, `terminal`, `monitor`, `editor`, `photos`, `calc`) to Qt 6 / QML.
3. **Adopt `LayerShellQt` for Shell Overlays:** Bind anchored layer surfaces directly to `zwlr_layer_shell_v1` via `LayerShellQt::Interface`.
4. **Centralize Shared Design Tokens (`src/common/qml/`):** Maintain `Theme.qml` (`Tinexus Daylight` & `Tinexus Dusk`, 6 swatches), `JellyFluid.qml` (Dual-Kawase blur `>= 22px`), `RoundedWindowFrame.qml`, `TinexusSlider.qml`, and `WindowControls.qml`.
5. **Preserve Pure C++20 Core Daemons:** Keep `tinexus-comp`, `tinexus-serviced`, `tinexus-searchd`, `tinexus-session`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-guard`, `tinexus-screenshot`, and `tinexus-splash` strictly free of Qt dependencies (`ADR 0004`).

---

## Consequences

### Positive
- Eliminated custom UI toolkit maintenance tax across all shell overlays and desktop apps.
- Hardware-accelerated Qt RHI scene graph rendering paired with compositor `org-kde-kwin-blur` Dual-Kawase blur.
- Unified token-driven theming across every window without third-party UI wrapper duplication.

### License Compliance Note
- Linking Qt 6 (`LGPL-3.0-only` / `GPL-3.0-only`) and `LayerShellQt` (`LGPL-3.0-only` / `BSD-3-Clause`) is fully compatible with Tinexus UI components because root `LICENSE` grants `GPL-2.0-or-later` (`or-later` enables GPLv3 compatibility). See `docs/THIRD_PARTY_LICENSES.md`.
