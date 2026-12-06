// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorHeader.qml — Clean View Title, Subtitle, Refresh & Window Controls
// ============================================================================
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Item {
    id: headerRoot
    required property var appWin

    Layout.fillWidth: true
    Layout.preferredHeight: 46
    z: 10

    Rectangle {
        anchors.fill: parent
        color: appWin.pal.bgCanvas
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: appWin.pal.borderHairline
    }

    MouseArea {
        anchors.fill: parent
        onPressed: appWin.startSystemMove()
        onDoubleClicked: {
            if (appWin.visibility === Window.Maximized) {
                appWin.showNormal()
            } else {
                appWin.showMaximized()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 18
        anchors.rightMargin: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Text {
                text: appWin.getHeaderTitle()
                color: appWin.pal.textPrimary
                font.pixelSize: 15
                font.weight: Font.Bold
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                visible: text !== ""
                text: appWin.getHeaderSubtitle()
                color: appWin.pal.textSecondary
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Row {
            spacing: 10
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                width: 26
                height: 26
                radius: 6
                color: refreshMa.pressed ? appWin.pal.pressedFill : (refreshMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                anchors.verticalCenter: parent.verticalCenter

                MonitorVectorIcon {
                    anchors.centerIn: parent
                    name: "refresh"
                    size: 14
                    color: appWin.pal.textSecondary
                }

                MouseArea {
                    id: refreshMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: monitorBridge.refresh()
                }
            }

            WindowControls {
                targetWindow: appWin
                isDark: appWin.isDark
                accentIndex: (typeof monitorBridge !== "undefined") ? monitorBridge.accentIndex : 0
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
