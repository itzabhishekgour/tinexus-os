// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// WindowControls.qml — Signature Morphing Tinexus Window Controls
// Order (left to right): Maximize, Minimize, Close
//   - Maximize: Solid Warm Yellow horizontal rect (▭) -> crisp square (□) on hover (160ms)
//   - Minimize: Solid Warm Green downward triangle (▽) -> crisp minus bar (−) on hover (160ms)
//   - Close:    Solid Warm Red circle (13x13, no inner cross) -> crisp Warm Red × on hover (160ms)
// ============================================================================
import QtQuick
import QtQuick.Window

Row {
    id: root
    spacing: 8

    property var targetWindow: (typeof window !== "undefined" ? window : (typeof rootWindow !== "undefined" ? rootWindow : root.Window.window))
    property bool showMaximize: true
    property bool showMinimize: true
    property bool emitCloseSignal: false
    property bool inactive: false
    readonly property alias containsCloseHover: closeArea.containsMouse
    signal closeRequested()
    opacity: inactive ? 0.48 : 1.0
    property bool isDark: {
        if (typeof bridge !== "undefined" && bridge && bridge.darkMode !== undefined) return bridge.darkMode
        if (typeof monitorBridge !== "undefined" && monitorBridge && monitorBridge.darkMode !== undefined) return monitorBridge.darkMode
        if (typeof termBridge !== "undefined" && termBridge && termBridge.darkMode !== undefined) return termBridge.darkMode
        return true
    }
    property int accentIndex: {
        if (typeof bridge !== "undefined" && bridge && bridge.accentIndex !== undefined) return bridge.accentIndex
        if (typeof monitorBridge !== "undefined" && monitorBridge && monitorBridge.accentIndex !== undefined) return monitorBridge.accentIndex
        if (typeof termBridge !== "undefined" && termBridge && termBridge.accentIndex !== undefined) return termBridge.accentIndex
        return 0
    }

    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, accentIndex)
    readonly property color maxWarmYellow: root.isDark ? "#FACC15" : "#D97706"
    readonly property color minWarmGreen:  root.isDark ? "#4ADE80" : "#15803D"
    readonly property color closeWarmRed:  root.isDark ? "#F87171" : "#DC2626"

    // ── 1. Maximize / Restore (Warm Yellow ▭ -> Crisp Square □ on hover) ──────
    Item {
        id: maxBtn
        visible: root.showMaximize
        width: 20
        height: 20

        Canvas {
            id: maxCanvas
            anchors.centerIn: parent
            width: 20
            height: 20
            property real morph: maxArea.containsMouse ? 1.0 : 0.0
            property color fillCol: maxArea.pressed ? Qt.darker(root.maxWarmYellow, 1.15) : root.maxWarmYellow
            Behavior on morph { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            onMorphChanged: requestPaint()
            onFillColChanged: requestPaint()
            Component.onCompleted: requestPaint()

            scale: maxArea.pressed ? 0.92 : 1.0
            Behavior on scale { NumberAnimation { duration: 90 } }

            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.fillStyle = fillCol.toString()

                var t = morph
                var cx = width * 0.5
                var cy = height * 0.5
                var w = 14.0 * (1.0 - t) + 12.0 * t
                var h = 8.5 * (1.0 - t) + 12.0 * t
                var rad = 2.0 * (1.0 - t) + 2.2 * t

                ctx.beginPath()
                ctx.roundedRect(cx - w * 0.5, cy - h * 0.5, w, h, rad, rad)
                ctx.fill()

                // Open interior cutout smoothly after t > 0.15 so hover forms a crisp 1.8px square outline (□)
                var hollow = Math.max(0.0, (t - 0.15) / 0.85)
                if (hollow > 0.02) {
                    var iw = Math.max(0.5, (w - 3.6) * hollow)
                    var ih = Math.max(0.5, (h - 3.6) * hollow)
                    var ir = Math.max(0.3, (rad - 1.2) * hollow)
                    ctx.save()
                    ctx.globalCompositeOperation = "destination-out"
                    ctx.fillStyle = "#000000"
                    ctx.beginPath()
                    ctx.roundedRect(cx - iw * 0.5, cy - ih * 0.5, iw, ih, ir, ir)
                    ctx.fill()
                    ctx.restore()
                }
            }
        }

        MouseArea {
            id: maxArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                var win = root.targetWindow ? root.targetWindow : root.Window.window
                if (win) {
                    if (win.visibility === Window.Maximized) {
                        win.showNormal()
                    } else {
                        win.showMaximized()
                    }
                }
            }
        }
    }

    // ── 2. Minimize (Warm Green ▽ -> Minus Bar − 13x2.4 on hover) ───────────
    Item {
        id: minBtn
        visible: root.showMinimize
        width: 20
        height: 20

        Canvas {
            id: minCanvas
            anchors.centerIn: parent
            width: 20
            height: 20
            property real morph: minArea.containsMouse ? 1.0 : 0.0
            property color fillCol: minArea.pressed ? Qt.darker(root.minWarmGreen, 1.15) : root.minWarmGreen
            Behavior on morph { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            onMorphChanged: requestPaint()
            onFillColChanged: requestPaint()
            Component.onCompleted: requestPaint()

            scale: minArea.pressed ? 0.92 : 1.0
            Behavior on scale { NumberAnimation { duration: 90 } }

            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.fillStyle = fillCol.toString()

                var t = morph
                var cx = width * 0.5
                var cy = height * 0.5

                if (t > 0.88) {
                    var barW = 13.0
                    var barH = 2.4
                    ctx.beginPath()
                    ctx.roundedRect(cx - barW * 0.5, cy - barH * 0.5, barW, barH, 1.2, 1.2)
                    ctx.fill()
                    return
                }

                // 4-vertex downward-triangle-to-bar trapezoid (halfBot = 0 at t=0 -> crisp ▽)
                var halfTop = 6.5
                var halfBot = 6.5 * t
                var yTop = (cy - 4.2) * (1.0 - t) + (cy - 1.2) * t
                var yBot = (cy + 5.0) * (1.0 - t) + (cy + 1.2) * t

                ctx.beginPath()
                ctx.moveTo(cx - halfTop, yTop)
                ctx.lineTo(cx + halfTop, yTop)
                ctx.lineTo(cx + halfBot, yBot)
                ctx.lineTo(cx - halfBot, yBot)
                ctx.closePath()
                ctx.fill()
            }
        }

        MouseArea {
            id: minArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                var win = root.targetWindow ? root.targetWindow : root.Window.window
                if (win) {
                    if (typeof win.showMinimized === "function") {
                        win.showMinimized()
                    } else {
                        win.visibility = Window.Minimized
                    }
                }
            }
        }
    }

    // ── 3. Close (Warm Red 13x13 Circle -> Crisp Warm Red × on hover) ────────
    Item {
        id: closeBtn
        width: 20
        height: 20

        Canvas {
            id: closeCanvas
            anchors.centerIn: parent
            width: 20
            height: 20
            property real morph: closeArea.containsMouse ? 1.0 : 0.0
            property color fillCol: closeArea.pressed ? Qt.darker(root.closeWarmRed, 1.15) : root.closeWarmRed
            Behavior on morph { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            onMorphChanged: requestPaint()
            onFillColChanged: requestPaint()
            Component.onCompleted: requestPaint()

            scale: closeArea.pressed ? 0.92 : 1.0
            Behavior on scale { NumberAnimation { duration: 90 } }

            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)

                var t = morph
                var cx = width * 0.5
                var cy = height * 0.5
                var col = fillCol

                // 1) Solid 13x13 Warm Red circle (r=6.5) that contracts & fades cleanly on hover
                var circleFade = Math.max(0.0, 1.0 - t * 1.35)
                if (circleFade > 0.01) {
                    var rad = 6.5 * (1.0 - 0.35 * t)
                    ctx.save()
                    ctx.globalAlpha = circleFade
                    ctx.fillStyle = col.toString()
                    ctx.beginPath()
                    ctx.arc(cx, cy, rad, 0, Math.PI * 2)
                    ctx.closePath()
                    ctx.fill()
                    ctx.restore()
                }

                // 2) Contracting arc sweep mid-morph (visible during 0.08..0.85 transition)
                var ringAlpha = Math.sin(Math.PI * t) * 0.72
                if (ringAlpha > 0.02) {
                    var ringR = 6.5 - 1.8 * t
                    var arcSpan = Math.PI * 2 * (1.0 - t * 0.75)
                    ctx.save()
                    ctx.globalAlpha = ringAlpha
                    ctx.strokeStyle = col.toString()
                    ctx.lineWidth = 1.6
                    ctx.lineCap = "round"
                    ctx.beginPath()
                    ctx.arc(cx, cy, ringR, -Math.PI * 0.25, -Math.PI * 0.25 + arcSpan)
                    ctx.stroke()
                    ctx.restore()
                }

                // 3) Crisp Warm Red × (1.8px stroke) extending radially during hover
                var crossProg = Math.min(1.0, Math.max(0.0, (t - 0.12) / 0.88))
                if (crossProg > 0.01) {
                    var arm = 4.4 * crossProg
                    ctx.save()
                    ctx.globalAlpha = crossProg
                    ctx.strokeStyle = col.toString()
                    ctx.lineWidth = 1.8
                    ctx.lineCap = "round"
                    ctx.beginPath()
                    ctx.moveTo(cx - arm, cy - arm)
                    ctx.lineTo(cx + arm, cy + arm)
                    ctx.moveTo(cx + arm, cy - arm)
                    ctx.lineTo(cx - arm, cy + arm)
                    ctx.stroke()
                    ctx.restore()
                }
            }
        }

        MouseArea {
            id: closeArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (root.emitCloseSignal) {
                    root.closeRequested()
                    return
                }
                var win = root.targetWindow ? root.targetWindow : root.Window.window
                if (win) {
                    if (typeof win.close === "function") {
                        win.close()
                    } else {
                        win.visible = false
                    }
                } else {
                    Qt.quit()
                }
            }
        }
    }
}
