// SPDX-License-Identifier: GPL-2.0-or-later
// Lightweight TopBar for secondary outputs (primary screen hosts full TopBar + flyouts + notifications)
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    height: 32
    width: Screen.width > 0 ? Screen.width : 1280

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    Rectangle {
        anchors.fill: parent
        color: win.isDark ? Qt.rgba(20/255, 22/255, 28/255, 0.88) : Qt.rgba(246/255, 247/255, 250/255, 0.90)

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: win.pal.borderHairline
        }

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Rectangle {
                height: 22
                width: appsLbl.implicitWidth + 16
                radius: 11
                color: appsMouse.containsMouse ? win.pal.hoverFill : "transparent"
                border.color: (typeof bridge !== "undefined" && bridge.appGridOpen) ? win.acc.primary : "transparent"
                border.width: 1

                Text {
                    id: appsLbl
                    anchors.centerIn: parent
                    text: "Apps"
                    color: win.pal.textPrimary
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: appsMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined" && typeof bridge.toggleAppGrid === "function") {
                            bridge.toggleAppGrid();
                        }
                    }
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: (typeof bridge !== "undefined" && bridge.activeAppName) ? bridge.activeAppName : ""
                color: win.pal.textSecondary
                font.pixelSize: 12
                elide: Text.ElideRight
                maximumLineCount: 1
                width: Math.max(0, Math.min(implicitWidth, win.width * 0.5 - 140))
            }
        }

        Text {
            anchors.centerIn: parent
            text: (typeof bridge !== "undefined") ? bridge.currentTime : ""
            color: win.pal.textPrimary
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }

        Text {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: (typeof bridge !== "undefined") ? bridge.currentDate : ""
            color: win.pal.textSecondary
            font.pixelSize: 11
        }
    }
}
