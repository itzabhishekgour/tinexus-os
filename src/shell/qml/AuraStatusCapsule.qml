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

    // One flat translucent pill (zero nested JellyFluid, zero inner pills).
    // Center emblem is pinned strictly to the pill/TopBar midpoint (x = width / 2)
    // with equal left/right wings so it never drifts as time or date length changes.
    Rectangle {
        id: capsulePill
        objectName: "auraStatusCapsule"
        readonly property int padX: 14
        readonly property int logoSize: 18
        readonly property int gap: Theme.jelly.spaceSm
        readonly property int timeW: Math.ceil(timeText.implicitWidth)
        readonly property int dateW: Math.ceil(dateText.implicitWidth)
        readonly property int wingW: Math.max(timeW, dateW)
        width: wingW * 2 + logoSize + gap * 2 + padX * 2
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

        // Center emblem trigger — strictly centered on TopBar midpoint
        Item {
            id: logoItem
            width: capsulePill.logoSize
            height: capsulePill.logoSize
            anchors.centerIn: parent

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
                id: logoMouse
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

        // Time trigger — right-aligned next to center emblem (tnum digits prevent jitter)
        Item {
            id: timeItem
            width: capsulePill.timeW
            height: 22
            anchors.right: logoItem.left
            anchors.rightMargin: capsulePill.gap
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

        // Date trigger — left-aligned next to center emblem
        Item {
            id: dateItem
            width: capsulePill.dateW
            height: 22
            anchors.left: logoItem.right
            anchors.leftMargin: capsulePill.gap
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
