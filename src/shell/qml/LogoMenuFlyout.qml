// ============================================================================
// LogoMenuFlyout.qml — Apple-style Logo Menu Flyout with LiquidGlass
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 232
    readonly property int cardHeight: menuCol.implicitHeight + 14

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        LiquidGlass {
            id: bg
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 14
            blurAmount: 28
            fluidOpacity: 0.68
            shadowEnabled: true
            topSpecularOpacity: 0.14
        }

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 7
            spacing: 2

            Repeater {
                model: [
                    { label: "About Tinexus",      icon: "dialog-information-symbolic", shortcut: "",        action: "launch", arg: "tinexus-about",       dividerAfter: false },
                    { label: "APT Update",         icon: "system-software-update-symbolic", shortcut: "",    action: "apt_update", arg: "",                dividerAfter: true },
                    { label: "System Settings...", icon: "preferences-system-symbolic", shortcut: "",        action: "launch", arg: "tinexus-settings-ui", dividerAfter: false },
                    { label: "App Store",          icon: "system-software-install-symbolic", shortcut: "",   action: "launch", arg: "tinexus-store",       dividerAfter: false },
                    { label: "Activity Monitor",   icon: "utilities-system-monitor-symbolic", shortcut: "", action: "launch", arg: "tinexus-monitor",     dividerAfter: true },
                    { label: "Lock Screen",        icon: "system-lock-screen-symbolic", shortcut: "Super+L", action: "launch", arg: "tinexus-lock",        dividerAfter: false },
                    { label: "Sleep",              icon: "weather-clear-night-symbolic", shortcut: "",       action: "sleep",  arg: "",                    dividerAfter: true },
                    { label: "Restart...",         icon: "system-reboot-symbolic",      shortcut: "",        action: "reboot", arg: "",                    dividerAfter: false },
                    { label: "Shut Down...",       icon: "system-shutdown-symbolic",    shortcut: "",        action: "power",  arg: "",                    dividerAfter: false }
                ]

                delegate: Column {
                    width: menuCol.width
                    spacing: 0

                    Rectangle {
                        width: parent.width
                        height: 30
                        radius: 7
                        color: rowMouse.pressed
                               ? Qt.rgba(1, 1, 1, 0.18)
                               : (rowMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : "transparent")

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
                                opacity: rowMouse.containsMouse ? 0.95 : 0.72
                                source: "image://icon/" + modelData.icon + "?color=#FFFFFF"
                            }

                            Text {
                                text: modelData.label
                                color: "#FFFFFF"
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: rowMouse.containsMouse ? Font.Medium : Font.Normal
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: modelData.shortcut.length > 0
                                text: modelData.shortcut
                                color: Qt.rgba(1, 1, 1, 0.42)
                                font.family: "Inter"
                                font.pixelSize: 11
                            }
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge === "undefined") return;
                                if (modelData.action === "launch") {
                                    bridge.launchApp(modelData.arg);
                                    bridge.closeAllFlyouts();
                                } else if (modelData.action === "apt_update") {
                                    bridge.requestAptUpdate();
                                } else if (modelData.action === "sleep") {
                                    bridge.powerSleep();
                                    bridge.closeAllFlyouts();
                                } else if (modelData.action === "reboot") {
                                    bridge.requestReboot();
                                } else if (modelData.action === "power") {
                                    bridge.requestShutdown();
                                }
                            }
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
                            color: Qt.rgba(1, 1, 1, 0.09)
                        }
                    }
                }
            }
        }
    }
}
