// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// RestInTrayPopup.qml — Floating JellyFluid v1 Window-Switcher Popover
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
    readonly property int accIdx: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
    readonly property var acc: Theme.accent(isDark, accIdx)
    readonly property bool openState: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.isOpen : false
    readonly property bool reducedMotion: Theme.motion.reducedMotion ||
                                          (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)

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

        // Text and icons NEVER scale or distort; rigid Translate moves card + header together
        // while JellyFluid scales only its material layer (<= 6px inward < 13px padding).
        transform: Translate {
            y: popupGlass.openOffsetY
        }
        opacity: popupWin.openState ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: popupWin.reducedMotion ? 0 : 130; easing.type: Easing.OutCubic }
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
            id: popupGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: popupWin.openState
            openEdge: "bottom"
            elevation: 2
            darkMode: popupWin.isDark
            accentIndex: popupWin.accIdx
            cornerRadius: Theme.jelly.radiusPopup
            reducedMotion: popupWin.reducedMotion
            traceLabel: "RestInTrayPopup"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.jelly.pad
            spacing: Theme.jelly.spaceSm

            // Group Header: App Icon + Name + Minimized Count Badge
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                Layout.minimumHeight: 28
                Layout.maximumHeight: 28
                spacing: Theme.jelly.spaceSm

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
                        color: popupWin.pal.textPrimary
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
                spacing: Theme.jelly.spaceSm
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: (typeof trayPopup !== "undefined" && trayPopup) ? trayPopup.windows : []

                delegate: Rectangle {
                    id: winRow
                    width: windowsView.width
                    height: 40
                    radius: Theme.jelly.radiusRow
                    color: rowMouse.containsMouse || closeMouse.containsMouse || restoreMouse.containsMouse
                        ? popupWin.pal.hoverFill
                        : popupWin.pal.glassRowBg
                    border.color: (rowMouse.containsMouse || restoreMouse.containsMouse)
                        ? popupWin.acc.primary
                        : popupWin.pal.glassRowBorder
                    border.width: 1

                    // Press reacts ONLY on this row (0.97x0.88, 90ms in, ~600ms elastic release)
                    transform: Scale {
                        origin.x: winRow.width * 0.5
                        origin.y: winRow.height * 0.5
                        xScale: (!popupWin.reducedMotion && rowMouse.pressed) ? 0.97 : 1.0
                        yScale: (!popupWin.reducedMotion && rowMouse.pressed) ? 0.88 : 1.0
                        Behavior on xScale {
                            NumberAnimation {
                                duration: popupWin.reducedMotion ? 0 : (rowMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: rowMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                        Behavior on yScale {
                            NumberAnimation {
                                duration: popupWin.reducedMotion ? 0 : (rowMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: rowMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                    }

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
                        anchors.leftMargin: Theme.jelly.pad
                        anchors.rightMargin: Theme.jelly.spaceSm
                        spacing: Theme.jelly.spaceSm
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

                        // 1-Click Restore Chip (button press 0.92x0.86)
                        Rectangle {
                            id: restoreChip
                            Layout.preferredWidth: restoreLabel.implicitWidth + 13
                            Layout.preferredHeight: 22
                            radius: 7
                            color: restoreMouse.containsMouse ? popupWin.acc.primary : popupWin.acc.selected_tint
                            border.color: popupWin.acc.primary
                            border.width: 1

                            transform: Scale {
                                origin.x: restoreChip.width * 0.5
                                origin.y: restoreChip.height * 0.5
                                xScale: (!popupWin.reducedMotion && restoreMouse.pressed) ? 0.92 : 1.0
                                yScale: (!popupWin.reducedMotion && restoreMouse.pressed) ? 0.86 : 1.0
                                Behavior on xScale {
                                    NumberAnimation {
                                        duration: popupWin.reducedMotion ? 0 : (restoreMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                        easing.type: restoreMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                        easing.amplitude: 1.0
                                        easing.period: 0.42
                                    }
                                }
                                Behavior on yScale {
                                    NumberAnimation {
                                        duration: popupWin.reducedMotion ? 0 : (restoreMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                        easing.type: restoreMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                        easing.amplitude: 1.0
                                        easing.period: 0.42
                                    }
                                }
                            }

                            Text {
                                id: restoreLabel
                                anchors.centerIn: parent
                                text: "Restore"
                                color: restoreMouse.containsMouse ? popupWin.acc.btn_text : popupWin.pal.textPrimary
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

                        // Quick Close (×) (button press 0.92x0.86)
                        Rectangle {
                            id: closeChip
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: 11
                            color: closeMouse.containsMouse ? popupWin.pal.error : popupWin.pal.hoverFill

                            transform: Scale {
                                origin.x: closeChip.width * 0.5
                                origin.y: closeChip.height * 0.5
                                xScale: (!popupWin.reducedMotion && closeMouse.pressed) ? 0.92 : 1.0
                                yScale: (!popupWin.reducedMotion && closeMouse.pressed) ? 0.86 : 1.0
                                Behavior on xScale {
                                    NumberAnimation {
                                        duration: popupWin.reducedMotion ? 0 : (closeMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                        easing.type: closeMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                        easing.amplitude: 1.0
                                        easing.period: 0.42
                                    }
                                }
                                Behavior on yScale {
                                    NumberAnimation {
                                        duration: popupWin.reducedMotion ? 0 : (closeMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                        easing.type: closeMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                        easing.amplitude: 1.0
                                        easing.period: 0.42
                                    }
                                }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "\u00D7"
                                color: closeMouse.containsMouse ? "#FFFFFF" : popupWin.pal.glassTextSecondary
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
