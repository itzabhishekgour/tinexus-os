// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LogoMenuFlyout.qml — Tinexus Logo Menu Flyout with JellyFluid
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 236
    readonly property int cardHeight: menuCol.implicitHeight + Theme.jelly.pad * 2
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property bool storeAvailable: typeof bridge !== "undefined" && bridge.storeAvailable === true
    property int focusedIndex: -1
    readonly property var menuItems: {
        const items = [
            { label: "About Tinexus",      icon: "dialog-information-symbolic", shortcut: "",        action: "launch", arg: "tinexus-about",       dividerAfter: false },
            { label: "APT Update",         icon: "system-software-update-symbolic", shortcut: "",    action: "apt_update", arg: "",                dividerAfter: true },
            { label: root.isDark ? "Switch to Light Mode" : "Switch to Dark Mode",
              icon: root.isDark ? "weather-clear-symbolic" : "weather-clear-night-symbolic",
              shortcut: "", action: "toggle_dark", arg: "", dividerAfter: true },
            { label: "System Settings...", icon: "preferences-system-symbolic", shortcut: "",        action: "launch", arg: "tinexus-settings-ui", dividerAfter: false }
        ]
        if (root.storeAvailable) {
            items.push({ label: "App Store", icon: "system-software-install-symbolic", shortcut: "", action: "launch", arg: "tinexus-store", dividerAfter: false })
        }
        items.push(
            { label: "Activity Monitor",   icon: "utilities-system-monitor-symbolic", shortcut: "", action: "launch", arg: "tinexus-monitor",     dividerAfter: true },
            { label: "Lock Screen",        icon: "system-lock-screen-symbolic", shortcut: "Super+L", action: "launch", arg: "tinexus-lock",        dividerAfter: false },
            { label: "Log Out...",         icon: "system-log-out-symbolic",     shortcut: "",        action: "logout", arg: "",                    dividerAfter: false },
            { label: "Sleep",              icon: "weather-clear-night-symbolic", shortcut: "",       action: "sleep",  arg: "",                    dividerAfter: true },
            { label: "Restart...",         icon: "system-reboot-symbolic",      shortcut: "",        action: "reboot", arg: "",                    dividerAfter: false },
            { label: "Shut Down...",       icon: "system-shutdown-symbolic",    shortcut: "",        action: "power",  arg: "",                    dividerAfter: false }
        )
        return items
    }

    function activateItem(item) {
        if (typeof bridge === "undefined" || !item) return;
        if (item.action === "launch") {
            bridge.launchApp(item.arg);
            bridge.closeAllFlyouts();
        } else if (item.action === "apt_update") {
            bridge.requestAptUpdate();
        } else if (item.action === "toggle_dark") {
            bridge.toggleDarkMode();
        } else if (item.action === "sleep") {
            bridge.requestSleep();
        } else if (item.action === "logout") {
            bridge.requestLogout();
        } else if (item.action === "reboot") {
            bridge.requestReboot();
        } else if (item.action === "power") {
            bridge.requestShutdown();
        }
    }

    focus: true
    Component.onCompleted: forceActiveFocus()
    Keys.onPressed: function(event) {
        const cnt = root.menuItems.length;
        if (cnt <= 0) return;
        if (event.key === Qt.Key_Down) {
            root.focusedIndex = (root.focusedIndex < 0) ? 0 : (root.focusedIndex + 1) % cnt;
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            root.focusedIndex = (root.focusedIndex <= 0) ? cnt - 1 : root.focusedIndex - 1;
            event.accepted = true;
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (root.focusedIndex >= 0 && root.focusedIndex < cnt) {
                root.activateItem(root.menuItems[root.focusedIndex]);
                event.accepted = true;
            }
        } else if (event.key === Qt.Key_Escape) {
            if (typeof bridge !== "undefined") bridge.closeAllFlyouts();
            event.accepted = true;
        }
    }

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
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.logoMenuOpen
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "LogoMenuFlyout"
        }

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.jelly.pad
            spacing: 2

            Repeater {
                model: root.menuItems

                delegate: Column {
                    required property var modelData
                    required property int index
                    width: menuCol.width
                    spacing: 0

                    Rectangle {
                        width: parent.width
                        height: 30
                        radius: 10
                        color: rowMouse.pressed
                               ? root.pal.pressedFill
                               : ((rowMouse.containsMouse || root.focusedIndex === index) ? root.pal.hoverFill : "transparent")

                        Behavior on color {
                            ColorAnimation { duration: 80 }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 8

                            Image {
                                Layout.preferredWidth: 14
                                Layout.preferredHeight: 14
                                sourceSize.width: 28
                                sourceSize.height: 28
                                fillMode: Image.PreserveAspectFit
                                opacity: rowMouse.containsMouse ? 0.96 : 0.78
                                source: "image://icon/" + modelData.icon + "?color=" + encodeURIComponent(root.pal.textPrimary)
                            }

                            Text {
                                text: modelData.label
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: rowMouse.containsMouse ? Font.Medium : Font.Normal
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: modelData.shortcut.length > 0
                                text: modelData.shortcut
                                color: root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                            }
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: root.focusedIndex = index
                            onClicked: root.activateItem(modelData)
                        }
                    }

                    Item {
                        width: parent.width
                        height: 7
                        visible: modelData.dividerAfter

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            height: 1
                            color: root.pal.borderSubtle
                        }
                    }
                }
            }
        }
    }
}
