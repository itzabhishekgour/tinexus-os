// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// RestInTrayPopup.qml — Floating JellyFluid Window-Switcher Popover
// Opens right above a grouped RestInTray app icon when multiple minimized
// instances exist, listing each window with 1-click Restore and quick Close (×).
// ============================================================================
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: popupWin
    objectName: "restInTrayPopupWindow"

    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)
    readonly property bool openState: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.isOpen : false

    visible: openState || cardFrame.opacity > 0.01
    width: Screen.desktopAvailableWidth > 0 ? Screen.desktopAvailableWidth : 1920
    height: Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight : 1080
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    Item {
        id: cardFrame
        x: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.popupX : 400
        y: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.popupY : 400
        width: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.popupWidth : 288
        height: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.popupHeight : 144

        scale: popupWin.openState ? 1.0 : 0.94
        opacity: popupWin.openState ? 1.0 : 0.0
        transformOrigin: Item.Bottom

        Behavior on scale {
            SpringAnimation { spring: 6.4; damping: 0.86; epsilon: 0.002 }
        }
        Behavior on opacity {
            NumberAnimation { duration: 130; easing.type: Easing.OutCubic }
        }

        // Hover tracking across entire popover + 14px bottom bridge
        HoverHandler {
            onHoveredChanged: {
                if (typeof trayPopup !== "undefined" && trayPopup) {
                    trayPopup.setPopupHovered(hovered)
                }
            }
        }

        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            darkMode: popupWin.isDark
            cornerRadius: 16
            fluidOpacity: popupWin.isDark ? 0.86 : 0.90
            shadowEnabled: true
            topSpecularOpacity: popupWin.isDark ? 0.16 : 0.42
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 6

            // Group Header: App Icon + Name + Minimized Count Badge
            RowLayout {
                Layout.fillWidth: true
                height: 28
                spacing: 8

                Item {
                    width: 20
                    height: 20

                    Image {
                        id: hdrIcon
                        anchors.fill: parent
                        source: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.iconUrl : ""
                        sourceSize.width: 40
                        sourceSize.height: 40
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        visible: source.toString().length > 0 && status === Image.Ready
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: 6
                        visible: !hdrIcon.visible
                        color: popupWin.acc.selected_tint
                        border.color: popupWin.pal.borderHairline

                        Text {
                            anchors.centerIn: parent
                            text: ((typeof trayPopup !== "undefined" && trayPopup && trayPopup.appName.length > 0)
                                   ? trayPopup.appName.substring(0, 1).toUpperCase()
                                   : "A")
                            color: popupWin.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.Bold
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.appName : ""
                    color: popupWin.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Rectangle {
                    Layout.preferredWidth: countTxt.implicitWidth + 12
                    Layout.preferredHeight: 20
                    radius: 10
                    color: popupWin.acc.selected_tint
                    border.color: popupWin.acc.primary
                    border.width: 1

                    Text {
                        id: countTxt
                        anchors.centerIn: parent
                        text: ((typeof trayPopup !== "undefined" && trayPopup && trayPopup.windows)
                               ? trayPopup.windows.length
                               : 0) + " minimized"
                        color: popupWin.acc.primary
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: popupWin.pal.borderSubtle
            }

            // Window List
            ListView {
                id: windowsView
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.windows : []

                delegate: Rectangle {
                    id: winRow
                    width: windowsView.width
                    height: 40
                    radius: 10
                    color: rowMouse.containsMouse || closeMouse.containsMouse || restoreMouse.containsMouse
                        ? popupWin.pal.hoverFill
                        : popupWin.pal.bgCard
                    border.color: (rowMouse.containsMouse || restoreMouse.containsMouse)
                        ? popupWin.acc.primary
                        : popupWin.pal.borderHairline
                    border.width: 1

                    Behavior on color { ColorAnimation { duration: 100 } }
                    Behavior on border.color { ColorAnimation { duration: 100 } }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined" && bridge && modelData && modelData.handleId) {
                                bridge.restoreMinimizedByHandle(modelData.handleId)
                            }
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8
                        z: 2

                        Text {
                            Layout.fillWidth: true
                            text: (modelData && modelData.title) ? modelData.title : "Window"
                            color: popupWin.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        // 1-Click Restore Chip
                        Rectangle {
                            Layout.preferredWidth: restoreLabel.implicitWidth + 12
                            Layout.preferredHeight: 22
                            radius: 7
                            color: restoreMouse.containsMouse ? popupWin.acc.primary : popupWin.acc.selected_tint

                            Text {
                                id: restoreLabel
                                anchors.centerIn: parent
                                text: "Restore"
                                color: restoreMouse.containsMouse ? popupWin.acc.btn_text : popupWin.acc.primary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: restoreMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge && modelData && modelData.handleId) {
                                        bridge.restoreMinimizedByHandle(modelData.handleId)
                                    }
                                }
                            }
                        }

                        // Quick Close (×)
                        Rectangle {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: 11
                            color: closeMouse.containsMouse ? popupWin.pal.error : popupWin.pal.hoverFill

                            Text {
                                anchors.centerIn: parent
                                text: "\u00D7"
                                color: closeMouse.containsMouse ? "#FFFFFF" : popupWin.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: Font.Bold
                            }

                            MouseArea {
                                id: closeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge && modelData && modelData.handleId) {
                                        bridge.closeMinimizedByHandle(modelData.handleId)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
