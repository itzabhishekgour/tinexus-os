// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorContextMenu.qml — Process Context Menu (Theme.qml + MonitorVectorIcon)
// ============================================================================
import QtQuick
import QtQuick.Layouts

Item {
    id: ctxRoot
    required property var appWin
    anchors.fill: parent
    z: 60
    visible: appWin.contextMenuVisible

    property real menuX: appWin.contextMenuX
    property real menuY: appWin.contextMenuY

    component MenuActionRow: Rectangle {
        id: rowBox
        property string iconName: ""
        property string label: ""
        property color fgColor: appWin.pal.textPrimary
        property color hoverBg: appWin.accentColor
        property color hoverFg: appWin.accentBtnText
        property bool rowEnabled: true
        signal triggered()

        width: parent ? parent.width : 204
        height: 28
        radius: 6
        color: (rowEnabled && rowMouse.containsMouse) ? hoverBg : "transparent"
        opacity: rowEnabled ? 1.0 : 0.42

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            MonitorVectorIcon {
                name: rowBox.iconName
                size: 13
                color: (rowBox.rowEnabled && rowMouse.containsMouse) ? rowBox.hoverFg : rowBox.fgColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: rowBox.label
                color: (rowBox.rowEnabled && rowMouse.containsMouse) ? rowBox.hoverFg : rowBox.fgColor
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.alignment: Qt.AlignVCenter
            }
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            enabled: rowBox.rowEnabled
            hoverEnabled: true
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: rowBox.triggered()
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: appWin.contextMenuVisible = false
    }

    Rectangle {
        id: menuBox
        width: 216
        height: menuCol.implicitHeight + 12
        x: Math.max(8, Math.min(ctxRoot.width - width - 8, ctxRoot.menuX))
        y: Math.max(8, Math.min(ctxRoot.height - height - 8, ctxRoot.menuY))
        radius: 9
        color: appWin.pal.bgCard
        border.color: appWin.pal.borderHairline
        border.width: 1

        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 2

            MenuActionRow {
                iconName: "inspect"
                label: "Inspect Process..."
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.inspectProcess(appWin.contextPid)
                }
            }

            MenuActionRow {
                iconName: appWin.contextState === "Stopped" ? "resume" : "pause"
                label: appWin.contextState === "Stopped" ? "Resume (SIGCONT)" : "Suspend (SIGSTOP)"
                rowEnabled: !appWin.contextProtected
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.selectProcess(appWin.contextPid)
                    if (appWin.contextState === "Stopped") {
                        monitorBridge.resumeSelectedProcess()
                    } else {
                        monitorBridge.suspendSelectedProcess()
                    }
                }
            }

            MenuActionRow {
                iconName: "copy"
                label: "Copy PID"
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.copyText(String(appWin.contextPid))
                }
            }

            MenuActionRow {
                iconName: "copy"
                label: "Copy Command"
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.copyText(appWin.contextCmdline || appWin.contextName)
                }
            }

            Rectangle {
                width: parent.width - 8
                height: 1
                anchors.horizontalCenter: parent.horizontalCenter
                color: appWin.pal.borderSubtle
            }

            MenuActionRow {
                iconName: "quit"
                label: "Quit Process (SIGTERM)"
                rowEnabled: !appWin.contextProtected
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.selectProcess(appWin.contextPid)
                    monitorBridge.openKillDialog(false)
                }
            }

            MenuActionRow {
                iconName: "force-quit"
                label: "Force Quit (SIGKILL)"
                fgColor: appWin.pal.error
                hoverBg: appWin.pal.error
                hoverFg: "#FFFFFF"
                rowEnabled: !appWin.contextProtected
                onTriggered: {
                    appWin.contextMenuVisible = false
                    monitorBridge.selectProcess(appWin.contextPid)
                    monitorBridge.openKillDialog(true)
                }
            }
        }
    }
}
