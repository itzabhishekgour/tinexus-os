// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AuraStatusCapsule.qml — Single Flat Translucent Top Bar Status Pill
// No nested JellyFluid and no inner pills inside the pill (docs/JELLYFLUID.md).
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    width: capsulePill.width
    height: capsulePill.height

    readonly property bool expanded: typeof bridge !== "undefined" && bridge.notchExpanded
    readonly property bool calendarOpen: typeof bridge !== "undefined" && bridge.calendarOpen
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    TextMetrics {
        id: timeMetrics
        font: timeText.font
        text: "12:00:00 PM"
    }

    // One flat translucent pill (zero nested JellyFluid, zero inner pills)
    Rectangle {
        id: capsulePill
        objectName: "auraStatusCapsule"
        width: Math.max(220, Math.ceil(timeMetrics.advanceWidth) + Math.ceil(dateText.implicitWidth) + 21 + 13 * 2 + 8 * 2)
        height: 24
        radius: height * 0.5
        anchors.centerIn: parent
        color: (root.expanded || root.calendarOpen)
               ? (root.isDark ? Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.56) : root.pal.pressedFill)
               : (root.isDark
                  ? Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.46)
                  : root.pal.hoverFill)
        border.color: (root.expanded || root.calendarOpen) ? root.acc.primary : (root.isDark ? Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.16) : root.pal.borderHairline)
        border.width: 1

        Row {
            anchors.centerIn: parent
            spacing: Theme.jelly.spaceSm

            // Time trigger (plain text, no inner pill box)
            Item {
                width: Math.ceil(timeMetrics.advanceWidth)
                height: 22
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    id: timeText
                    anchors.centerIn: parent
                    text: typeof bridge !== "undefined" ? bridge.currentTime : "12:00:00 PM"
                    color: timeMouse.containsMouse ? root.acc.primary : root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.features: ({ "tnum": 1 })
                }

                MouseArea {
                    id: timeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.toggleCalendar()
                        }
                    }
                }
            }

            // Center emblem trigger (no outer circular pill box)
            Item {
                width: 18
                height: 18
                anchors.verticalCenter: parent.verticalCenter

                Image {
                    anchors.centerIn: parent
                    source: "image://icon/tinexus-logo"
                    width: 15
                    height: 15
                    sourceSize: Qt.size(30, 30)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.toggleLauncher()
                        }
                    }
                }
            }

            // Date trigger (plain text, no inner pill box)
            Item {
                width: Math.ceil(dateText.implicitWidth)
                height: 22
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    id: dateText
                    anchors.centerIn: parent
                    text: typeof bridge !== "undefined" ? bridge.currentDate : "Mon, Sep 14"
                    color: dateMouse.containsMouse ? root.acc.primary : root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: dateMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.toggleCalendar()
                        }
                    }
                }
            }
        }
    }
}
