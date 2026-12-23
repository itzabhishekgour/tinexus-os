// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// TinexusSlider.qml — JellyFluid v1 Slider (10px track, 28px knob, 1.4x0.86 drag)
// Ref: docs/JELLYFLUID.md
// ============================================================================
import QtQuick
import "."

Item {
    id: root
    implicitWidth: 200
    implicitHeight: 26

    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real value: 50
    property bool enabled: true
    property bool gradientTrack: false
    property color gradientStart: "#F59E0B"
    property color gradientEnd: "#93C5FD"
    property bool showThumbWhenDisabled: true
    property bool reducedMotion: Theme.motion.reducedMotion ||
                                 (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)
    property real _liveValue: value
    readonly property bool pressed: sliderMouse.pressed

    signal moved(real val)
    signal released(real val)

    onValueChanged: {
        if (!sliderMouse.pressed) {
            _liveValue = value
        }
    }

    opacity: root.enabled ? 1.0 : 0.45

    function updateValueFromMouse(mouseX) {
        if (!root.enabled) return
        var padding = thumb.width / 2
        var availableWidth = root.width - thumb.width
        if (availableWidth <= 0) return
        var pos = Math.max(0, Math.min(mouseX - padding, availableWidth))
        var ratio = pos / availableWidth
        var rawVal = root.from + ratio * (root.to - root.from)
        if (root.stepSize > 0) {
            rawVal = Math.round((rawVal - root.from) / root.stepSize) * root.stepSize + root.from
        }
        rawVal = Math.max(root.from, Math.min(root.to, rawVal))
        if (root._liveValue !== rawVal) {
            root._liveValue = rawVal
            root.moved(rawVal)
        }
    }

    // 10px Groove
    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.jelly.sliderTrackH
        radius: height * 0.5
        color: root.gradientTrack ? "transparent" : root.pal.borderHairline

        // Optional full-span horizontal gradient (used for Color Temperature)
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            visible: root.gradientTrack
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: root.gradientStart }
                GradientStop { position: 1.0; color: root.gradientEnd }
            }
        }

        // Filled progress track
        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            radius: parent.radius
            visible: !root.gradientTrack
            width: {
                var range = root.to - root.from
                if (range <= 0) return 0
                var pct = Math.max(0, Math.min(1.0, (root._liveValue - root.from) / range))
                return pct * parent.width
            }
            color: root.acc.primary
        }
    }

    // 28px Knob contact shadow (warm stone)
    Rectangle {
        visible: thumb.visible
        width: thumb.width
        height: thumb.height
        radius: thumb.radius
        x: thumb.x
        y: thumb.y + 2
        color: Qt.rgba(Qt.color(root.pal.shadowColor).r, Qt.color(root.pal.shadowColor).g, Qt.color(root.pal.shadowColor).b, root.isDark ? 0.30 : 0.16)
        transform: Scale {
            origin.x: thumb.width * 0.5
            origin.y: thumb.height * 0.5
            xScale: thumbScale.xScale
            yScale: thumbScale.yScale
        }
    }

    // 28px Knob — near-white top with light accent shade bottom, 1.4x0.86 drag squash
    Rectangle {
        id: thumb
        visible: root.enabled || root.showThumbWhenDisabled
        width: Theme.jelly.sliderKnob
        height: Theme.jelly.sliderKnob
        radius: height * 0.5
        anchors.verticalCenter: parent.verticalCenter
        x: {
            var range = root.to - root.from
            if (range <= 0) return 0
            var pct = Math.max(0, Math.min(1.0, (root._liveValue - root.from) / range))
            return pct * (root.width - width)
        }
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
            id: thumbScale
            origin.x: thumb.width * 0.5
            origin.y: thumb.height * 0.5
            xScale: (!root.reducedMotion && sliderMouse.pressed) ? 1.40 : (sliderMouse.containsMouse && !root.reducedMotion ? 1.06 : 1.0)
            yScale: (!root.reducedMotion && sliderMouse.pressed) ? 0.86 : (sliderMouse.containsMouse && !root.reducedMotion ? 1.06 : 1.0)

            Behavior on xScale {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : (sliderMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                    easing.type: sliderMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                    easing.amplitude: 1.0
                    easing.period: 0.40
                }
            }
            Behavior on yScale {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : (sliderMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                    easing.type: sliderMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                    easing.amplitude: 1.0
                    easing.period: 0.40
                }
            }
        }
    }

    MouseArea {
        id: sliderMouse
        anchors.fill: parent
        hoverEnabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        preventStealing: true

        onPressed: (mouse) => root.updateValueFromMouse(mouse.x)
        onPositionChanged: (mouse) => {
            if (pressed) {
                root.updateValueFromMouse(mouse.x)
            }
        }
        onReleased: (mouse) => {
            root.updateValueFromMouse(mouse.x)
            root.released(root._liveValue)
        }
    }
}
