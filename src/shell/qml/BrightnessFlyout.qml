// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// BrightnessFlyout.qml — Tactile Control-Center Pill Display Flyout
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 272
    readonly property int cardHeight: 122
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)

    property int localBrightness: (typeof bridge !== "undefined") ? bridge.brightness : 80

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onBrightnessChanged() {
            if (!sliderMouseArea.pressed) {
                root.localBrightness = bridge.brightness
            }
        }
    }

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 14
            blurAmount: 28
            fluidOpacity: root.isDark ? 0.82 : 0.84
            shadowEnabled: true
            topSpecularOpacity: root.isDark ? 0.14 : 0.45
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            // Header
            RowLayout {
                Layout.fillWidth: true
                height: 22
                spacing: 8

                Image {
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    sourceSize.width: 16
                    sourceSize.height: 16
                    fillMode: Image.PreserveAspectFit
                    source: "image://icon/display-brightness-symbolic?color=" + encodeURIComponent(root.pal.warning)
                }

                Text {
                    text: "Display"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 14
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    text: root.localBrightness + "%"
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // Zero-Lag Tactile Pill Slider
            Item {
                Layout.fillWidth: true
                height: 36

                Rectangle {
                    id: sliderTrack
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 28
                    radius: 14
                    color: root.isDark ? Qt.rgba(0, 0, 0, 0.42) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.12)
                    border.color: root.pal.borderHairline
                    border.width: 1
                    clip: true

                    readonly property real ratio: Math.max(0.0, Math.min(1.0, (root.localBrightness - 5) / 95.0))

                    Rectangle {
                        id: sliderFill
                        height: parent.height
                        width: parent.height + (parent.width - parent.height) * sliderTrack.ratio
                        radius: 14
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: "#D97706" }
                            GradientStop { position: 1.0; color: "#FBBF24" }
                        }
                    }

                    Image {
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 13
                        height: 13
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/display-brightness-symbolic?color=" + encodeURIComponent("#191816")
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        radius: 11
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(3, sliderFill.width - width - 3)
                        color: "#FFFFFF"
                        border.color: Qt.rgba(0, 0, 0, 0.16)
                        border.width: 1
                        scale: sliderMouseArea.pressed ? 1.08 : 1.0
                        Behavior on scale { SpringAnimation { spring: 6.5; damping: 0.72 } }
                    }

                    MouseArea {
                        id: sliderMouseArea
                        anchors.fill: parent
                        preventStealing: true
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        function applyFromMouse(mx) {
                            var pad = 14
                            var usable = Math.max(1, sliderTrack.width - pad * 2)
                            var norm = Math.max(0.0, Math.min(1.0, (mx - pad) / usable))
                            var pct = Math.max(5, Math.min(100, Math.round(5 + norm * 95)))
                            root.localBrightness = pct
                            if (typeof bridge !== "undefined") {
                                bridge.brightness = pct
                            }
                        }

                        onPressed: function(mouse) {
                            if (typeof bridge !== "undefined") bridge.beginBrightnessDrag()
                            applyFromMouse(mouse.x)
                        }
                        onPositionChanged: function(mouse) {
                            if (pressed) applyFromMouse(mouse.x)
                        }
                        onReleased: {
                            if (typeof bridge !== "undefined") bridge.endBrightnessDrag()
                        }
                        onCanceled: {
                            if (typeof bridge !== "undefined") bridge.endBrightnessDrag()
                        }
                    }
                }
            }
        }
    }
}
