// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// NotificationFlyout.qml — Real org.freedesktop.Notifications Center Stack
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 360
    readonly property int notifCount: (typeof bridge !== "undefined" && bridge.notifications)
                                      ? bridge.notifications.length : 0
    readonly property int cardHeight: notifCount > 0 ? Math.min(358, 76 + (Math.min(4, notifCount) * 70)) : 178
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        JellyFluid {
            id: flyoutBg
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
            anchors.margins: 14
            spacing: 10

            // ── Header: Title + Badge Pill + Clear All ───────────────
            Item {
                id: headerRow
                width: parent.width
                height: 24

                Row {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Text {
                        text: "Notifications"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.weight: Font.Bold
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    // Count Badge Pill
                    Rectangle {
                        readonly property int count: root.notifCount
                        visible: count > 0
                        width: badgeText.implicitWidth + 12
                        height: 18
                        radius: 9
                        color: root.acc.selected_tint
                        border.color: root.acc.primary
                        anchors.verticalCenter: parent.verticalCenter

                        Text {
                            id: badgeText
                            anchors.centerIn: parent
                            text: parent.count + " New"
                            color: root.acc.primary
                            font.family: "Inter"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }
                }

                // "Clear All" Button
                Rectangle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: clearText.implicitWidth + 14
                    height: 24
                    radius: 6
                    color: clearMouse.pressed ? root.pal.pressedFill : (clearMouse.containsMouse ? root.pal.hoverFill : root.pal.borderSubtle)
                    visible: root.notifCount > 0

                    Text {
                        id: clearText
                        anchors.centerIn: parent
                        text: "Clear All"
                        color: clearMouse.containsMouse ? root.acc.primary : root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.clearNotifications();
                            }
                        }
                    }
                }
            }

            // ── Header Divider Line ──────────────────────────────────
            Rectangle {
                width: parent.width
                height: 1
                color: root.pal.borderSubtle
            }

            // ── Scrollable Notification Cards List ───────────────────
            ListView {
                id: cardsList
                width: parent.width
                height: Math.min(268, root.notifCount * 70)
                spacing: 6
                clip: true
                visible: root.notifCount > 0
                boundsBehavior: Flickable.StopAtBounds
                model: typeof bridge !== "undefined" ? bridge.notifications : []

                delegate: Rectangle {
                    id: cardItem
                    width: cardsList.width
                    height: 64
                    radius: 10
                    color: (cardMouse.containsMouse || dismissMouse.containsMouse)
                           ? root.pal.hoverFill
                           : root.pal.bgCard
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Behavior on color {
                        ColorAnimation { duration: 110 }
                    }

                    // IMPORTANT: Declare cardMouse BEFORE Row so child dismissMouse receives clicks cleanly!
                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        z: 2

                        // App Icon Badge (36x36)
                        Rectangle {
                            width: 36
                            height: 36
                            radius: 9
                            anchors.verticalCenter: parent.verticalCenter
                            color: root.acc.selected_tint
                            border.color: root.pal.borderSubtle

                            Image {
                                anchors.centerIn: parent
                                width: 20
                                height: 20
                                source: "image://icon/" + ((modelData.icon && modelData.icon.length > 0)
                                        ? modelData.icon
                                        : "dialog-information-symbolic") + "?color=" + encodeURIComponent(root.acc.primary)
                                fillMode: Image.PreserveAspectFit
                            }
                        }

                        // Content (Title, Timestamp, Message Body)
                        Column {
                            width: parent.width - 36 - 24 - 20
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3

                            Row {
                                width: parent.width
                                spacing: 6

                                Text {
                                    text: modelData.title || "Notification"
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    width: Math.min(implicitWidth, parent.width - 66)
                                }

                                Text {
                                    text: "• " + (modelData.time || "Just now")
                                    color: root.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }

                            Text {
                                text: modelData.message || ""
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Normal
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }

                        // Dismiss '×' Action Button
                        Rectangle {
                            width: 24
                            height: 24
                            radius: 12
                            anchors.verticalCenter: parent.verticalCenter
                            color: dismissMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                            opacity: (cardMouse.containsMouse || dismissMouse.containsMouse) ? 1.0 : 0.65
                            Behavior on opacity { NumberAnimation { duration: 100 } }

                            Image {
                                anchors.centerIn: parent
                                width: 10
                                height: 10
                                source: "image://icon/window-close-symbolic?color=" +
                                        encodeURIComponent(dismissMouse.containsMouse ? root.pal.textPrimary : root.pal.textSecondary)
                                fillMode: Image.PreserveAspectFit
                            }

                            MouseArea {
                                id: dismissMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && typeof bridge.dismissNotification === "function") {
                                        bridge.dismissNotification(index);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Empty State: When no notifications are active ─────────
            Item {
                width: parent.width
                height: 100
                visible: root.notifCount === 0

                Column {
                    anchors.centerIn: parent
                    spacing: 8

                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 28
                        height: 28
                        source: "image://icon/preferences-system-notifications-symbolic?color=" + encodeURIComponent(root.pal.textDisabled)
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "No New Notifications"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "You're all caught up."
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                    }
                }
            }
        }
    }
}
