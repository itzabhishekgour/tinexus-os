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
    readonly property int shadowPad: 72
    readonly property int cardWidth: 248
    readonly property int chromeInCol: Theme.jelly.headerHeight + Theme.jelly.spaceSm * 2 + 1
    readonly property int chromeTotal: chromeInCol + Theme.jelly.pad * 2
    readonly property int cardHeight: Math.min(372, Math.max(chromeTotal + 32, chromeTotal + (appList.count * 34)))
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
        transform: Translate {
            y: bg.openOffsetY
        }

        JellyFluid {
            id: bg
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.appMenuOpen
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "ApplicationsFlyout"
        }

        Column {
            anchors.fill: parent
            anchors.margins: Theme.jelly.pad
            spacing: Theme.jelly.spaceSm

            // Header
            Item {
                width: parent.width
                height: Theme.jelly.headerHeight

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.jelly.headerInsetX
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Applications"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.headerTitlePx
                    font.bold: true
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.jelly.headerInsetX
                    anchors.verticalCenter: parent.verticalCenter
                    text: appList.count.toString() + " installed"
                    color: root.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.headerSubtitlePx
                    font.weight: Font.Medium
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
                height: Math.max(32, parent.height - root.chromeInCol)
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
                                bridge.launchAppWithId(modelData.exec, modelData.desktopId || "");
                                bridge.closeAllFlyouts();
                            }
                        }
                    }
                }
            }
        }
    }
}
