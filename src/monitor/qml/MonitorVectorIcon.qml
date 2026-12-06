// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorVectorIcon.qml — Resolution-Independent SVG Glyphs (tinexus-monitor-icons)
// Renders ONLY SVGs from assets/icons/tinexus-monitor-icons via image://monitoricon/
// ============================================================================
import QtQuick

Item {
    id: root

    property string name: "activity"
    property color color: "#FFFFFF"
    property real size: 16.0
    property bool tintEnabled: true
    property real iconRotation: 0

    width: size
    height: size

    Image {
        id: svgImg
        anchors.fill: parent
        visible: root.name.length > 0
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: false
        rotation: root.iconRotation
        sourceSize.width: Math.max(24, Math.round(root.size * 2.0))
        sourceSize.height: Math.max(24, Math.round(root.size * 2.0))
        source: root.name.length > 0
                ? ("image://monitoricon/" + root.name +
                   (root.tintEnabled ? ("?tint=" + encodeURIComponent(root.color.toString())) : ""))
                : ""
    }
}
