// ============================================================================
// RoundedWindowFrame.qml — True GPU-Masked 12px Rounded CSD Window Container
// Uses QtQuick.Effects MultiEffect alpha-masking because Item.clip: true in
// Qt Quick clips only to axis-aligned rectangles, ignoring Rectangle.radius.
// Snaps to sharp 0px corners when isSharp is true (Maximized / FullScreen).
// ============================================================================
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

Item {
    id: frameRoot
    anchors.fill: parent

    property real cornerRadius: 12
    property bool isSharp: false
    property color fillColor: "transparent"
    property color borderColor: "transparent"
    property real borderWidth: 1

    default property alias contentData: contentItem.data

    readonly property real activeRadius: isSharp ? 0 : cornerRadius
    readonly property bool useGpuMask: !isSharp && activeRadius > 0
                                    && GraphicsInfo.api !== GraphicsInfo.Software
                                    && GraphicsInfo.api !== GraphicsInfo.Unknown

    Rectangle {
        id: maskRect
        anchors.fill: parent
        radius: frameRoot.activeRadius
        color: "#ffffff"
        antialiasing: true
        visible: false
        layer.enabled: frameRoot.useGpuMask
        layer.smooth: true
    }

    Item {
        id: contentHost
        anchors.fill: parent
        layer.enabled: frameRoot.useGpuMask
        layer.smooth: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: maskRect
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        Rectangle {
            id: backgroundRect
            anchors.fill: parent
            radius: frameRoot.useGpuMask ? 0 : frameRoot.activeRadius
            color: frameRoot.fillColor
        }

        Item {
            id: contentItem
            anchors.fill: parent
        }
    }

    // Crisp hairline border drawn over masked child layers so headers/sidebars never cover it
    Rectangle {
        id: frameBorder
        anchors.fill: parent
        radius: frameRoot.activeRadius
        color: "transparent"
        border.color: frameRoot.borderColor
        border.width: frameRoot.isSharp ? 0 : frameRoot.borderWidth
        antialiasing: true
        visible: !frameRoot.isSharp && frameRoot.borderWidth > 0
        z: 100
    }
}
