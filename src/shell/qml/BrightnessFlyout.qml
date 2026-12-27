// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// BrightnessFlyout.qml — Tactile Control-Center Pill Display Flyout
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 272
    readonly property int cardHeight: 118
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property int accIdx: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
    readonly property var acc: Theme.accent(isDark, accIdx)
    readonly property bool reducedMotion: Theme.motion.reducedMotion ||
                                          (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)

    property int _dragBrightness: 80
    readonly property int localBrightness: sliderMouseArea.pressed
                                           ? _dragBrightness
                                           : ((typeof bridge !== "undefined") ? bridge.brightness : 80)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: briGlass.openOffsetY
        }

        JellyFluid {
            id: briGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.brightnessFlyoutOpen
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "BrightnessFlyout"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.jelly.pad
            spacing: Theme.jelly.spaceSm

            // Header
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.jelly.headerHeight
                Layout.minimumHeight: Theme.jelly.headerHeight
                Layout.leftMargin: Theme.jelly.headerInsetX
                Layout.rightMargin: Theme.jelly.headerInsetX
                spacing: Theme.jelly.headerIconGap

                Item {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24

                    Image {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        sourceSize.width: 16
                        sourceSize.height: 16
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/display-brightness-symbolic?color=" + encodeURIComponent(root.pal.warning)
                    }
                }

                Text {
                    text: "Display"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.headerTitlePx
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    text: root.localBrightness + "%"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.sliderValuePx
                    font.weight: Font.DemiBold
                    font.features: ({ "tnum": 1 })
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // JellyFluid v1 Brightness Slider (6px track, 21px knob, 1.4x0.86 drag squash)
            Item {
                Layout.fillWidth: true
                height: 32

                Rectangle {
                    id: sliderTrack
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: Theme.jelly.sliderTrackH
                    radius: height * 0.5
                    color: root.isDark ? Qt.rgba(0, 0, 0, 0.36) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.14)
                    border.color: root.pal.borderHairline
                    border.width: 1

                    readonly property real ratio: Math.max(0.0, Math.min(1.0, (root.localBrightness - 5) / 95.0))

                    Rectangle {
                        id: sliderFill
                        height: parent.height
                        width: Math.max(parent.height, parent.width * sliderTrack.ratio)
                        radius: parent.radius
                        color: root.acc.primary
                    }
                }

                // Knob contact shadow
                Rectangle {
                    width: knob.width
                    height: knob.height
                    radius: knob.radius
                    x: knob.x
                    y: knob.y + 2
                    color: Qt.rgba(Qt.color(root.pal.shadowColor).r, Qt.color(root.pal.shadowColor).g, Qt.color(root.pal.shadowColor).b, root.isDark ? 0.30 : 0.16)
                    transform: Scale {
                        origin.x: knob.width * 0.5
                        origin.y: knob.height * 0.5
                        xScale: knobScale.xScale
                        yScale: knobScale.yScale
                    }
                }

                Rectangle {
                    id: knob
                    width: Theme.jelly.sliderKnob
                    height: Theme.jelly.sliderKnob
                    radius: height * 0.5
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(0, Math.min(sliderTrack.width - width, sliderTrack.ratio * (sliderTrack.width - width)))
                    border.color: Qt.rgba(Qt.color(root.pal.shadowColor).r, Qt.color(root.pal.shadowColor).g, Qt.color(root.pal.shadowColor).b, 0.14)
                    border.width: 1

                    gradient: Gradient {
                        orientation: Gradient.Vertical
                        GradientStop { position: 0.0; color: root.pal.jellyKnobTop }
                        GradientStop {
                            position: 1.0
                            color: Qt.rgba(
                                Qt.color(root.pal.jellyKnobTop).r * 0.78 + Qt.color(root.acc.primary).r * 0.22,
                                Qt.color(root.pal.jellyKnobTop).g * 0.78 + Qt.color(root.acc.primary).g * 0.22,
                                Qt.color(root.pal.jellyKnobTop).b * 0.78 + Qt.color(root.acc.primary).b * 0.22,
                                1.0
                            )
                        }
                    }

                    transform: Scale {
                        id: knobScale
                        origin.x: knob.width * 0.5
                        origin.y: knob.height * 0.5
                        xScale: (!root.reducedMotion && sliderMouseArea.pressed) ? 1.40 : 1.0
                        yScale: (!root.reducedMotion && sliderMouseArea.pressed) ? 0.86 : 1.0
                        Behavior on xScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (sliderMouseArea.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: sliderMouseArea.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.40
                            }
                        }
                        Behavior on yScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (sliderMouseArea.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: sliderMouseArea.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.40
                            }
                        }
                    }
                }

                MouseArea {
                    id: sliderMouseArea
                    anchors.fill: parent
                    preventStealing: true
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    function applyFromMouse(mx) {
                        const pad = knob.width * 0.5
                        const usable = Math.max(1, sliderTrack.width - knob.width)
                        const norm = Math.max(0.0, Math.min(1.0, (mx - pad) / usable))
                        const pct = Math.max(5, Math.min(100, Math.round(5 + norm * 95)))
                        root._dragBrightness = pct
                        if (typeof bridge !== "undefined") {
                            bridge.brightness = pct
                        }
                    }

                    onPressed: function(mouse) {
                        if (typeof bridge !== "undefined") {
                            root._dragBrightness = bridge.brightness
                            bridge.beginBrightnessDrag()
                        }
                        applyFromMouse(mouse.x)
                    }
                    onPositionChanged: function(mouse) {
                        if (pressed) applyFromMouse(mouse.x)
                    }
                    onReleased: function(mouse) {
                        applyFromMouse(mouse.x)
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
