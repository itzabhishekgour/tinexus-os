import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    property string pendingPowerAct: "" // "" | "sleep" | "reboot" | "shutdown"

    function confirmPowerAct() {
        var act = pendingPowerAct;
        pendingPowerAct = "";
        if (typeof bridge === "undefined") return;
        if (act === "sleep") bridge.sessionSuspend();
        else if (act === "reboot") bridge.sessionReboot();
        else if (act === "shutdown") bridge.sessionShutdown();
    }

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // ── Battery Status Card (Live UPower / sysfs) ─────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: 62

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12

                Image {
                    width: 28; height: 28
                    source: "image://tinexus/" + (bridge.hasBattery ? "battery-full-charged" : "ac-adapter")
                    sourceSize: Qt.size(28, 28)
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true

                    Text {
                        text: bridge.hasBattery
                              ? ("Battery Level: " + bridge.batteryPercent + "%")
                              : "External AC Power"
                        color: root.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: bridge.batteryState + (bridge.onBattery ? "  •  Running on battery" : "  •  Connected")
                        color: root.pal.textSecondary
                        font.pixelSize: 11
                    }
                }

                TinexusButton {
                    text: "Lock"
                    onClicked: bridge.sessionLock()
                }
                TinexusButton {
                    text: "Sleep"
                    onClicked: root.pendingPowerAct = "sleep"
                }
                TinexusButton {
                    text: "Restart"
                    onClicked: root.pendingPowerAct = "reboot"
                }
                TinexusButton {
                    text: "Shut Down"
                    destructive: true
                    onClicked: root.pendingPowerAct = "shutdown"
                }
            }
        }

        // Section Title: Power & Sleep
        Text {
            text: "POWER & SLEEP"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card 1: Power Controls ────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: powerCol.implicitHeight

            ColumnLayout {
                id: powerCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Energy Mode
                TinexusSettingRow {
                    title: "Energy Mode"
                    subtitle: "Optimize for battery life or high performance"
                    showSeparator: true

                    TinexusComboBox {
                        model: ["Power Saver", "Balanced", "Performance"]
                        currentIndex: bridge.powerProfileIndex
                        onActivated: (index) => bridge.setPowerProfileIndex(index)
                    }
                }

                // Row 1b: Battery Percentage Display in TopBar
                TinexusSettingRow {
                    title: "Battery Percentage Display"
                    subtitle: "Choose how battery level appears in the top bar"
                    showSeparator: true

                    TinexusComboBox {
                        model: ["Off", "Inside Battery", "Outside Battery"]
                        currentIndex: bridge.batteryPctMode
                        onActivated: (index) => bridge.setBatteryPctMode(index)
                    }
                }

                // Row 2: Display timeout inline slider
                Item {
                    Layout.fillWidth: true
                    height: 48

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Turn display off on battery when inactive"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: screenTimeoutSlider
                                width: 220
                                from: 1
                                to: 60
                                stepSize: 1
                                value: bridge.screenTimeoutMin
                                onMoved: (val) => bridge.setScreenTimeoutMin(Math.round(val))
                            }

                            Text {
                                width: 48
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(screenTimeoutSlider.value) + " min"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: root.pal.borderSubtle
                    }
                }

                // Row 3: System sleep inline slider
                Item {
                    Layout.fillWidth: true
                    height: 48

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Put computer to sleep when inactive"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: sleepSlider
                                width: 220
                                from: 5
                                to: 120
                                stepSize: 5
                                value: bridge.sleepAfterMin
                                onMoved: (val) => bridge.setSleepAfterMin(Math.round(val))
                            }

                            Text {
                                width: 48
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(sleepSlider.value) + " min"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        // Section Title: Lock Screen
        Text {
            text: "LOCK SCREEN & SECURITY"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card 2: Lock Screen ───────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: lockCol.implicitHeight

            ColumnLayout {
                id: lockCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Require password after display is turned off"
                    showSeparator: true

                    TinexusSwitch {
                        checked: bridge.lockOnSleep
                        onToggled: (val) => bridge.setLockOnSleep(val)
                    }
                }

                TinexusSettingRow {
                    title: "PAM User Authentication"
                    subtitle: "Verify lock screen unlock against local Linux credentials"
                    showSeparator: false

                    TinexusSwitch {
                        checked: bridge.pamAuth
                        onToggled: (val) => bridge.setPamAuth(val)
                    }
                }
            }
        }

        // Section Title: Clipboard
        Text {
            text: "CLIPBOARD HISTORY"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card 3: Clipboard ─────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: clipCol.implicitHeight

            ColumnLayout {
                id: clipCol
                anchors.fill: parent
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    height: 48

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Clipboard History Capacity"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: clipSlider
                                width: 220
                                from: 10
                                to: 200
                                stepSize: 10
                                value: bridge.clipboardHistorySize
                                onMoved: (val) => bridge.setClipboardHistorySize(Math.round(val))
                            }

                            Text {
                                width: 56
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(clipSlider.value) + " items"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: root.pal.borderSubtle
                    }
                }

                TinexusSettingRow {
                    title: "Clear All Clipboard History"
                    subtitle: bridge.clipboardHistoryCount + " cached item(s) persisted across app exit"
                    showSeparator: false

                    TinexusButton {
                        text: "Clear Now"
                        destructive: true
                        onClicked: bridge.clearClipboardHistory()
                    }
                }
            }
        }

        Item { height: 10 }
    }

    Popup {
        id: systemPowerConfirmPopup
        anchors.centerIn: Overlay.overlay
        width: 380
        height: 176
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        visible: root.pendingPowerAct.length > 0
        onClosed: root.pendingPowerAct = ""
        Overlay.modal: Rectangle {
            color: Qt.rgba(0, 0, 0, root.isDark ? 0.52 : 0.30)
        }
        background: Rectangle {
            radius: 14
            color: root.pal.bgCard
            border.color: root.pal.borderHairline
            border.width: 1
        }
        contentItem: ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.pendingPowerAct === "shutdown"
                      ? "Shut Down Computer"
                      : (root.pendingPowerAct === "reboot" ? "Restart Computer" : "Put Computer to Sleep")
                color: root.pal.textPrimary
                font.pixelSize: 16
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.pendingPowerAct === "shutdown"
                      ? "Are you sure you want to shut down your computer now?"
                      : (root.pendingPowerAct === "reboot"
                         ? "Are you sure you want to restart your computer now?"
                         : "Are you sure you want to suspend this computer to RAM now?")
                color: root.pal.textSecondary
                font.pixelSize: 12
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 12

                TinexusButton {
                    text: "Cancel"
                    onClicked: root.pendingPowerAct = ""
                }
                TinexusButton {
                    text: root.pendingPowerAct === "shutdown"
                          ? "Shut Down"
                          : (root.pendingPowerAct === "reboot" ? "Restart" : "Sleep")
                    destructive: root.pendingPowerAct === "shutdown"
                    primary: root.pendingPowerAct !== "shutdown"
                    onClicked: root.confirmPowerAct()
                }
            }
        }
    }
}
