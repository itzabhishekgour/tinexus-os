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

    Rectangle {
        id: windowFrame
        anchors.fill: parent
        radius: 12
        color: "#18181c"
        border.color: root.active ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.08)
        Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        border.width: 1
        clip: true

        // Top CSD Header Bar
        Rectangle {
            id: headerBar
            width: parent.width
            height: 44
            color: "#1f1f26"
            anchors.top: parent.top

            // Window Dragging
            DragHandler {
                target: null
                onActiveChanged: if (active) root.startSystemMove()
            }

            // macOS Style Traffic Lights (shared component with hover glyphs)
            MacTrafficLights {
                targetWindow: root
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                z: 5
            }

            // Window Title
            Text {
                text: "Tinexus Terminal"
                color: "#d1d5db"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                font.family: "Inter"
                anchors.centerIn: parent
            }

            // Monospace Shell Badge
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: shellTagText.implicitWidth + 14
                height: 20
                radius: 6
                color: Qt.rgba(1, 1, 1, 0.06)
                border.color: Qt.rgba(1, 1, 1, 0.10)
                border.width: 1

                Text {
                    id: shellTagText
                    anchors.centerIn: parent
                    text: "TTY"
                    color: "#9ca3af"
                    font.family: "JetBrains Mono"
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }

            // Hairline Bottom Divider
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Qt.rgba(1, 1, 1, 0.08)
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
            color: Qt.rgba(30 / 255, 32 / 255, 42 / 255, 0.92)
            border.color: Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.45)
            border.width: 1
            opacity: root.shellExited ? 1.0 : 0.0
            visible: opacity > 0.01
            z: 20
            Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            Text {
                id: exitLabel
                anchors.centerIn: parent
                text: "Session exited"
                color: "#FCA5A5"
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
        }
    }
}
