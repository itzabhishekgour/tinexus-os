// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DockContextMenu.qml — Tinexus Dock: JellyFluid Context Menu Overlay
// Slice 3: Right-Click / Control-Click Menu on LayerOverlay
// Ref: Architecture Blueprint §1.1, Decision B, docs/05_UI_UX_GUIDELINES.md
// ============================================================================
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    width:  typeof menuPopup !== "undefined" ? menuPopup.screenWidth  : (Screen.width > 0 ? Screen.width : 1920)
    height: typeof menuPopup !== "undefined" ? menuPopup.screenHeight : (Screen.height > 0 ? Screen.height : 1080)
    color:  "transparent"
    flags:  Qt.Popup | Qt.FramelessWindowHint
    visible: menuCard.opacity > 0.01 || (typeof menuPopup !== "undefined" && menuPopup.isOpen)

    // Update screen geometry if resized
    onWidthChanged:  if (typeof menuPopup !== "undefined") menuPopup.updateScreenGeometry(width, height)
    onHeightChanged: if (typeof menuPopup !== "undefined") menuPopup.updateScreenGeometry(width, height)

    // Keyboard dismiss on Escape
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (typeof menuPopup !== "undefined") menuPopup.hideMenu()
        }
    }

    // ────────────────────────────────────────────────────────────────────────
    // 1. Outside-click dismiss catcher covering entire screen
    // ────────────────────────────────────────────────────────────────────────
    MouseArea {
        id: dismissArea
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onPressed: {
            if (typeof menuPopup !== "undefined") menuPopup.hideMenu()
        }
    }

    // ────────────────────────────────────────────────────────────────────────
    // 2. JellyFluid Context Menu Card
    // ────────────────────────────────────────────────────────────────────────
    Item {
        id: menuCard
        z: 10

        readonly property real cardX: typeof menuPopup !== "undefined" ? menuPopup.menuX : 100.0
        readonly property real cardY: typeof menuPopup !== "undefined" ? menuPopup.menuY : 100.0
        readonly property real cardW: typeof menuPopup !== "undefined" ? menuPopup.menuWidth : 220.0
        readonly property real cardH: contentCol.implicitHeight + 16.0

        x: cardX
        y: cardY
        width: cardW
        height: cardH

        // Prevent outside-click dismiss when clicking inside the card
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: {}
        }

        // Bloom entry / crisp exit animation
        readonly property bool openActive: typeof menuPopup !== "undefined" && menuPopup.isOpen
        transformOrigin: Item.Bottom
        scale: openActive ? 1.0 : 0.94
        opacity: openActive ? 1.0 : 0.0

        Behavior on scale {
            NumberAnimation {
                duration: menuCard.openActive ? 140 : 115
                easing.type: menuCard.openActive ? Easing.OutCubic : Easing.InCubic
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: menuCard.openActive ? 120 : 110
                easing.type: menuCard.openActive ? Easing.OutCubic : Easing.InCubic
            }
        }

        // ── Drop Shadows ────────────────────────────────────────────────────
        Rectangle {
            x: -4; y: 6
            width: parent.width + 8
            height: parent.height
            radius: 16
            color: Qt.rgba(0.0, 0.0, 0.0, 0.32)
        }
        Rectangle {
            x: -2; y: 3
            width: parent.width + 4
            height: parent.height
            radius: 15
            color: Qt.rgba(0.0, 0.0, 0.0, 0.20)
        }

        // ── JellyFluid Card Body ────────────────────────────────────────────
        Rectangle {
            id: cardBg
            anchors.fill: parent
            radius: 14
            clip: false
            color: rootWindow.pal.glassTint

            // Outer glass border
            border.color: rootWindow.pal.borderHairline
            border.width: 1
        }

        // Top specular highlight rim
        Rectangle {
            x: 1; y: 1
            width: parent.width - 2
            height: 36
            radius: 13
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: Qt.rgba(1.0, 1.0, 1.0, rootWindow.isDark ? 0.10 : 0.40) }
                GradientStop { position: 1.0; color: Qt.rgba(1.0, 1.0, 1.0, 0.00) }
            }
        }

        // Inner bottom edge glow
        Rectangle {
            x: 2
            y: parent.height - 3
            width: parent.width - 4
            height: 3
            radius: 2
            color: rootWindow.pal.borderSubtle
        }

        // ── Content Column ──────────────────────────────────────────────────
        Column {
            id: contentCol
            x: 6
            y: 8
            width: parent.width - 12
            spacing: 2

            // ── Section 1: Header (App Name & Status) ───────────────────────
            Item {
                width: parent.width
                height: 32

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    Item {
                        width: 16; height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            anchors.centerIn: parent
                            width: 8; height: 8
                            radius: 4
                            color: {
                                if (typeof menuPopup === "undefined") return rootWindow.pal.textSecondary
                                if (menuPopup.isActive) return rootWindow.pal.success
                                if (menuPopup.isRunning) return rootWindow.acc.primary
                                return rootWindow.pal.textSecondary
                            }
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: typeof menuPopup !== "undefined" ? menuPopup.targetDisplayName : ""
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        font.family: "Inter"
                        elide: Text.ElideRight
                        width: parent.width - 28
                    }
                }
            }

            // Divider
            Rectangle {
                width: parent.width - 8
                x: 4
                height: 1
                color: rootWindow.pal.borderSubtle
            }

            // ── Section 2: Windows List (if multiple windows running) ────────
            Repeater {
                model: (typeof menuPopup !== "undefined" && menuPopup.isRunning) ? menuPopup.windowsList : []
                delegate: Item {
                    width: contentCol.width
                    height: 28

                    Rectangle {
                        id: winRowBg
                        anchors.fill: parent
                        radius: 6
                        color: winHover.containsMouse ? rootWindow.acc.primary : "transparent"
                    }

                    MouseArea {
                        id: winHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof menuPopup !== "undefined") {
                                menuPopup.triggerAction("activate_window", { handle: modelData.handle })
                            }
                        }
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.isActivated ? "●" : "○"
                            color: winHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textSecondary
                            font.pixelSize: 10
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title
                            color: winHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                            font.pixelSize: 12
                            font.family: "Inter"
                            elide: Text.ElideRight
                            width: parent.width - 24
                        }
                    }
                }
            }

            // Show All Windows / Hide (if running)
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: showAllHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: showAllHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("show_all")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Show All Windows"
                    color: showAllHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: hideHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: hideHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("hide_all")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Hide"
                    color: hideHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            // Divider after windows
            Rectangle {
                width: parent.width - 8
                x: 4
                height: 1
                color: rootWindow.pal.borderSubtle
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning
            }

            // ── Section 3: Open (if not running and not trash) ───────────────
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && !menuPopup.isRunning && menuPopup.targetKind !== 6

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: openHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: openHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("open")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Open")
                    color: openHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    font.family: "Inter"
                }
            }

            // ── New Window (only when declared in .desktop Actions) ──────────
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.hasNewWindowAction && menuPopup.targetKind !== 6

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: newWinHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: newWinHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("new_window")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("New Window")
                    color: newWinHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    font.family: "Inter"
                }
            }

            // ── Section 4: Keep in Dock toggle ──────────────────────────────
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.targetKind !== 6 && menuPopup.targetKind !== 3

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: keepHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: keepHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("toggle_keep_in_dock")
                    }
                }
                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Keep in Dock"
                        color: keepHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                        font.pixelSize: 12
                        font.family: "Inter"
                        width: parent.width - 20
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (typeof menuPopup !== "undefined" && menuPopup.isPinned) ? "✓" : ""
                        color: keepHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }
            }

            // Remove from Dock (if pinned and not running)
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.isPinned && !menuPopup.isRunning && menuPopup.targetKind !== 6

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: removeHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: removeHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("remove_from_dock")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Remove from Dock"
                    color: removeHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            // ── Section 5: Trash Specific Actions ───────────────────────────
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.targetKind === 6

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: openTrashHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: openTrashHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("open_trash")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Open Trash"
                    color: openTrashHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.targetKind === 6

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: emptyTrashHover.containsMouse ? rootWindow.pal.error : "transparent"
                }
                MouseArea {
                    id: emptyTrashHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("empty_trash")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Empty Trash"
                    color: emptyTrashHover.containsMouse ? "#FFFFFF" : rootWindow.pal.error
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            // Divider before Quit
            Rectangle {
                width: parent.width - 8
                x: 4
                height: 1
                color: rootWindow.pal.borderSubtle
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning
            }

            // ── Section 6: Quit / Force Quit (if running) ───────────────────
            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: quitHover.containsMouse ? rootWindow.pal.error : "transparent"
                }
                MouseArea {
                    id: quitHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("quit")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Quit"
                    color: quitHover.containsMouse ? "#FFFFFF" : rootWindow.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            Item {
                width: contentCol.width
                height: 28
                visible: typeof menuPopup !== "undefined" && menuPopup.isRunning

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: forceQuitHover.containsMouse ? rootWindow.pal.error : "transparent"
                }
                MouseArea {
                    id: forceQuitHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("force_quit")
                    }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Force Quit"
                    color: forceQuitHover.containsMouse ? "#FFFFFF" : rootWindow.pal.error
                    font.pixelSize: 12
                    font.family: "Inter"
                }
            }

            // ── Section 7: Dock Preferences / Auto-Hide ─────────────────────
            Rectangle {
                width: parent.width - 8
                x: 4
                height: 1
                color: rootWindow.pal.borderSubtle
            }

            Item {
                width: contentCol.width
                height: 28

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: autoHideHover.containsMouse ? rootWindow.acc.primary : "transparent"
                }
                MouseArea {
                    id: autoHideHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof menuPopup !== "undefined") menuPopup.triggerAction("toggle_autohide")
                    }
                }
                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (typeof bridge !== "undefined" && bridge.autoHideEnabled) ? "Turn Off Auto-Hide" : "Turn On Auto-Hide"
                        color: autoHideHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                        font.pixelSize: 12
                        font.family: "Inter"
                        width: parent.width - 24
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (typeof bridge !== "undefined" && bridge.autoHideEnabled) ? "✓" : ""
                        color: autoHideHover.containsMouse ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }
            }
        }
    }
}
