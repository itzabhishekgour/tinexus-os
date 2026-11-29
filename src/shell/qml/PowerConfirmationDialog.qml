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
        fluidOpacity: 0.68
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10

        // Title
        Text {
            text: root.isDesktopPowerMenu ? "Power Options" : (root.isReboot ? "Restart Computer" : "Shut Down Computer")
            color: "#FFFFFF"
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
            color: Qt.rgba(1, 1, 1, 0.80)
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            Layout.alignment: Qt.AlignHCenter
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Qt.rgba(1, 1, 1, 0.09)
        }

        Item { Layout.fillHeight: true }

        // Desktop Alt+F4 Power Action Row (Shutdown / Restart / Sleep / Lock)
        RowLayout {
            visible: root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            Repeater {
                model: [
                    { label: "Shut Down", color: "#EF4444", hover: "#DC2626", act: "shutdown" },
                    { label: "Restart",   color: "#3B82F6", hover: "#2563EB", act: "reboot"   },
                    { label: "Sleep",     color: "#8B5CF6", hover: "#7C3AED", act: "sleep"    },
                    { label: "Lock",      color: "#1F2937", hover: "#374151", act: "lock"     }
                ]
                delegate: Rectangle {
                    width: 82
                    height: 32
                    radius: 8
                    color: pBtnMouse.containsMouse ? modelData.hover : modelData.color
                    border.color: Qt.rgba(1, 1, 1, 0.15)
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: "#FFFFFF"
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
                color: cancelDesktopMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.10)
                border.color: Qt.rgba(1, 1, 1, 0.15)
                border.width: 1
                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: "#FFFFFF"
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
                color: cancelMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.10)
                border.color: Qt.rgba(1, 1, 1, 0.15)
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: "#FFFFFF"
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
                color: confirmMouse.containsMouse ? (root.isReboot ? "#2563EB" : "#DC2626")
                                                  : (root.isReboot ? "#3B82F6" : "#EF4444")

                Text {
                    anchors.centerIn: parent
                    text: root.isReboot ? "Restart" : "Shut Down"
                    color: "#FFFFFF"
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
