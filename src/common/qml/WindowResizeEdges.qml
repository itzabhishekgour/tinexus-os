// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// WindowResizeEdges.qml — Invisible Edge & Corner Resize Handles for Frameless
// Wayland/Qt Quick windows using Window.startSystemResize().
// ============================================================================
import QtQuick
import QtQuick.Window

Item {
    id: resizeRoot
    required property var targetWindow
    property int edgeSize: 6
    property bool active: targetWindow && targetWindow.visibility === Window.Windowed

    anchors.fill: parent
    visible: active
    z: 990

    // Left edge
    MouseArea {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: resizeRoot.edgeSize
        anchors.bottomMargin: resizeRoot.edgeSize
        width: resizeRoot.edgeSize
        cursorShape: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.LeftEdge)
    }

    // Right edge
    MouseArea {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: resizeRoot.edgeSize
        anchors.bottomMargin: resizeRoot.edgeSize
        width: resizeRoot.edgeSize
        cursorShape: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.RightEdge)
    }

    // Top edge
    MouseArea {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: resizeRoot.edgeSize
        anchors.rightMargin: resizeRoot.edgeSize
        height: resizeRoot.edgeSize
        cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.TopEdge)
    }

    // Bottom edge
    MouseArea {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: resizeRoot.edgeSize
        anchors.rightMargin: resizeRoot.edgeSize
        height: resizeRoot.edgeSize
        cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.BottomEdge)
    }

    // Top-left corner
    MouseArea {
        anchors.top: parent.top
        anchors.left: parent.left
        width: resizeRoot.edgeSize * 2
        height: resizeRoot.edgeSize * 2
        cursorShape: Qt.SizeFDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.TopEdge | Qt.LeftEdge)
    }

    // Top-right corner
    MouseArea {
        anchors.top: parent.top
        anchors.right: parent.right
        width: resizeRoot.edgeSize * 2
        height: resizeRoot.edgeSize * 2
        cursorShape: Qt.SizeBDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.TopEdge | Qt.RightEdge)
    }

    // Bottom-left corner
    MouseArea {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: resizeRoot.edgeSize * 2
        height: resizeRoot.edgeSize * 2
        cursorShape: Qt.SizeBDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.BottomEdge | Qt.LeftEdge)
    }

    // Bottom-right corner
    MouseArea {
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: resizeRoot.edgeSize * 2
        height: resizeRoot.edgeSize * 2
        cursorShape: Qt.SizeFDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: if (resizeRoot.targetWindow) resizeRoot.targetWindow.startSystemResize(Qt.BottomEdge | Qt.RightEdge)
    }
}
