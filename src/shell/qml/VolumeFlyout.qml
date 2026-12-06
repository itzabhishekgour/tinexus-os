// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// VolumeFlyout.qml — Tactile Control-Center Pill Sound Flyout with JellyFluid
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 272
    readonly property int cardHeight: 174
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property string accentHex: acc.primary

    property int localVolume: (typeof bridge !== "undefined") ? bridge.volume : 75

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onVolumeChanged() {
            if (!sliderMouseArea.pressed) {
                root.localVolume = bridge.volume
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
                height: 24
                spacing: 8

                Rectangle {
                    width: 24
                    height: 24
                    radius: 6
                    color: muteMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    Image {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/" + (typeof bridge !== "undefined" && (bridge.soundMuted || root.localVolume === 0)
                                ? ("audio-volume-muted-symbolic?color=" + encodeURIComponent(root.pal.error))
                                : ("audio-volume-high-symbolic?color=" + encodeURIComponent(root.accentHex)))
                    }

                    MouseArea {
                        id: muteMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.soundMuted = !bridge.soundMuted
                            }
                        }
                    }
                }

                Text {
                    text: "Sound"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 14
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    text: typeof bridge !== "undefined" ? (bridge.soundMuted ? "Muted" : (root.localVolume + "%")) : (root.localVolume + "%")
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // Tactile Tinexus Pill Slider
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

                    readonly property real ratio: Math.max(0.0, Math.min(1.0, root.localVolume / 100.0))

                    Rectangle {
                        id: sliderFill
                        height: parent.height
                        width: parent.height + (parent.width - parent.height) * sliderTrack.ratio
                        radius: 14
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: (typeof bridge !== "undefined" && bridge.soundMuted) ? "#5E5C56" : Qt.darker(root.accentHex, 1.15) }
                            GradientStop { position: 1.0; color: (typeof bridge !== "undefined" && bridge.soundMuted) ? "#7A776F" : root.accentHex }
                        }
                    }

                    // Embedded Glyph inside Track
                    Image {
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 13
                        height: 13
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/" + (typeof bridge !== "undefined" && (bridge.soundMuted || root.localVolume === 0)
                                ? "audio-volume-muted-symbolic"
                                : "audio-volume-medium-symbolic") + "?color=" + encodeURIComponent(root.acc.btn_text)
                    }

                    // Smooth Circular Knob at Fill Edge
                    Rectangle {
                        width: 22
                        height: 22
                        radius: 11
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(3, sliderFill.width - width - 3)
                        color: (sliderFill.width >= width + 6) ? root.acc.btn_text : "#FFFFFF"
                        border.color: Qt.rgba(0, 0, 0, 0.20)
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
                            var pct = Math.round(norm * 100)
                            root.localVolume = pct
                            if (typeof bridge !== "undefined") {
                                bridge.volume = pct
                            }
                        }

                        onPressed: function(mouse) {
                            if (typeof bridge !== "undefined") bridge.beginVolumeDrag()
                            applyFromMouse(mouse.x)
                        }
                        onPositionChanged: function(mouse) {
                            if (pressed) applyFromMouse(mouse.x)
                        }
                        onReleased: function(mouse) {
                            applyFromMouse(mouse.x)
                            if (typeof bridge !== "undefined") bridge.endVolumeDrag()
                        }
                        onCanceled: {
                            if (typeof bridge !== "undefined") bridge.endVolumeDrag()
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // Real Active Output Device Pill
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 8
                color: root.pal.bgCard
                border.color: root.pal.borderSubtle

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        sourceSize.width: 14
                        sourceSize.height: 14
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/audio-speakers-symbolic?color=" + encodeURIComponent(root.accentHex)
                    }

                    Text {
                        text: (typeof bridge !== "undefined" && bridge.outputDeviceName.length > 0)
                              ? bridge.outputDeviceName
                              : "Audio Output"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }
        }
    }
}
