// ============================================================================
// LiquidGlass.qml — Tinexus Shell Specular Glass Material Component
// Theme-reactive Tinexus Daylight & Tinexus Dusk frosted surfaces (>=22px blur)
// Ref: docs/05_UI_UX_GUIDELINES.md §6.1 (Backdrop Blur), §6.4 (Materials)
// ============================================================================
import QtQuick
import QtQuick.Effects

Item {
    id: root

    // Note: Do NOT enable layer clipping on root, otherwise outer MultiEffect
    // shadows are clipped at the item bounding box.

    // ── Semantic Material Preset Types ───────────────────────────
    property string materialType: "popover" // "popover" | "toolbar" | "sidebar" | "launcher" | "notch"

    // ── Public API ──────────────────────────────────────────────
    property Item sourceItem: null // Maintained for backward compatibility
    property bool darkMode: (typeof bridge !== "undefined" && bridge.darkMode !== undefined) ? bridge.darkMode : true

    // Canonical Tinexus Glass Presets (Tinexus Dusk vs Tinexus Daylight)
    readonly property var _presetConfig: {
        const tintHex = root.darkMode ? "#1A1917" : "#F8F7F3"
        const fallbackHex = root.darkMode ? "#242320" : "#FFFFFF"
        const baseOp = root.darkMode ? 0.82 : 0.84
        switch (root.materialType) {
        case "toolbar":
            return { radius: 0,  opacity: baseOp, tint: tintHex, rimOp: 0.34, fallback: fallbackHex }
        case "notch":
            return { radius: 15, opacity: root.darkMode ? 0.84 : 0.86, tint: tintHex, rimOp: 0.36, fallback: fallbackHex }
        case "sidebar":
            return { radius: 0,  opacity: baseOp, tint: root.darkMode ? "#131210" : "#EAE8E2", rimOp: 0.30, fallback: root.darkMode ? "#131210" : "#EAE8E2" }
        case "launcher":
            return { radius: 18, opacity: baseOp, tint: tintHex, rimOp: 0.36, fallback: fallbackHex }
        case "popover":
        default:
            return { radius: 14, opacity: baseOp, tint: tintHex, rimOp: 0.34, fallback: fallbackHex }
        }
    }

    property real cornerRadius:       _presetConfig.radius
    property real fluidOpacity:       _presetConfig.opacity
    property color tintColor:         _presetConfig.tint
    property real rimOpacity:         _presetConfig.rimOp
    property real rimWidth:           1.0
    property real blurAmount:         28 // >= 22px Dual-Kawase blur for compositor
    property real topSpecularOpacity: root.darkMode ? 0.14 : 0.55
    property bool shadowEnabled:      (materialType === "popover")

    // Accessibility fallback
    property bool reduceTransparency: false
    property color fallbackColor:     _presetConfig.fallback

    function syncCompositorBlur() {
        if (typeof bridge !== "undefined" && typeof bridge.requestBlur === "function") {
            bridge.requestBlur(true, Math.max(22, root.blurAmount));
        }
    }

    // On creation & theme transitions, signal compositor-level backdrop blur
    Component.onCompleted: syncCompositorBlur()
    onDarkModeChanged: syncCompositorBlur()

    // ── 0. Dual-Layer Depth Shadows (Ambient + Key Contact) ─────
    Rectangle {
        id: shadowSource
        anchors.fill: parent
        radius: root.cornerRadius
        color: "#FF000000"
        visible: false
    }

    MultiEffect {
        id: ambientShadow
        anchors.fill: shadowSource
        source: shadowSource
        autoPaddingEnabled: true
        blurMax: 12
        visible: root.shadowEnabled && !root.reduceTransparency
        shadowEnabled: true
        shadowColor: root.darkMode ? Qt.rgba(0.0, 0.0, 0.0, 0.34) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.16)
        shadowBlur: 0.58
        shadowVerticalOffset: 4
        shadowHorizontalOffset: 0
        shadowOpacity: root.darkMode ? 0.45 : 0.32
    }

    MultiEffect {
        id: keyShadow
        anchors.fill: shadowSource
        source: shadowSource
        autoPaddingEnabled: true
        blurMax: 6
        visible: root.shadowEnabled && !root.reduceTransparency
        shadowEnabled: true
        shadowColor: root.darkMode ? Qt.rgba(0.0, 0.0, 0.0, 0.44) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.22)
        shadowBlur: 0.32
        shadowVerticalOffset: 1
        shadowHorizontalOffset: 0
        shadowOpacity: root.darkMode ? 0.56 : 0.38
    }

    // ── 1. Translucent Fluid Glass Body ──────────────────────────
    Rectangle {
        id: fluidBody
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.reduceTransparency
               ? root.fallbackColor
               : Qt.rgba(root.tintColor.r, root.tintColor.g, root.tintColor.b, root.fluidOpacity)
        border.color: root.darkMode
                      ? Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, Math.max(0.11, root.rimOpacity * 0.34))
                      : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, Math.max(0.11, root.rimOpacity * 0.34))
        border.width: root.rimWidth
    }

    // ── 2. Top Edge Crisp 1px Inner Specular Highlight ───────────
    Rectangle {
        id: topHighlight
        anchors.top: fluidBody.top
        anchors.topMargin: 1
        anchors.left: fluidBody.left
        anchors.right: fluidBody.right
        anchors.leftMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
        anchors.rightMargin: root.cornerRadius > 2 ? Math.round(root.cornerRadius) : 0
        height: 1
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.cornerRadius > 2 ? 0.04 : root.topSpecularOpacity) : Qt.rgba(1, 1, 1, root.cornerRadius > 2 ? 0.18 : 0.55) }
            GradientStop { position: 0.12; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.topSpecularOpacity) : Qt.rgba(1, 1, 1, 0.72) }
            GradientStop { position: 0.88; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.topSpecularOpacity) : Qt.rgba(1, 1, 1, 0.72) }
            GradientStop { position: 1.00; color: root.darkMode ? Qt.rgba(244/255, 242/255, 237/255, root.cornerRadius > 2 ? 0.04 : root.topSpecularOpacity) : Qt.rgba(1, 1, 1, root.cornerRadius > 2 ? 0.18 : 0.55) }
        }
        visible: !root.reduceTransparency
    }

    // ── 3. Bottom Edge 3D Inner Volume Shadow (1px) ──────────────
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
        visible: !root.reduceTransparency
    }
}
