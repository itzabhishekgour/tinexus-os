// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ApplicationsFlyout.qml — Dropdown List of Installed Applications
// Unified JellyFluid popover styling matching CalendarFlyout & NotificationFlyout
// ============================================================================
import QtQuick
import QtQuick.Controls
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 248
    readonly property int cardHeight: Math.min(372, Math.max(88, 56 + (appList.count * 34)))
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        JellyFluid {
            id: bg
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 14
            blurAmount: 28
            fluidOpacity: root.isDark ? 0.82 : 0.84
            shadowEnabled: true
            topSpecularOpacity: root.isDark ? 0.14 : 0.45
        }

        Column {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            // Header
            Item {
                width: parent.width
                height: 22

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Applications"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    text: appList.count.toString() + " installed"
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Normal
                    visible: appList.count > 0
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: root.pal.borderSubtle
            }

            ListView {
                id: appList
                width: parent.width
                height: Math.max(24, parent.height - 39)
                clip: true
                spacing: 2
                model: typeof bridge !== "undefined" ? bridge.applicationsList : []

                ScrollBar.vertical: ScrollBar {
                    policy: appList.contentHeight > appList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                delegate: Rectangle {
                    width: appList.width
                    height: 32
                    radius: 7
                    color: itemMouse.pressed
                           ? root.pal.pressedFill
                           : (itemMouse.containsMouse ? root.pal.hoverFill : "transparent")

                    Behavior on color {
                        ColorAnimation { duration: 80 }
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 10

                        Image {
                            width: 18
                            height: 18
                            anchors.verticalCenter: parent.verticalCenter
                            fillMode: Image.PreserveAspectFit
                            sourceSize.width: 36
                            sourceSize.height: 36
                            source: "image://icon/" + ((modelData.icon && modelData.icon.length > 0)
                                    ? modelData.icon
                                    : "application-x-executable")
                        }

                        Text {
                            text: modelData.name
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: itemMouse.containsMouse ? Font.Medium : Font.Normal
                            elide: Text.ElideRight
                            width: parent.width - 30
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.launchApp(modelData.exec);
                                bridge.closeAllFlyouts();
                            }
                        }
                    }
                }
            }
        }
    }
}
