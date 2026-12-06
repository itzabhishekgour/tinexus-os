// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AuraStatusCapsule.qml — Compact Top Bar Status Capsule for Tinexus Desktop
// Features: Tinexus Warm Frosted Glass (pal.glassTint + 1px borderHairline),
//           Time Pill + Emblem Trigger + Date Capsule. Clicking expands the
//           floating AuraStatusPopover card below the TopBar.
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    width: capsulePill.width
    height: capsulePill.height

    readonly property bool expanded: typeof bridge !== "undefined" && bridge.notchExpanded
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    JellyFluid {
        id: capsulePill
        objectName: "auraStatusCapsule"
        width: 274
        height: 28
        clip: true
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        materialType: "capsule"
        darkMode: root.isDark
        cornerRadius: 14
        fluidOpacity: root.isDark ? 0.80 : 0.88
        shadowEnabled: false

        // Time Capsule text (fixed tabular width prevents per-second layout jitter)
        TextMetrics {
            id: timeMetrics
            font: timeText.font
            text: "12:00:00 PM"
        }

        Rectangle {
            id: timeCapsule
            width: Math.max(96, Math.ceil(timeMetrics.advanceWidth) + 16)
            height: 20
            radius: 10
            color: (timeMouse.containsMouse || root.expanded)
                   ? root.pal.pressedFill : (root.isDark ? Qt.rgba(0, 0, 0, 0.25) : root.pal.hoverFill)
            border.color: root.expanded ? root.acc.primary : root.pal.borderHairline
            border.width: 1
            anchors.right: logoAvatar.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter

            Text {
                id: timeText
                anchors.centerIn: parent
                text: typeof bridge !== "undefined" ? bridge.currentTime : "12:00:00 PM"
                color: (timeMouse.containsMouse || root.expanded) ? root.acc.primary : root.pal.textPrimary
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
                        bridge.setNotchExpanded(!bridge.notchExpanded);
                    }
                }
            }
        }

        // Center Accent Emblem (triggers LiquidDrop Launcher directly below Aura capsule)
        Rectangle {
            id: logoAvatar
            width: 22
            height: 22
            radius: 11
            color: avatarMouse.pressed ? root.acc.pressed : (avatarMouse.containsMouse ? root.acc.hover : root.acc.primary)
            border.color: avatarMouse.containsMouse ? root.acc.focus_ring : root.pal.borderHairline
            border.width: 1
            anchors.centerIn: parent

            Image {
                anchors.centerIn: parent
                source: "image://icon/tinexus-logo"
                width: 14
                height: 14
                sourceSize: Qt.size(28, 28)
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            MouseArea {
                id: avatarMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.toggleLauncher();
                    }
                }
            }
        }

        // Date Capsule text (triggers calendar flyout on click)
        Rectangle {
            id: dateCapsule
            width: Math.ceil(dateText.implicitWidth) + 14
            height: 20
            radius: 10
            readonly property bool isOpen: typeof bridge !== "undefined" && bridge.calendarOpen
            color: (dateMouse.containsMouse || isOpen) ? root.pal.pressedFill : (root.isDark ? Qt.rgba(0, 0, 0, 0.25) : root.pal.hoverFill)
            border.color: root.pal.borderHairline
            border.width: 1
            anchors.left: logoAvatar.right
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter

            Text {
                id: dateText
                anchors.centerIn: parent
                text: typeof bridge !== "undefined" ? bridge.currentDate : "Mon, Sep 14"
                color: (dateMouse.containsMouse || dateCapsule.isOpen) ? root.acc.primary : root.pal.textPrimary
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
                        bridge.toggleCalendar();
                    }
                }
            }
        }
    }

    // Double-click background to toggle popover
    MouseArea {
        anchors.fill: capsulePill
        z: -1
        cursorShape: Qt.PointingHandCursor
        onDoubleClicked: {
            if (typeof bridge !== "undefined") {
                bridge.setNotchExpanded(!bridge.notchExpanded);
            }
        }
    }
}
