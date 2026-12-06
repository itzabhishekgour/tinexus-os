// SPDX-License-Identifier: Apache-2.0
import QtQuick
import "."

Item {
    id: root
    implicitWidth: 200
    implicitHeight: 24

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real value: 50
    property bool enabled: true
    property bool gradientTrack: false
    property color gradientStart: "#F59E0B"
    property color gradientEnd: "#93C5FD"
    property bool showThumbWhenDisabled: true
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

    // Groove
    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.right: parent.right
        height: 6
        radius: 3
        color: root.gradientTrack ? "transparent" : root.pal.borderHairline

        // Optional full-span horizontal gradient (used for Color Temperature)
        Rectangle {
            anchors.fill: parent
            radius: 3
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
            radius: 3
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

    // Thumb with spring hover/press scale
    Rectangle {
        id: thumb
        visible: root.enabled || root.showThumbWhenDisabled
        width: 18
        height: 18
        radius: 9
        anchors.verticalCenter: parent.verticalCenter
        scale: sliderMouse.pressed ? 1.16 : (sliderMouse.containsMouse ? 1.08 : 1.0)
        Behavior on scale {
            SpringAnimation { spring: 6.0; damping: 0.72; epsilon: 0.005 }
        }
        x: {
            var range = root.to - root.from
            if (range <= 0) return 0
            var pct = Math.max(0, Math.min(1.0, (root._liveValue - root.from) / range))
            return pct * (root.width - width)
        }
        color: "#ffffff"
        border.color: root.pal.borderHairline
        border.width: 1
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
