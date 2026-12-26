// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// Adaptive monitor/laptop vector graphic modeled after assets/icons/status/monitor-27in-16x9.svg.
// Dynamically adjusts bezel aspect ratio and aspect badge text from the live display resolution.
Item {
    id: root
    implicitWidth: 100
    implicitHeight: 64

    property string resolutionText: "1920 × 1080"
    property bool isBuiltIn: true
    property bool selected: true
    property bool isDark: true
    property color accentColor: "#1860DC"
    property bool compact: false

    readonly property var parsedSize: {
        var m = /(\d+)\s*[×x]\s*(\d+)/.exec(root.resolutionText)
        if (m) {
            var pw = parseInt(m[1], 10)
            var ph = parseInt(m[2], 10)
            if (pw > 0 && ph > 0) return { w: pw, h: ph }
        }
        return { w: 1920, h: 1080 }
    }

    readonly property real aspectRatio: {
        var r = parsedSize.w / parsedSize.h
        return Math.max(1.25, Math.min(2.38, r))
    }

    readonly property string aspectLabel: {
        var w = parsedSize.w
        var h = parsedSize.h
        var ratio = w / h
        if (Math.abs(ratio - 16 / 9) < 0.04) return "16:9"
        if (Math.abs(ratio - 16 / 10) < 0.04) return "16:10"
        if (Math.abs(ratio - 21 / 9) < 0.09) return "21:9"
        if (Math.abs(ratio - 32 / 9) < 0.12) return "32:9"
        if (Math.abs(ratio - 4 / 3) < 0.04) return "4:3"
        if (Math.abs(ratio - 3 / 2) < 0.04) return "3:2"
        function gcd(a, b) { return b === 0 ? a : gcd(b, a % b) }
        var g = gcd(w, h)
        var rw = Math.round(w / g)
        var rh = Math.round(h / g)
        if (rw > 40) return ratio.toFixed(1) + ":1"
        return rw + ":" + rh
    }

    readonly property int standHeight: root.isBuiltIn ? (compact ? 4 : 5) : (compact ? 9 : 12)
    readonly property int maxFrameW: root.width - 6
    readonly property int maxFrameH: root.height - standHeight - 2
    readonly property int frameHeight: Math.max(24, Math.min(maxFrameH, Math.round(maxFrameW / root.aspectRatio)))
    readonly property int frameWidth: Math.max(36, Math.min(maxFrameW, Math.round(frameHeight * root.aspectRatio)))

    Item {
        width: root.frameWidth
        height: root.frameHeight + root.standHeight
        anchors.centerIn: parent
        opacity: root.selected ? 1.0 : 0.72

        // External display neck & foot (when HDMI / DP external monitor)
        Canvas {
            visible: !root.isBuiltIn
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.frameHeight - 1
            width: Math.round(root.frameWidth * 0.44)
            height: root.standHeight + 1
            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                var neckTopW = Math.max(10, Math.round(width * 0.34))
                var neckBotW = Math.max(14, Math.round(width * 0.48))
                var neckH = Math.max(5, height - 4)
                var cx = width / 2

                var neckGrad = ctx.createLinearGradient(0, 0, 0, neckH)
                neckGrad.addColorStop(0.0, "#1e293b")
                neckGrad.addColorStop(0.55, "#475569")
                neckGrad.addColorStop(1.0, "#94a3b8")
                ctx.fillStyle = neckGrad
                ctx.beginPath()
                ctx.moveTo(cx - neckTopW / 2, 0)
                ctx.lineTo(cx + neckTopW / 2, 0)
                ctx.lineTo(cx + neckBotW / 2, neckH)
                ctx.lineTo(cx - neckBotW / 2, neckH)
                ctx.closePath()
                ctx.fill()

                // Base plate
                ctx.fillStyle = "#64748b"
                ctx.beginPath()
                ctx.roundedRect(0, height - 3.5, width, 3.5, 1.5, 1.5)
                ctx.fill()
                ctx.fillStyle = "#cbd5e1"
                ctx.beginPath()
                ctx.roundedRect(2, height - 4, width - 4, 1.8, 0.9, 0.9)
                ctx.fill()
            }
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
        }

        // Built-in laptop base deck
        Rectangle {
            visible: root.isBuiltIn
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.frameHeight
            width: Math.min(root.width, Math.round(root.frameWidth * 1.12))
            height: root.standHeight
            radius: Math.max(2, root.standHeight / 2)
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#94a3b8" }
                GradientStop { position: 1.0; color: "#475569" }
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                width: Math.round(parent.width * 0.16)
                height: Math.max(1, Math.round(parent.height * 0.45))
                radius: 1
                color: "#1e293b"
            }
        }

        // Outer metallic bezel
        Rectangle {
            width: root.frameWidth
            height: root.frameHeight
            radius: root.compact ? 5 : 6
            border.width: root.selected ? 1 : 0
            border.color: root.selected ? Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.72) : "transparent"
            gradient: Gradient {
                GradientStop { position: 0.0; color: root.selected ? (root.isDark ? "#64748b" : "#94a3b8") : (root.isDark ? "#475569" : "#64748b") }
                GradientStop { position: 0.5; color: root.isDark ? "#334155" : "#475569" }
                GradientStop { position: 1.0; color: root.isDark ? "#1e293b" : "#334155" }
            }

            // Inner dark bezel
            Rectangle {
                anchors.fill: parent
                anchors.margins: root.compact ? 1.5 : 2
                radius: root.compact ? 3.5 : 4.5
                color: "#0f172a"

                // Active screen surface
                Rectangle {
                    id: screenRect
                    anchors.fill: parent
                    anchors.margins: root.compact ? 1.5 : 2
                    radius: root.compact ? 2.5 : 3
                    clip: true

                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "#0ea5e9" }
                        GradientStop { position: 0.5; color: "#6366f1" }
                        GradientStop { position: 1.0; color: "#a855f7" }
                    }

                    // Diagonal glass reflection sheen
                    Canvas {
                        anchors.fill: parent
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var g = ctx.createLinearGradient(0, 0, width, height)
                            g.addColorStop(0.0, "rgba(255,255,255,0.34)")
                            g.addColorStop(1.0, "rgba(255,255,255,0.0)")
                            ctx.fillStyle = g
                            ctx.beginPath()
                            ctx.moveTo(width * 0.63, 0)
                            ctx.lineTo(width * 0.78, 0)
                            ctx.lineTo(width * 0.36, height)
                            ctx.lineTo(width * 0.22, height)
                            ctx.closePath()
                            ctx.fill()
                        }
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                    }

                    // Top specular highlight edge
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 1
                        color: "#ffffff"
                        opacity: 0.30
                    }

                    // Live aspect ratio badge (adjusts automatically per connected output)
                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.max(compact ? 22 : 28, aspectTxt.implicitWidth + (compact ? 8 : 10))
                        height: compact ? 12 : 14
                        radius: height / 2
                        color: "#0f172a"
                        opacity: 0.80

                        Text {
                            id: aspectTxt
                            anchors.centerIn: parent
                            text: root.aspectLabel
                            color: "#ffffff"
                            font.pixelSize: compact ? 7 : 8
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }
}
