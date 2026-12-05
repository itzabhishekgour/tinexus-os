// ============================================================================
// MonitorHeader.qml — Navigation Header Bar, Refresh & Window Controls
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
        color: appWin.pal.bgSidebar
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
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 10

        Row {
            spacing: 4
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                width: 24
                height: 24
                radius: 6
                color: backArea.pressed ? appWin.pal.pressedFill : (backArea.containsMouse ? appWin.pal.hoverFill : "transparent")
                border.color: appWin.pal.borderHairline
                border.width: 1
                opacity: appWin.historyIndex > 0 ? 1.0 : 0.35

                MonitorVectorIcon {
                    anchors.centerIn: parent
                    name: "back"
                    size: 13
                    color: appWin.pal.textPrimary
                }

                MouseArea {
                    id: backArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: appWin.historyIndex > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: appWin.goBack()
                }
            }

            Rectangle {
                width: 24
                height: 24
                radius: 6
                color: fwdArea.pressed ? appWin.pal.pressedFill : (fwdArea.containsMouse ? appWin.pal.hoverFill : "transparent")
                border.color: appWin.pal.borderHairline
                border.width: 1
                opacity: appWin.historyIndex < appWin.tabHistory.length - 1 ? 1.0 : 0.35

                MonitorVectorIcon {
                    anchors.centerIn: parent
                    name: "forward"
                    size: 13
                    color: appWin.pal.textPrimary
                }

                MouseArea {
                    id: fwdArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: appWin.historyIndex < appWin.tabHistory.length - 1 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: appWin.goForward()
                }
            }
        }

        Row {
            spacing: 6
            Layout.alignment: Qt.AlignVCenter

            Text {
                text: "Activity Monitor"
                color: appWin.pal.textSecondary
                font.pixelSize: 13
                font.weight: Font.Medium
                anchors.verticalCenter: parent.verticalCenter
            }
            MonitorVectorIcon {
                name: "chevron-right"
                size: 11
                color: appWin.pal.textDisabled
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: appWin.getTabTitle(appWin.activeTab)
                color: appWin.pal.textPrimary
                font.pixelSize: 14
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item { Layout.fillWidth: true }

        Row {
            spacing: 8
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                height: 24
                width: liveMetaRow.implicitWidth + 16
                radius: 12
                color: appWin.pal.bgCanvas
                border.color: appWin.pal.borderHairline
                border.width: 1
                anchors.verticalCenter: parent.verticalCenter

                Row {
                    id: liveMetaRow
                    anchors.centerIn: parent
                    spacing: 6

                    Rectangle {
                        width: 6
                        height: 6
                        radius: 3
                        color: appWin.pal.success
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        text: "CPU " + monitorBridge.cpuUsage.toFixed(0) + "%  ·  " + monitorBridge.cpuTemperatureStr
                        color: appWin.pal.textSecondary
                        font.pixelSize: 10
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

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
                    color: appWin.pal.textPrimary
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
