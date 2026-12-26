// SPDX-License-Identifier: GPL-2.0-or-later
// Click-through numbered display badge shown when user clicks "Identify" in Settings -> Displays
import QtQuick
import QtQuick.Window

Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: typeof bridge !== "undefined" && bridge.identifyVisible
    width: 240
    height: 180

    property int badgeNumber: 1
    property string connectorName: ""
    property bool isPrimary: false

    Rectangle {
        anchors.centerIn: parent
        width: 188
        height: 138
        radius: 18
        color: Qt.rgba(14/255, 18/255, 28/255, 0.90)
        border.color: win.isPrimary ? "#4E88EB" : Qt.rgba(1, 1, 1, 0.35)
        border.width: 2

        Column {
            anchors.centerIn: parent
            spacing: 4

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: String(win.badgeNumber)
                color: "#FFFFFF"
                font.pixelSize: 56
                font.weight: Font.Bold
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.connectorName + (win.isPrimary ? " · Primary" : "")
                color: "#CBD5E1"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
        }
    }
}
