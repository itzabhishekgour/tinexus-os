// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// Theme.qml — Tinexus Shell Design Tokens Singleton
// Tinexus Daylight (Light) & Tinexus Dusk (Dark) + 6-Swatch Accent Palette
// Ref: docs/05_UI_UX_GUIDELINES.md §4, §6.4, §6.5, docs/06_COMPONENT_DESIGN.md §8.4, §9
// ============================================================================
pragma Singleton
import QtQuick

QtObject {
    id: root

    // ── Motion & Accessibility ──────────────────────────────────
    property bool reducedMotion: false
    property real fontScale: 1.0

    function sp(px) {
        return Math.max(9, Math.round(px * root.fontScale))
    }

    readonly property var motion: ({
        reducedMotion: root.reducedMotion,
        durationInstant: 0,
        durationFast: root.reducedMotion ? 0 : 150,
        durationNormal: root.reducedMotion ? 0 : 250,
        durationSlow: root.reducedMotion ? 0 : 350
    })

    // ── Tinexus Daylight (Light Mode — Warm Stone & Alabaster) ─
    readonly property var daylight: ({
        bgCanvas:       "#F4F3EF",
        bgSidebar:      "#EAE8E2",
        bgCard:         "#FFFFFF",
        borderHairline: "#DEDCD5",
        borderSubtle:   Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.08),
        textPrimary:    "#1A1917",
        textSecondary:  "#5E5C56",
        glassTextSecondary: "#2E2C28",
        textDisabled:   "#9A978F",
        hoverFill:      Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.045),
        pressedFill:    Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.085),
        inputBg:        "#FFFFFF",
        inputBorder:    "#DEDCD5",
        glassTintHex:   "#F8F7F3",
        glassTint:      Qt.rgba(248 / 255.0, 247 / 255.0, 243 / 255.0, 0.84),
        glassBorder:    Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.11),
        glassRowBg:     Qt.rgba(1.0, 1.0, 1.0, 0.56),
        glassRowBorder: Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.12),
        ssdTitleBg:     "#EAE8E2",
        ssdTitleText:   "#1A1917",
        ssdDivider:     "#DEDCD5",
        success:        "#15803D",
        warning:        "#B45309",
        error:          "#DC2626",
        shadowColor:    "#1A1917",
        jellyHighlight: "#FFFFFF",
        jellyKnobTop:   "#FAF9F6"
    })

    // ── Tinexus Dusk (Dark Mode — Warm Umber-Charcoal, Zero Blue Cast) ──
    readonly property var dusk: ({
        bgCanvas:       "#191816",
        bgSidebar:      "#131210",
        bgCard:         "#242320",
        borderHairline: "#33312D",
        borderSubtle:   Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.08),
        textPrimary:    "#F4F2ED",
        textSecondary:  "#9E9B93",
        glassTextSecondary: "#ECEAE4",
        textDisabled:   "#5E5C56",
        hoverFill:      Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.055),
        pressedFill:    Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.095),
        inputBg:        "#191816",
        inputBorder:    "#33312D",
        glassTintHex:   "#1A1917",
        glassTint:      Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.82),
        glassBorder:    Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.11),
        glassRowBg:     Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.08),
        glassRowBorder: Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.12),
        ssdTitleBg:     "#22211E",
        ssdTitleText:   "#F4F2ED",
        ssdDivider:     "#33312D",
        success:        "#4ADE80",
        warning:        "#FBBF24",
        error:          "#F87171",
        shadowColor:    "#1A1917",
        jellyHighlight: "#F4F2ED",
        jellyKnobTop:   "#FAF9F6"
    })

    // ── 6-Swatch Tinexus Accent Palette (Default: Cobalt) ───────
    readonly property var swatches: [
        {
            name: "Cobalt",
            light: { primary: "#1860DC", hover: "#1656C5", pressed: "#134CAE", btn_text: "#FFFFFF", selected_tint: Qt.rgba(24/255, 96/255, 220/255, 0.10), focus_ring: "#1860DC" },
            dark:  { primary: "#4E88EB", hover: "#6A9AEE", pressed: "#417FEA", btn_text: "#191816", selected_tint: Qt.rgba(78/255, 136/255, 235/255, 0.16), focus_ring: "#4E88EB" }
        },
        {
            name: "Rose",
            light: { primary: "#C5265B", hover: "#B02151", pressed: "#9A1D47", btn_text: "#FFFFFF", selected_tint: Qt.rgba(197/255, 38/255, 91/255, 0.10), focus_ring: "#C5265B" },
            dark:  { primary: "#EA5385", hover: "#ED6E98", pressed: "#E74078", btn_text: "#191816", selected_tint: Qt.rgba(234/255, 83/255, 133/255, 0.16), focus_ring: "#EA5385" }
        },
        {
            name: "Ember",
            light: { primary: "#A94E11", hover: "#92430E", pressed: "#7B380C", btn_text: "#FFFFFF", selected_tint: Qt.rgba(169/255, 78/255, 17/255, 0.10), focus_ring: "#A94E11" },
            dark:  { primary: "#F0690F", hover: "#F27B2C", pressed: "#D85F0E", btn_text: "#191816", selected_tint: Qt.rgba(240/255, 105/255, 15/255, 0.16), focus_ring: "#F0690F" }
        },
        {
            name: "Olive",
            light: { primary: "#57701C", hover: "#475C17", pressed: "#374712", btn_text: "#FFFFFF", selected_tint: Qt.rgba(87/255, 112/255, 28/255, 0.10), focus_ring: "#57701C" },
            dark:  { primary: "#A4DB24", hover: "#AFE03E", pressed: "#91C11F", btn_text: "#191816", selected_tint: Qt.rgba(164/255, 219/255, 36/255, 0.16), focus_ring: "#A4DB24" }
        },
        {
            name: "Indigo",
            light: { primary: "#6350E2", hover: "#503ADF", pressed: "#3C24DB", btn_text: "#FFFFFF", selected_tint: Qt.rgba(99/255, 80/255, 226/255, 0.10), focus_ring: "#6350E2" },
            dark:  { primary: "#8A7AF0", hover: "#A295F3", pressed: "#8271EF", btn_text: "#191816", selected_tint: Qt.rgba(138/255, 122/255, 240/255, 0.16), focus_ring: "#8A7AF0" }
        },
        {
            name: "Graphite",
            light: { primary: "#1A1917", hover: "#34322E", pressed: "#4A4843", btn_text: "#FFFFFF", selected_tint: Qt.rgba(26/255, 25/255, 23/255, 0.08), focus_ring: "#1A1917" },
            dark:  { primary: "#F4F2ED", hover: "#FFFFFF", pressed: "#DAD7D0", btn_text: "#191816", selected_tint: Qt.rgba(244/255, 242/255, 237/255, 0.10), focus_ring: "#F4F2ED" }
        }
    ]

    function palette(isDark) {
        return isDark ? dusk : daylight
    }

    function accentIndexFromValue(idxOrHex) {
        if (typeof idxOrHex === "number") {
            return Math.max(0, Math.min(5, Math.round(idxOrHex)))
        }
        const s = String(idxOrHex || "").toLowerCase()
        for (let i = 0; i < swatches.length; ++i) {
            const sw = swatches[i]
            if (s === sw.name.toLowerCase() || s === sw.light.primary.toLowerCase() || s === sw.dark.primary.toLowerCase()) {
                return i
            }
        }
        if (s === "#00c3ff" || s === "#0a84ff" || s === "#38bdf8" || s === "#6b8cef") return 0
        if (s === "#ff2d55") return 1
        if (s === "#ff9500") return 2
        if (s === "#30d158") return 3
        if (s === "#5856d6" || s === "#6366f1") return 4
        if (s === "#8e8e93") return 5
        return 0
    }

    function accent(isDark, idxOrHex) {
        const idx = accentIndexFromValue(idxOrHex)
        const sw = swatches[idx]
        return isDark ? sw.dark : sw.light
    }

    // Legacy compatibility fallback (Tinexus Dusk)
    readonly property var color: ({
        accent: {
            primary: "#4E88EB",
            hover:   "#6A9AEE",
            pressed: "#417FEA"
        },
        background: {
            desktop:     "#131210",
            surface:     "#191816",
            surface_alt: "#22211E",
            card:        "#242320",
            overlay:     "#19181699"
        },
        text: {
            primary:   "#F4F2ED",
            secondary: "#9E9B93",
            muted:     "#5E5C56"
        },
        border: {
            default:   "#33312D",
            subtle:    "#F4F2ED14",
            focus:     "#4E88EB"
        }
    })

    // ── JellyFluid v1 Tokens (docs/JELLYFLUID.md) ───────────────
    readonly property var jelly: ({
        radiusPopup: 28,
        radiusRow: 15,
        pad: 13,
        spaceSm: 8,
        spaceMd: 13,
        spaceLg: 21,
        blurOpacityDark: 0.30,
        blurOpacityLight: 0.36,
        panelBlurOpacityDark: 0.55,
        panelBlurOpacityLight: 0.65,
        modalBlurOpacityDark: 0.72,
        modalBlurOpacityLight: 0.78,
        solidOpacityDark: 0.82,
        solidOpacityLight: 0.86,
        innerGlowAlpha: 0.08,
        rimAccentAlpha: 0.30,
        rimBottomDarkAlpha: 0.50,
        shadowAccentMix: 0.35,
        lightShadowAlphaScale: 0.55,
        rimWidth: 1.2,
        headerHeight: 28,
        headerInsetX: 4,
        headerIconGap: 8,
        headerTitlePx: 14,
        headerSubtitlePx: 11,
        sliderValuePx: 13,
        openOffsetPx: 13,
        openDurationMs: 420,
        pressInMs: 90,
        pressReleaseMs: 600,
        maxEdgeDeformPx: 6,
        switchW: 52,
        switchH: 32,
        switchKnob: 26,
        switchKnobPressed: 32,
        switchTravelMs: 480,
        switchSquashMs: 600,
        sliderTrackH: 6,
        sliderKnob: 21
    })

    // ── Radius Tokens ───────────────────────────────────────────
    readonly property var radius: ({
        xs:   4,
        sm:   6,
        md:   10,
        lg:   14,
        xl:   18,
        full: 999
    })

    // ── Material System (§6.4) ──────────────────────────────────
    readonly property var material: ({
        popover: {
            background:    "#1A1917D1",
            blur_radius:   24,
            border_color:  "#F4F2ED1C",
            border_width:  1,
            corner_radius: 14,
            fallback:      "#242320"
        },
        toolbar: {
            background:    "#1A1917D1",
            blur_radius:   24,
            border_color:  "#F4F2ED1C",
            border_width:  1,
            corner_radius: 0,
            fallback:      "#191816"
        },
        sidebar: {
            background:    "#131210D6",
            blur_radius:   24,
            border_color:  "#F4F2ED14",
            border_width:  1,
            corner_radius: 0,
            fallback:      "#131210"
        },
        menu: {
            background:    "#1A1917E0",
            blur_radius:   24,
            border_color:  "#F4F2ED1C",
            border_width:  1,
            corner_radius: 12,
            fallback:      "#242320"
        },
        launcher: {
            background:    "#1A1917D1",
            blur_radius:   28,
            border_color:  "#F4F2ED1C",
            border_width:  1,
            corner_radius: 18,
            fallback:      "#191816"
        }
    })
}
