// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// JellyFluid.qml — Tinexus Shell Specular Glass Material Component
// Theme-reactive Tinexus Daylight & Tinexus Dusk frosted surfaces (>=22px blur)
// Ref: docs/JELLYFLUID.md
// ============================================================================
import QtQuick
import QtQuick.Effects

Item {
    id: root

    // Note: Do NOT enable layer clipping on root, otherwise outer MultiEffect
    // shadows are clipped at the item bounding box.

    // ── Semantic Material Preset Types ───────────────────────────
    property string materialType: "popover" // "popover" | "toolbar" | "sidebar" | "launcher" | "capsule"

    // ── Public API ──────────────────────────────────────────────
    property Item sourceItem: null // Maintained for backward compatibility
    property bool darkMode: (typeof bridge !== "undefined" && bridge && bridge.darkMode !== undefined) ? bridge.darkMode : true
    property int accentIndex: (typeof bridge !== "undefined" && bridge && bridge.accentIndex !== undefined) ? bridge.accentIndex : 0

    // Opt-in JellyFluid v1 visual & motion flags (defaults keep legacy callers unchanged)
    property bool jellyStyleV1: false
    property bool usePanelOpacity: false
    property bool useModalOpacity: false
    property bool jellyEnabled: false
    property bool jellyOpen: true
    property bool jellyPressed: false
    property string openEdge: "bottom" // "bottom" | "top" | "left" | "right" | "center"
    property int elevation: (materialType === "toolbar" || materialType === "capsule" || materialType === "notch")
                            ? 1
                            : (materialType === "launcher" ? 3 : 2)
    property bool compositorBlurActive: (typeof bridge !== "undefined" && bridge && bridge.compositorBlurActive === true)
    property bool reducedMotion: Theme.motion.reducedMotion ||
                                 (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)
    property string traceLabel: ""

    readonly property var _pal: Theme.palette(root.darkMode)
    readonly property var _acc: Theme.accent(root.darkMode, root.accentIndex)
    readonly property bool _motionAllowed: root.jellyEnabled && !root.reducedMotion
    readonly property bool _useClearBlurFill: root.jellyStyleV1 && root.compositorBlurActive && !root.reduceTransparency
    readonly property int _shadowPad: root.jellyStyleV1
        ? (root.elevation >= 3 ? 120 : (root.elevation === 2 ? 72 : 24))
        : 24

    // Canonical Tinexus Glass Presets (Tinexus Dusk vs Tinexus Daylight)
    readonly property var _presetConfig: {
        const pal = root._pal
        const tintHex = pal.glassTintHex
        const fallbackHex = pal.bgCard
        const baseOp = root.darkMode ? 0.82 : 0.84
        const v1Op = root._useClearBlurFill
            ? (root.useModalOpacity
                ? (root.darkMode ? Theme.jelly.modalBlurOpacityDark : Theme.jelly.modalBlurOpacityLight)
                : (root.usePanelOpacity
                    ? (root.darkMode ? Theme.jelly.panelBlurOpacityDark : Theme.jelly.panelBlurOpacityLight)
                    : (root.darkMode ? Theme.jelly.blurOpacityDark : Theme.jelly.blurOpacityLight)))
            : (root.darkMode ? Theme.jelly.solidOpacityDark : Theme.jelly.solidOpacityLight)
        switch (root.materialType) {
        case "toolbar":
            return { radius: 0,  opacity: root.jellyStyleV1 ? v1Op : baseOp, tint: tintHex, rimOp: 0.34, fallback: fallbackHex }
        case "capsule":
        case "notch":
            return { radius: 13, opacity: root.jellyStyleV1 ? v1Op : (root.darkMode ? 0.84 : 0.86), tint: tintHex, rimOp: 0.34, fallback: fallbackHex }
        case "sidebar":
            return { radius: 0,  opacity: root.jellyStyleV1 ? v1Op : baseOp, tint: pal.bgSidebar, rimOp: 0.30, fallback: pal.bgSidebar }
        case "launcher":
            return { radius: root.jellyStyleV1 ? Theme.jelly.radiusPopup : 18, opacity: root.jellyStyleV1 ? v1Op : baseOp, tint: tintHex, rimOp: 0.36, fallback: fallbackHex }
        case "popover":
        default:
            return { radius: root.jellyStyleV1 ? Theme.jelly.radiusPopup : 14, opacity: root.jellyStyleV1 ? v1Op : baseOp, tint: tintHex, rimOp: 0.34, fallback: fallbackHex }
        }
    }

    property real cornerRadius:       _presetConfig.radius
    property real fluidOpacity:       _presetConfig.opacity
    property color tintColor:         _presetConfig.tint
    property real rimOpacity:         _presetConfig.rimOp
    property real rimWidth:           root.jellyStyleV1 ? Theme.jelly.rimWidth : 1.0
    property bool rimEnabled:         true
    property real blurAmount:         28 // >= 22px Dual-Kawase blur for compositor
    property real topSpecularOpacity: root.darkMode ? 0.14 : 0.55
    property bool shadowEnabled:      (materialType === "popover" || root.jellyStyleV1)

    // Accessibility fallback (does NOT disable motion per spec)
    property bool reduceTransparency: false
    property color fallbackColor:     _presetConfig.fallback

    // ── Elevation Shadow Math (warm stone Theme.qml, no blue-grey) ──
    function mixColor(a, b, t) {
        return Qt.rgba(
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t,
            1.0
        )
    }

    readonly property color _stoneShadow: Qt.color(root._pal.shadowColor)
    readonly property color _accentShadowColor: root.mixColor(root._stoneShadow, Qt.color(root._acc.primary), Theme.jelly.shadowAccentMix)
    readonly property real _alphaScale: root.darkMode ? 1.0 : Theme.jelly.lightShadowAlphaScale

    readonly property var _elevSpec: {
        const s = root._alphaScale
        if (root.elevation <= 1) {
            return {
                l1y: 1, l1b: 2,  l1a: 0.30 * s,
                l2y: 4, l2b: 12, l2a: 0.20 * s,
                l3y: 0, l3b: 0,  l3a: 0.0,
                l3Accent: false
            }
        }
        if (root.elevation >= 3) {
            return {
                l1y: 2,  l1b: 4,  l1a: 0.36 * s,
                l2y: 16, l2b: 32, l2a: 0.30 * s,
                l3y: 48, l3b: 96, l3a: 0.60 * s,
                l3Accent: true
            }
        }
        return {
            l1y: 1,  l1b: 2,  l1a: 0.34 * s,
            l2y: 8,  l2b: 18, l2a: 0.24 * s,
            l3y: 24, l3b: 48, l3a: 0.42 * s,
            l3Accent: true
        }
    }

    // ── Motion State (edge-clamped <= 6px inward per edge) ──────
    readonly property real _openMinScaleX: {
        const w = Math.max(1.0, root.width)
        const edgeAnchored = (root.openEdge === "left" || root.openEdge === "right")
        return Math.max(0.94, 1.0 - (edgeAnchored ? Theme.jelly.maxEdgeDeformPx : Theme.jelly.maxEdgeDeformPx * 2.0) / w)
    }
    readonly property real _openMinScaleY: {
        const h = Math.max(1.0, root.height)
        const edgeAnchored = (root.openEdge === "top" || root.openEdge === "bottom")
        return Math.max(0.90, 1.0 - (edgeAnchored ? Theme.jelly.maxEdgeDeformPx : Theme.jelly.maxEdgeDeformPx * 2.0) / h)
    }
    readonly property real _openOvershootX: Math.min(0.022, 4.0 / Math.max(1.0, root.width))
    readonly property real _openOvershootY: Math.min(0.028, 5.0 / Math.max(1.0, root.height))
    readonly property real _openStartOffsetY: root.openEdge === "bottom"
                                              ? Theme.jelly.openOffsetPx
                                              : (root.openEdge === "top" ? -Theme.jelly.openOffsetPx : 0.0)
    readonly property real _originX: root.openEdge === "left" ? 0.0
                                     : (root.openEdge === "right" ? materialLayer.width : materialLayer.width * 0.5)
    readonly property real _originY: root.openEdge === "top" ? 0.0
                                     : (root.openEdge === "bottom" ? materialLayer.height : materialLayer.height * 0.5)

    property real _jellyScaleX: 1.0
    property real _jellyScaleY: 1.0
    property real _jellyOffsetY: 0.0
    property bool applyInternalOffset: false
    readonly property real openOffsetY: root._motionAllowed ? root._jellyOffsetY : 0.0
    readonly property real jellyScaleX: root._motionAllowed ? root._jellyScaleX : 1.0
    readonly property real jellyScaleY: root._motionAllowed ? root._jellyScaleY : 1.0
    property bool _traceActive: false
    property real _traceElapsedMs: 0.0
    readonly property bool _traceEnabled: typeof bridge !== "undefined" && bridge &&
                                          typeof bridge.jellyFrameTraceEnabled === "function" &&
                                          bridge.jellyFrameTraceEnabled()

    function triggerOpen() {
        closeAnim.stop()
        if (!root._motionAllowed) {
            openAnim.stop()
            root._jellyScaleX = 1.0
            root._jellyScaleY = 1.0
            root._jellyOffsetY = 0.0
            root._traceActive = false
            return
        }
        root._jellyScaleX = root._openMinScaleX
        root._jellyScaleY = root._openMinScaleY
        root._jellyOffsetY = root._openStartOffsetY
        if (root._traceEnabled) {
            root._traceElapsedMs = 0.0
            root._traceActive = true
        }
        openAnim.restart()
    }

    function triggerClose() {
        openAnim.stop()
        root._traceActive = false
        if (!root._motionAllowed) {
            closeAnim.stop()
            root._jellyScaleX = 1.0
            root._jellyScaleY = 1.0
            root._jellyOffsetY = 0.0
            return
        }
        closeAnim.restart()
    }

    onJellyOpenChanged: {
        if (!root.jellyEnabled) return
        if (root.jellyOpen) {
            triggerOpen()
        } else {
            triggerClose()
        }
    }

    onJellyEnabledChanged: {
        if (!root.jellyEnabled) {
            openAnim.stop()
            closeAnim.stop()
            root._traceActive = false
            root._jellyScaleX = 1.0
            root._jellyScaleY = 1.0
            root._jellyOffsetY = 0.0
        }
    }

    onReducedMotionChanged: {
        if (root.reducedMotion) {
            openAnim.stop()
            closeAnim.stop()
            root._traceActive = false
            root._jellyScaleX = 1.0
            root._jellyScaleY = 1.0
            root._jellyOffsetY = 0.0
        }
    }

    // Opt-in real-hardware frame timing logger (TINEXUS_JELLY_FRAME_TRACE=1)
    FrameAnimation {
        running: root._traceActive && root._traceEnabled
        onTriggered: {
            const dtMs = frameTime * 1000.0
            root._traceElapsedMs += dtMs
            console.log("[jelly-trace]", (root.traceLabel.length > 0 ? root.traceLabel : root.materialType),
                        "dt=" + dtMs.toFixed(2) + "ms",
                        "elapsed=" + root._traceElapsedMs.toFixed(1) + "ms",
                        "scaleX=" + root._jellyScaleX.toFixed(4),
                        "scaleY=" + root._jellyScaleY.toFixed(4),
                        "offsetY=" + root._jellyOffsetY.toFixed(2))
        }
    }

    // Open: ~420ms, single small overshoot from opening edge
    ParallelAnimation {
        id: openAnim
        SequentialAnimation {
            NumberAnimation { target: root; property: "_jellyScaleX"; to: 1.0 + root._openOvershootX; duration: 190; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "_jellyScaleX"; to: 1.0; duration: 230; easing.type: Easing.OutCubic }
        }
        SequentialAnimation {
            NumberAnimation { target: root; property: "_jellyScaleY"; to: 1.0 + root._openOvershootY; duration: 190; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "_jellyScaleY"; to: 1.0; duration: 230; easing.type: Easing.OutCubic }
        }
        NumberAnimation { target: root; property: "_jellyOffsetY"; to: 0.0; duration: Theme.jelly.openDurationMs; easing.type: Easing.OutCubic }
        onFinished: root._traceActive = false
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation { target: root; property: "_jellyScaleX"; to: root._openMinScaleX; duration: 130; easing.type: Easing.InCubic }
        NumberAnimation { target: root; property: "_jellyScaleY"; to: root._openMinScaleY; duration: 130; easing.type: Easing.InCubic }
        NumberAnimation { target: root; property: "_jellyOffsetY"; to: root._openStartOffsetY; duration: 130; easing.type: Easing.InCubic }
    }

    function syncCompositorBlur() {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.requestBlur === "function") {
            bridge.requestBlur(true, Math.max(22, root.blurAmount));
        }
    }

    // On creation & theme transitions, signal compositor-level backdrop blur
    Component.onCompleted: {
        syncCompositorBlur()
        if (root.jellyEnabled && root.jellyOpen && root._motionAllowed) {
            triggerOpen()
        }
    }
    onDarkModeChanged: syncCompositorBlur()

    // ── Material Layer ONLY (text/icons sit outside in caller, never distorted) ──
    Item {
        id: materialLayer
        objectName: "jellyMaterialLayer"
        anchors.fill: parent
        transform: [
            Scale {
                origin.x: root._originX
                origin.y: root._originY
                xScale: root._motionAllowed ? root._jellyScaleX : 1.0
                yScale: root._motionAllowed ? root._jellyScaleY : 1.0
            },
            Translate {
                y: (root.applyInternalOffset && root._motionAllowed) ? root._jellyOffsetY : 0.0
            }
        ]

        // ── 0. Hollow-Cutout Multi-Layer Warm-Stone Shadows (L1/L2/L3) ──
        // IMPORTANT: Qt 6 MultiEffect{source: shadowSource} draws the opaque source item
        // on top of the compositor blur on GPU RHI (gles2), turning translucent glass solid.
        // Instead, render native SDF RectangularShadow layers into a cached outer-only group
        // and punch out the exact rounded-rect interior with maskInverted: true so 0% opaque
        // shadow or slab ever blocks the compositor Dual-Kawase blur inside the card.
        Item {
            id: shadowCutoutMask
            x: -root._shadowPad
            y: -root._shadowPad
            width: root.width + root._shadowPad * 2
            height: root.height + root._shadowPad * 2
            visible: false
            layer.enabled: root.shadowEnabled && !root.reduceTransparency

            Rectangle {
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                color: "#FFFFFF"
            }
        }

        Item {
            id: shadowGroup
            x: -root._shadowPad
            y: -root._shadowPad
            width: root.width + root._shadowPad * 2
            height: root.height + root._shadowPad * 2
            visible: root.shadowEnabled && !root.reduceTransparency
            layer.enabled: root.shadowEnabled && !root.reduceTransparency
            layer.smooth: true
            layer.effect: MultiEffect {
                maskEnabled: true
                maskInverted: true
                maskSource: shadowCutoutMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 0.0
            }

            // Legacy 2-layer hollow shadow when jellyStyleV1 == false
            RectangularShadow {
                visible: !root.jellyStyleV1
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                offset: Qt.vector2d(0, 4)
                blur: 12
                color: root.darkMode
                       ? Qt.rgba(0.0, 0.0, 0.0, 0.34 * 0.45)
                       : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.16 * 0.32)
                cached: true
            }

            RectangularShadow {
                visible: !root.jellyStyleV1
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                offset: Qt.vector2d(0, 1)
                blur: 6
                color: root.darkMode
                       ? Qt.rgba(0.0, 0.0, 0.0, 0.44 * 0.56)
                       : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.22 * 0.38)
                cached: true
            }

            // JellyFluid v1 Elevation Shadow Layer 1 (contact)
            RectangularShadow {
                visible: root.jellyStyleV1
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                offset: Qt.vector2d(0, root._elevSpec.l1y)
                blur: Math.max(1, root._elevSpec.l1b)
                color: Qt.rgba(root._stoneShadow.r, root._stoneShadow.g, root._stoneShadow.b, root._elevSpec.l1a)
                cached: true
            }

            // JellyFluid v1 Elevation Shadow Layer 2 (mid)
            RectangularShadow {
                visible: root.jellyStyleV1
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                offset: Qt.vector2d(0, root._elevSpec.l2y)
                blur: Math.max(1, root._elevSpec.l2b)
                color: Qt.rgba(root._stoneShadow.r, root._stoneShadow.g, root._stoneShadow.b, root._elevSpec.l2a)
                cached: true
            }

            // JellyFluid v1 Elevation Shadow Layer 3 (ambient + 35% accent tint for L2/L3)
            RectangularShadow {
                visible: root.jellyStyleV1 && root._elevSpec.l3a > 0.001
                x: root._shadowPad
                y: root._shadowPad
                width: root.width
                height: root.height
                radius: root.cornerRadius
                offset: Qt.vector2d(0, root._elevSpec.l3y)
                blur: Math.max(1, root._elevSpec.l3b)
                color: {
                    const c = root._elevSpec.l3Accent ? root._accentShadowColor : root._stoneShadow
                    return Qt.rgba(c.r, c.g, c.b, root._elevSpec.l3a)
                }
                cached: true
            }
        }

        // ── 1. Translucent Fluid Glass Body ──────────────────────
        Rectangle {
            id: fluidBody
            anchors.fill: parent
            radius: root.cornerRadius
            color: root.reduceTransparency
                   ? root.fallbackColor
                   : Qt.rgba(root.tintColor.r, root.tintColor.g, root.tintColor.b, root.fluidOpacity)
            border.color: (root.jellyStyleV1 || !root.rimEnabled) ? "transparent" : root._pal.borderHairline
            border.width: (root.jellyStyleV1 || !root.rimEnabled) ? 0 : root.rimWidth

            // Lower inner accent glow (~16% alpha, JellyFluid v1) — full-height rounded rect avoids seam
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Math.max(0, root.cornerRadius - 1)
                visible: root.jellyStyleV1 && !root.reduceTransparency
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0.0; color: "transparent" }
                    GradientStop { position: 0.50; color: "transparent" }
                    GradientStop {
                        position: 1.0
                        color: Qt.rgba(Qt.color(root._acc.primary).r,
                                       Qt.color(root._acc.primary).g,
                                       Qt.color(root._acc.primary).b,
                                       Theme.jelly.innerGlowAlpha)
                    }
                }
            }
        }

        // ── 2. Top Edge Crisp Specular Highlight ─────────────────
        Rectangle {
            id: topHighlight
            anchors.top: fluidBody.top
            anchors.topMargin: 1
            anchors.left: fluidBody.left
            anchors.right: fluidBody.right
            anchors.leftMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
            anchors.rightMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
            height: root.jellyStyleV1 ? 2 : 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.00; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.cornerRadius > 2 ? 0.04 : root.topSpecularOpacity) : Qt.rgba(1, 1, 1, root.cornerRadius > 2 ? 0.18 : 0.55) }
                GradientStop { position: 0.12; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.topSpecularOpacity) : Qt.rgba(1, 1, 1, 0.72) }
                GradientStop { position: 0.88; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.topSpecularOpacity) : Qt.rgba(1, 1, 1, 0.72) }
                GradientStop { position: 1.00; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.cornerRadius > 2 ? 0.04 : root.topSpecularOpacity) : Qt.rgba(1, 1, 1, root.cornerRadius > 2 ? 0.18 : 0.55) }
            }
            visible: !root.jellyStyleV1 && root.rimEnabled && !root.reduceTransparency
        }

        // Faint vertical side inner lights (JellyFluid v1) — straight lines removed;
        // top & corner specular curve is drawn inside gradientRim Canvas below.
        Rectangle {
            anchors.left: fluidBody.left
            anchors.leftMargin: 1
            anchors.top: fluidBody.top
            anchors.bottom: fluidBody.bottom
            anchors.topMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 2
            anchors.bottomMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 2
            width: 1
            visible: root.jellyStyleV1 && root.rimEnabled && !root.reduceTransparency
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: Qt.rgba(Qt.color(root._pal.jellyHighlight).r, Qt.color(root._pal.jellyHighlight).g, Qt.color(root._pal.jellyHighlight).b, root.darkMode ? 0.14 : 0.34) }
                GradientStop { position: 0.55; color: Qt.rgba(Qt.color(root._pal.jellyHighlight).r, Qt.color(root._pal.jellyHighlight).g, Qt.color(root._pal.jellyHighlight).b, root.darkMode ? 0.05 : 0.14) }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        Rectangle {
            anchors.right: fluidBody.right
            anchors.rightMargin: 1
            anchors.top: fluidBody.top
            anchors.bottom: fluidBody.bottom
            anchors.topMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 2
            anchors.bottomMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 2
            width: 1
            visible: root.jellyStyleV1 && root.rimEnabled && !root.reduceTransparency
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: Qt.rgba(Qt.color(root._pal.jellyHighlight).r, Qt.color(root._pal.jellyHighlight).g, Qt.color(root._pal.jellyHighlight).b, root.darkMode ? 0.14 : 0.34) }
                GradientStop { position: 0.55; color: Qt.rgba(Qt.color(root._pal.jellyHighlight).r, Qt.color(root._pal.jellyHighlight).g, Qt.color(root._pal.jellyHighlight).b, root.darkMode ? 0.05 : 0.14) }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        // ── 3. Bottom Edge 3D Inner Volume Shadow (1px) ──────────
        Rectangle {
            id: bottomShadow
            anchors.bottom: fluidBody.bottom
            anchors.bottomMargin: 1
            anchors.left: fluidBody.left
            anchors.right: fluidBody.right
            anchors.leftMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
            anchors.rightMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
            height: 1
            color: root.darkMode ? Qt.rgba(0.0, 0.0, 0.0, 0.34) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.08)
            visible: !root.jellyStyleV1 && !root.reduceTransparency
        }

        // ── 4. 1.2px Gradient Rim (bright top -> faint mid -> accent bottom) ──
        // Event-driven Canvas (repaints only on resize/radius/theme/accent change, never per frame)
        // avoids adding a QtQuick.Shapes ISO dependency and keeps the interior 100% transparent.
        Canvas {
            id: gradientRim
            anchors.fill: parent
            visible: root.jellyStyleV1 && root.rimEnabled && !root.reduceTransparency
            antialiasing: true
            renderTarget: Canvas.Image
            renderStrategy: Canvas.Cooperative

            property real rimR: root.cornerRadius
            property real rimW: root.rimWidth
            property bool rimDark: root.darkMode
            property int rimAccIdx: root.accentIndex
            property color rimTop: root._pal.jellyHighlight
            property color rimBot: root._acc.primary

            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onRimRChanged: requestPaint()
            onRimWChanged: requestPaint()
            onRimDarkChanged: requestPaint()
            onRimAccIdxChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = width
                const h = height
                if (w <= 2 || h <= 2) return
                const lw = Math.max(0.5, rimW)
                const inset = lw * 0.5
                const rw = Math.max(1.0, w - lw)
                const rh = Math.max(1.0, h - lw)
                const r = Math.max(0.0, Math.min(rimR, Math.min(rw, rh) * 0.5))

                const grad = ctx.createLinearGradient(0, 0, 0, h)
                const topCol = Qt.color(rimTop)
                const botCol = Qt.color(rimBot)
                // Dark mode: lift bottom accent rim slightly with highlight so the panel edge stays visible
                const botMix = rimDark
                    ? Qt.rgba(botCol.r * 0.72 + topCol.r * 0.28,
                              botCol.g * 0.72 + topCol.g * 0.28,
                              botCol.b * 0.72 + topCol.b * 0.28,
                              Theme.jelly.rimBottomDarkAlpha)
                    : Qt.rgba(botCol.r, botCol.g, botCol.b, Theme.jelly.rimAccentAlpha)
                grad.addColorStop(0.0, Qt.rgba(topCol.r, topCol.g, topCol.b, rimDark ? 0.58 : 0.88))
                grad.addColorStop(0.50, Qt.rgba(topCol.r, topCol.g, topCol.b, rimDark ? 0.18 : 0.30))
                grad.addColorStop(1.0, botMix)

                ctx.beginPath()
                ctx.moveTo(inset + r, inset)
                ctx.lineTo(inset + rw - r, inset)
                ctx.arcTo(inset + rw, inset, inset + rw, inset + r, r)
                ctx.lineTo(inset + rw, inset + rh - r)
                ctx.arcTo(inset + rw, inset + rh, inset + rw - r, inset + rh, r)
                ctx.lineTo(inset + r, inset + rh)
                ctx.arcTo(inset, inset + rh, inset, inset + rh - r, r)
                ctx.lineTo(inset, inset + r)
                ctx.arcTo(inset, inset, inset + r, inset, r)
                ctx.closePath()

                ctx.strokeStyle = grad
                ctx.lineWidth = lw
                ctx.stroke()

                // Radius-following soft white inner top highlight (follows cornerRadius, zero straight bar)
                if (r > 1) {
                    const hlInset = lw + 1.0
                    const hrw = Math.max(1.0, w - hlInset * 2.0)
                    const hrh = Math.max(1.0, h - hlInset * 2.0)
                    const hr = Math.max(0.0, Math.min(rimR - 1.0, Math.min(hrw, hrh) * 0.5))
                    const hGrad = ctx.createLinearGradient(0, hlInset, 0, hlInset + hr + 4.0)
                    hGrad.addColorStop(0.0, Qt.rgba(topCol.r, topCol.g, topCol.b, rimDark ? 0.24 : 0.68))
                    hGrad.addColorStop(1.0, Qt.rgba(topCol.r, topCol.g, topCol.b, 0.0))
                    ctx.beginPath()
                    ctx.moveTo(hlInset, hlInset + hr)
                    ctx.arcTo(hlInset, hlInset, hlInset + hr, hlInset, hr)
                    ctx.lineTo(hlInset + hrw - hr, hlInset)
                    ctx.arcTo(hlInset + hrw, hlInset, hlInset + hrw, hlInset + hr, hr)
                    ctx.strokeStyle = hGrad
                    ctx.lineWidth = 1.0
                    ctx.stroke()
                }
            }
        }
    }
}
