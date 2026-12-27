// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// VolumeFlyout.qml — Tactile Control-Center JellyFluid v1 Sound Flyout
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 272
    readonly property int cardHeight: 174
    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property int accIdx: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
    readonly property var acc: Theme.accent(isDark, accIdx)
    readonly property string accentHex: acc.primary
    readonly property bool openState: typeof bridge !== "undefined" && bridge && bridge.volumeFlyoutOpen
    readonly property bool reducedMotion: Theme.motion.reducedMotion ||
                                          (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)

    property int _dragVolume: 75
    readonly property int localVolume: sliderMouseArea.pressed
                                       ? _dragVolume
                                       : ((typeof bridge !== "undefined" && bridge) ? bridge.volume : 75)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: flyoutGlass.openOffsetY
        }

        JellyFluid {
            id: flyoutGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: root.openState
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: root.accIdx
            cornerRadius: Theme.jelly.radiusPopup
            reducedMotion: root.reducedMotion
            traceLabel: "VolumeFlyout"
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

                Rectangle {
                    id: muteBtn
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: 8
                    color: muteMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    transform: Scale {
                        origin.x: muteBtn.width * 0.5
                        origin.y: muteBtn.height * 0.5
                        xScale: (!root.reducedMotion && muteMouse.pressed) ? 0.92 : 1.0
                        yScale: (!root.reducedMotion && muteMouse.pressed) ? 0.86 : 1.0
                        Behavior on xScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (muteMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: muteMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                        Behavior on yScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (muteMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: muteMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                    }

                    Image {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/" + (typeof bridge !== "undefined" && bridge && (bridge.soundMuted || root.localVolume === 0)
                                ? ("audio-volume-muted-symbolic?color=" + encodeURIComponent(root.pal.error))
                                : ("audio-volume-high-symbolic?color=" + encodeURIComponent(root.accentHex)))
                    }

                    MouseArea {
                        id: muteMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined" && bridge) {
                                bridge.soundMuted = !bridge.soundMuted
                            }
                        }
                    }
                }

                Text {
                    text: "Sound"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.headerTitlePx
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    text: typeof bridge !== "undefined" && bridge ? (bridge.soundMuted ? "Muted" : (root.localVolume + "%")) : (root.localVolume + "%")
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.sliderValuePx
                    font.weight: Font.DemiBold
                    font.features: ({ "tnum": 1 })
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // JellyFluid v1 Volume Slider (10px track, 28px knob, 1.4x0.86 drag squash)
            Item {
                Layout.fillWidth: true
                height: 36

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

                    readonly property real ratio: Math.max(0.0, Math.min(1.0, root.localVolume / 100.0))

                    Rectangle {
                        id: sliderFill
                        height: parent.height
                        width: Math.max(parent.height, parent.width * sliderTrack.ratio)
                        radius: parent.radius
                        color: (typeof bridge !== "undefined" && bridge && bridge.soundMuted)
                               ? root.pal.textDisabled
                               : root.accentHex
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
                        const pct = Math.round(norm * 100)
                        root._dragVolume = pct
                        if (typeof bridge !== "undefined" && bridge) {
                            bridge.volume = pct
                        }
                    }

                    onPressed: function(mouse) {
                        if (typeof bridge !== "undefined" && bridge) {
                            root._dragVolume = bridge.volume
                            bridge.beginVolumeDrag()
                        }
                        applyFromMouse(mouse.x)
                    }
                    onPositionChanged: function(mouse) {
                        if (pressed) applyFromMouse(mouse.x)
                    }
                    onReleased: function(mouse) {
                        applyFromMouse(mouse.x)
                        if (typeof bridge !== "undefined" && bridge) bridge.endVolumeDrag()
                    }
                    onCanceled: {
                        if (typeof bridge !== "undefined" && bridge) bridge.endVolumeDrag()
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // Real Active Output Device Pill (row radius 13)
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: Theme.jelly.radiusRow
                color: root.pal.glassRowBg
                border.color: root.pal.glassRowBorder
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.jelly.pad
                    anchors.rightMargin: Theme.jelly.pad
                    spacing: Theme.jelly.spaceSm

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        sourceSize.width: 14
                        sourceSize.height: 14
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/audio-speakers-symbolic?color=" + encodeURIComponent(root.accentHex)
                    }

                    Text {
                        text: (typeof bridge !== "undefined" && bridge && bridge.outputDeviceName.length > 0)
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
