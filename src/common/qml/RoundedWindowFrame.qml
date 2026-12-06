// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// RoundedWindowFrame.qml — True GPU-Masked 12px Rounded CSD Window Container
// Uses QtQuick.Effects MultiEffect alpha-masking because Item.clip: true in
// Qt Quick clips only to axis-aligned rectangles, ignoring Rectangle.radius.
// Snaps to sharp 0px corners when isSharp is true (Maximized / FullScreen).
// ============================================================================
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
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

    readonly property var hostWindow: Window.window
    readonly property bool isTiledGeometry: {
        if (!hostWindow || hostWindow.visibility !== Window.Windowed) return false
        var sw = (typeof Screen !== "undefined" && Screen.width > 0) ? Screen.width : 0
        var sh = (typeof Screen !== "undefined" && Screen.height > 0) ? Screen.height : 0
        var aw = (typeof Screen !== "undefined" && Screen.desktopAvailableWidth > 0) ? Screen.desktopAvailableWidth : sw
        var ah = (typeof Screen !== "undefined" && Screen.desktopAvailableHeight > 0) ? Screen.desktopAvailableHeight : sh
        if (sw <= 0 || sh <= 0) return false
        var w = hostWindow.width
        var h = hostWindow.height
        var halfW = Math.floor(aw / 2)
        var matchesHalfW = Math.abs(w - halfW) <= 2 || Math.abs(w - (aw - halfW)) <= 2
        var fullHWork = sh - 32
        var matchesFullH = (ah > 0 && Math.abs(h - ah) <= 2) || (fullHWork > 0 && Math.abs(h - fullHWork) <= 2)
        var halfAh = Math.floor((ah > 0 ? ah : fullHWork) / 2)
        var halfWorkH = Math.floor(fullHWork / 2)
        var matchesQuarterH = Math.abs(h - halfAh) <= 2 || Math.abs(h - (ah - halfAh)) <= 2 ||
                              Math.abs(h - halfWorkH) <= 2 || Math.abs(h - (fullHWork - halfWorkH)) <= 2
        return matchesHalfW && (matchesFullH || matchesQuarterH)
    }
    readonly property bool effectiveSharp: isSharp || isTiledGeometry
    readonly property real activeRadius: effectiveSharp ? 0 : cornerRadius
    readonly property bool useGpuMask: !effectiveSharp && activeRadius > 0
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
        border.width: frameRoot.effectiveSharp ? 0 : frameRoot.borderWidth
        antialiasing: true
        visible: !frameRoot.effectiveSharp && frameRoot.borderWidth > 0
        z: 100
    }
}
