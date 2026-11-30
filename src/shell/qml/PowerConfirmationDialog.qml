// ============================================================================
// PowerConfirmationDialog.qml — System Restart & Shutdown Confirmation Modal
// Ref: Design Doc §14.2
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property bool isDesktopPowerMenu: typeof bridge !== "undefined" && bridge.powerMenuOpen && !bridge.rebootConfirmationOpen && !bridge.shutdownConfirmationOpen
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    width: isDesktopPowerMenu ? 440 : 380
    height: isDesktopPowerMenu ? 196 : 180

    property bool isReboot: typeof bridge !== "undefined" && bridge.rebootConfirmationOpen
    property int countdown: 60

    Timer {
        id: countdownTimer
        interval: 1000
        repeat: true
        running: root.visible && !root.isDesktopPowerMenu
        onTriggered: {
            if (root.countdown > 1) {
                root.countdown -= 1;
            } else {
                countdownTimer.stop();
                if (root.isReboot) {
                    bridge.powerReboot();
                } else {
                    bridge.powerShutdown();
                }
            }
        }
    }

    onVisibleChanged: {
        if (visible && !isDesktopPowerMenu) {
            root.countdown = 60;
            countdownTimer.restart();
        } else {
            countdownTimer.stop();
        }
    }

    // Card background (LiquidGlass provides Dual-Kawase blur, specular rim, and MultiEffect shadows)
    LiquidGlass {
        anchors.fill: parent
        materialType: "popover"
        cornerRadius: 14
        fluidOpacity: root.isDark ? 0.82 : 0.84
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10

        // Title
        Text {
            text: root.isDesktopPowerMenu ? "Power Options" : (root.isReboot ? "Restart Computer" : "Shut Down Computer")
            color: root.pal.textPrimary
            font.pixelSize: 16
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        // Message
        Text {
            text: root.isDesktopPowerMenu
                ? "Choose an action for your Tinexus session:"
                : (root.isReboot
                    ? "Are you sure you want to restart now?\nSystem will automatically restart in " + root.countdown + " seconds."
                    : "Are you sure you want to shut down now?\nSystem will automatically power off in " + root.countdown + " seconds.")
            color: root.pal.textSecondary
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            Layout.alignment: Qt.AlignHCenter
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.pal.borderSubtle
        }

        Item { Layout.fillHeight: true }

        // Desktop Alt+F4 Power Action Row (Shutdown / Restart / Sleep / Lock)
        RowLayout {
            visible: root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            Repeater {
                model: [
                    { label: "Shut Down", color: "#DC2626", hover: "#B91C1C", textCol: "#FFFFFF", act: "shutdown" },
                    { label: "Restart",   color: root.acc.primary, hover: root.acc.hover, textCol: root.acc.btn_text, act: "reboot" },
                    { label: "Sleep",     color: "#7C3AED", hover: "#6D28D9", textCol: "#FFFFFF", act: "sleep"    },
                    { label: "Lock",      color: root.isDark ? "#33312D" : "#5E5C56", hover: root.isDark ? "#46433E" : "#3F3D38", textCol: "#F4F2ED", act: "lock" }
                ]
                delegate: Rectangle {
                    width: 82
                    height: 32
                    radius: 8
                    color: pBtnMouse.containsMouse ? modelData.hover : modelData.color
                    border.color: root.pal.borderSubtle
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: modelData.textCol
                        font.pixelSize: 12
                        font.bold: true
                    }

                    MouseArea {
                        id: pBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge === "undefined") return;
                            if (modelData.act === "shutdown") bridge.powerShutdown();
                            else if (modelData.act === "reboot") bridge.powerReboot();
                            else if (modelData.act === "sleep") bridge.powerSleep();
                            else if (modelData.act === "lock") bridge.powerLock();
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            Rectangle {
                width: 110
                height: 28
                radius: 7
                color: cancelDesktopMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                border.color: root.pal.borderHairline
                border.width: 1
                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: root.pal.textPrimary
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                MouseArea {
                    id: cancelDesktopMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (typeof bridge !== "undefined") bridge.closeAllFlyouts()
                }
            }
        }

        // Single-action Confirmation Buttons
        RowLayout {
            visible: !root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            spacing: 16

            // Cancel Button
            Rectangle {
                width: 110
                height: 32
                radius: 8
                color: cancelMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: root.pal.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: cancelMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.closeAllFlyouts();
                        }
                    }
                }
            }

            // Confirm Button
            Rectangle {
                width: 110
                height: 32
                radius: 8
                color: confirmMouse.containsMouse ? (root.isReboot ? root.acc.hover : "#B91C1C")
                                                  : (root.isReboot ? root.acc.primary : "#DC2626")

                Text {
                    anchors.centerIn: parent
                    text: root.isReboot ? "Restart" : "Shut Down"
                    color: root.isReboot ? root.acc.btn_text : "#FFFFFF"
                    font.pixelSize: 13
                    font.bold: true
                }

                MouseArea {
                    id: confirmMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            if (root.isReboot) {
                                bridge.powerReboot();
                            } else {
                                bridge.powerShutdown();
                            }
                        }
                    }
                }
            }
        }
    }
}
