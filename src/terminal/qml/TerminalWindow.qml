// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import tinexus.terminal 1.0
import "../../common/qml"

Window {
    id: root
    width: 860
    height: 540
    minimumWidth: 400
    minimumHeight: 260
    visible: true
    title: "Tinexus Terminal"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    TerminalBridge {
        id: termBridge
    }

    readonly property bool isDark: termBridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, termBridge.accentIndex)

    function syncFocusState() {
        termBridge.setActiveFocus(root.active && root.visibility !== Window.Minimized);
    }

    onActiveChanged: syncFocusState()
    onVisibilityChanged: syncFocusState()
    Component.onCompleted: syncFocusState()

    property bool shellExited: false
    Connections {
        target: termBridge
        function onChildExited() {
            root.shellExited = true;
        }
    }

    RoundedWindowFrame {
        id: windowFrame
        cornerRadius: 12
        isSharp: root.visibility === Window.Maximized || root.visibility === Window.FullScreen
        fillColor: root.pal.bgCanvas
        borderColor: root.active ? root.acc.primary : root.pal.borderHairline
        Behavior on borderColor { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        borderWidth: isSharp ? 0 : 1

        // Top CSD Header Bar
        Rectangle {
            id: headerBar
            width: parent.width
            height: 44
            color: root.isDark ? "#22211E" : root.pal.bgSidebar
            anchors.top: parent.top

            // Window Dragging
            DragHandler {
                target: null
                onActiveChanged: if (active) root.startSystemMove()
            }

            // Monospace Shell Badge (left)
            Rectangle {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: shellTagText.implicitWidth + 14
                height: 20
                radius: 6
                color: root.pal.hoverFill
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    id: shellTagText
                    anchors.centerIn: parent
                    text: "TTY"
                    color: root.pal.textSecondary
                    font.family: "JetBrains Mono"
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }

            // Window Title
            Text {
                text: "Tinexus Terminal"
                color: root.pal.textPrimary
                font.pixelSize: 13
                font.weight: Font.DemiBold
                font.family: "Inter"
                anchors.centerIn: parent
            }

            // Top-Right Signature Geometric Window Controls
            WindowControls {
                targetWindow: root
                isDark: root.isDark
                accentIndex: termBridge.accentIndex
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                z: 5
            }

            // Hairline Bottom Divider
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.pal.borderHairline
            }
        }

        // Terminal Grid Canvas
        TerminalCanvas {
            id: canvas
            anchors.top: headerBar.bottom
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 4
            bridge: termBridge
            focus: true

            Component.onCompleted: {
                canvas.forceActiveFocus();
            }
        }

        // Inline Process Exited Banner
        Rectangle {
            id: exitBanner
            anchors.top: headerBar.bottom
            anchors.topMargin: 10
            anchors.horizontalCenter: parent.horizontalCenter
            width: exitLabel.implicitWidth + 28
            height: 30
            radius: 15
            color: root.pal.bgCard
            border.color: Qt.rgba(root.pal.error.r, root.pal.error.g, root.pal.error.b, 0.50)
            border.width: 1
            opacity: root.shellExited ? 1.0 : 0.0
            visible: opacity > 0.01
            z: 20
            Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            Text {
                id: exitLabel
                anchors.centerIn: parent
                text: "Session exited"
                color: root.pal.error
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
        }
    }
}
