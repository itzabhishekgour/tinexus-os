// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ItemProgressRing.qml — Compact circular progress badge on transferring items
// Uses QtQuick.Shapes PathAngleArc (no Canvas repaint overhead).
// progress: 0.0..1.0 determinate, -2.0 indeterminate, < 0 && !== -2 hidden.
// ============================================================================
import QtQuick
import QtQuick.Shapes

Item {
    id: ringRoot
    property real progress: -1.0
    property color trackColor: Qt.rgba(0, 0, 0, 0.35)
    property color fillColor: "#4E88EB"
    property color bgColor: "#1E1E1E"
    property real ringSize: 16
    property real strokeWidth: 2.2
    property bool pooled: false

    readonly property bool isIndeterminate: progress === -2.0
    readonly property bool isActive: isIndeterminate || (progress >= 0.0 && progress < 1.0)
    readonly property real clamped: Math.max(0.0, Math.min(1.0, progress))

    implicitWidth: ringSize
    implicitHeight: ringSize
    width: ringSize
    height: ringSize
    visible: !pooled && isActive

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: ringRoot.bgColor
        opacity: 0.96
    }

    Shape {
        id: arcShape
        anchors.fill: parent

        ShapePath {
            fillColor: "transparent"
            strokeColor: ringRoot.trackColor
            strokeWidth: ringRoot.strokeWidth
            capStyle: ShapePath.RoundCap

            PathAngleArc {
                centerX: ringRoot.ringSize / 2
                centerY: ringRoot.ringSize / 2
                radiusX: (ringRoot.ringSize - ringRoot.strokeWidth - 2.0) / 2
                radiusY: (ringRoot.ringSize - ringRoot.strokeWidth - 2.0) / 2
                startAngle: 0
                sweepAngle: 360
            }
        }

        ShapePath {
            fillColor: "transparent"
            strokeColor: ringRoot.fillColor
            strokeWidth: ringRoot.strokeWidth
            capStyle: ShapePath.RoundCap

            PathAngleArc {
                id: fgArc
                centerX: ringRoot.ringSize / 2
                centerY: ringRoot.ringSize / 2
                radiusX: (ringRoot.ringSize - ringRoot.strokeWidth - 2.0) / 2
                radiusY: (ringRoot.ringSize - ringRoot.strokeWidth - 2.0) / 2
                startAngle: ringRoot.isIndeterminate ? spinAngle.value : -90
                sweepAngle: ringRoot.isIndeterminate ? 110 : Math.max(18, ringRoot.clamped * 360)
            }
        }
    }

    QtObject {
        id: spinAngle
        property real value: -90
    }

    NumberAnimation {
        target: spinAngle
        property: "value"
        from: -90
        to: 270
        duration: 900
        loops: Animation.Infinite
        running: !ringRoot.pooled && ringRoot.visible && ringRoot.isIndeterminate
    }
}
