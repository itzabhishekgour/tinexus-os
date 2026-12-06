// SPDX-License-Identifier: GPL-2.0-or-later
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

    readonly property bool curHasBattery: (typeof bridge !== "undefined") ? bridge.hasBattery : false
    readonly property int curBatPct: (typeof bridge !== "undefined") ? bridge.batteryPercent : 100
    readonly property string curBatState: (typeof bridge !== "undefined" && bridge.batteryState) ? bridge.batteryState : "AC Power"
    readonly property bool curOnBattery: (typeof bridge !== "undefined") ? bridge.onBattery : false
    readonly property int curProfileIdx: (typeof bridge !== "undefined") ? bridge.powerProfileIndex : 1
    readonly property int curPctMode: (typeof bridge !== "undefined") ? bridge.batteryPctMode : 2
    readonly property int curScreenTimeout: (typeof bridge !== "undefined") ? bridge.screenTimeoutMin : 15
    readonly property int curSleepAfter: (typeof bridge !== "undefined") ? bridge.sleepAfterMin : 30
    readonly property bool curLockOnSleep: (typeof bridge !== "undefined") ? bridge.lockOnSleep : true
    readonly property int curClipSize: (typeof bridge !== "undefined") ? bridge.clipboardHistorySize : 50
    readonly property int curClipCount: (typeof bridge !== "undefined") ? bridge.clipboardHistoryCount : 0

    readonly property bool isCharging: curBatState.toLowerCase().indexOf("charging") >= 0 && !curOnBattery
    readonly property string batteryIconName: {
        if (!curHasBattery) return "ac-adapter"
        if (isCharging) return "battery-charging"
        if (curBatPct < 15) return "battery-caution"
        if (curBatPct < 25) return "battery-level-20"
        if (curBatPct < 45) return "battery-level-40"
        if (curBatPct < 65) return "battery-level-60"
        if (curBatPct < 85) return "battery-level-80"
        return "battery-level-100"
    }
    readonly property color batteryTint: {
        if (!curHasBattery) return acc.primary
        if (isCharging) return pal.success
        if (curBatPct < 20) return pal.error
        return acc.primary
    }
    readonly property string profileIconName: curProfileIdx === 0
                                              ? "power-profile-power-saver"
                                              : (curProfileIdx === 2 ? "power-profile-performance" : "power-profile-balanced")

    property string pendingPowerAct: "" // "" | "sleep" | "reboot" | "shutdown"

    function confirmPowerAct() {
        var act = pendingPowerAct
        pendingPowerAct = ""
        if (typeof bridge === "undefined") return
        if (act === "sleep") bridge.sessionSuspend()
        else if (act === "reboot") bridge.sessionReboot()
        else if (act === "shutdown") bridge.sessionShutdown()
    }

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        readonly property int comboWidth: Math.max(136, Math.min(200, Math.round(width * 0.34)))
        readonly property int sliderWidth: Math.max(116, Math.min(184, Math.round(width * 0.30)))

        Item { height: 2 }

        // ── Battery Status & Quick Session Actions Card ───────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: topCardCol.implicitHeight

            ColumnLayout {
                id: topCardCol
                anchors.fill: parent
                spacing: 0

                // Top Row: Power Icon + Battery Level / State
                Item {
                    Layout.fillWidth: true
                    implicitHeight: Math.round((root.curHasBattery ? 76 : 64) * Math.max(1.0, Theme.fontScale * 0.94))

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 12
                        anchors.bottomMargin: 12
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                width: 38
                                height: 38
                                radius: 10
                                color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, root.isDark ? 0.16 : 0.12)
                                border.color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, 0.35)
                                border.width: 1

                                Image {
                                    width: 21
                                    height: 21
                                    anchors.centerIn: parent
                                    sourceSize: Qt.size(21, 21)
                                    fillMode: Image.PreserveAspectFit
                                    source: "image://tinexus/" + root.batteryIconName + "-symbolic?color=" + encodeURIComponent(root.batteryTint)
                                }
                            }

                            ColumnLayout {
                                spacing: 2
                                Layout.fillWidth: true
                                Layout.minimumWidth: 140

                                Text {
                                    text: root.curHasBattery
                                          ? ("Battery Level: " + root.curBatPct + "%")
                                          : "External AC Power"
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(14)
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: root.curBatState + (root.curOnBattery ? "  •  Running on battery" : "  •  Connected")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Rectangle {
                                visible: root.curHasBattery
                                height: 22
                                width: batBadgeText.implicitWidth + 14
                                radius: 11
                                color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, root.isDark ? 0.16 : 0.12)
                                border.color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, 0.32)
                                border.width: 1

                                Text {
                                    id: batBadgeText
                                    anchors.centerIn: parent
                                    text: root.curBatPct + "%"
                                    color: root.batteryTint
                                    font.pixelSize: Theme.sp(11)
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        // Sleek battery capacity bar when battery is present
                        Rectangle {
                            visible: root.curHasBattery
                            Layout.fillWidth: true
                            height: 6
                            radius: 3
                            color: root.pal.borderHairline

                            Rectangle {
                                width: Math.max(height, Math.round(parent.width * Math.max(0, Math.min(100, root.curBatPct)) / 100.0))
                                height: parent.height
                                radius: 3
                                color: root.batteryTint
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

                // Bottom Row: Session Power Actions (never crowds battery text)
                Item {
                    Layout.fillWidth: true
                    height: Math.round(46 * Math.max(1.0, Theme.fontScale * 0.94))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 8

                        Text {
                            visible: pageColumn.width >= 480
                            text: "Session Actions"
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(12)
                            font.weight: Font.Medium
                            Layout.fillWidth: true
                        }

                        Item {
                            visible: pageColumn.width < 480
                            Layout.fillWidth: true
                        }

                        TinexusButton {
                            text: "Lock"
                            iconName: "system-lock-screen-symbolic"
                            onClicked: if (typeof bridge !== "undefined") bridge.sessionLock()
                        }
                        TinexusButton {
                            text: "Sleep"
                            iconName: "weather-clear-night-symbolic"
                            onClicked: root.pendingPowerAct = "sleep"
                        }
                        TinexusButton {
                            text: "Restart"
                            iconName: "system-reboot-symbolic"
                            onClicked: root.pendingPowerAct = "reboot"
                        }
                        TinexusButton {
                            text: "Shut Down"
                            iconName: "system-shutdown-symbolic"
                            destructive: true
                            onClicked: root.pendingPowerAct = "shutdown"
                        }
                    }
                }
            }
        }

        // ── Section 1: Power & Sleep ───────────────────────────────────────
        Text {
            text: "Power & Sleep"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: powerCol.implicitHeight

            ColumnLayout {
                id: powerCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Energy Mode with live profile icon
                TinexusSettingRow {
                    title: "Energy Mode"
                    subtitle: "Balance battery life and performance"
                    showSeparator: true

                    RowLayout {
                        spacing: 8

                        Image {
                            width: 15
                            height: 15
                            sourceSize: Qt.size(15, 15)
                            fillMode: Image.PreserveAspectFit
                            Layout.alignment: Qt.AlignVCenter
                            source: "image://tinexus/" + root.profileIconName + "-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                        }

                        TinexusComboBox {
                            Layout.preferredWidth: Math.min(pageColumn.comboWidth, 168)
                            width: Layout.preferredWidth
                            model: ["Power Saver", "Balanced", "Performance"]
                            currentIndex: root.curProfileIdx
                            onActivated: (index) => { if (typeof bridge !== "undefined") bridge.setPowerProfileIndex(index) }
                        }
                    }
                }

                // Row 2: Battery Percentage Display in TopBar
                TinexusSettingRow {
                    title: "Top Bar Battery Percentage"
                    subtitle: "Display level inside the top bar"
                    showSeparator: true

                    TinexusComboBox {
                        Layout.preferredWidth: pageColumn.comboWidth
                        width: pageColumn.comboWidth
                        model: ["Off", "Inside Battery", "Outside Battery"]
                        currentIndex: root.curPctMode
                        onActivated: (index) => { if (typeof bridge !== "undefined") bridge.setBatteryPctMode(index) }
                    }
                }

                // Row 3: Display timeout inline slider
                Item {
                    Layout.fillWidth: true
                    height: Math.round(48 * Math.max(1.0, Theme.fontScale))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 130
                            spacing: 2

                            Text {
                                text: "Turn display off when inactive"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: "Applies on battery power"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: screenTimeoutSlider
                                Layout.preferredWidth: pageColumn.sliderWidth
                                width: pageColumn.sliderWidth
                                from: 1
                                to: 60
                                stepSize: 1
                                value: root.curScreenTimeout
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setScreenTimeoutMin(Math.round(val)) }
                            }

                            Text {
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(screenTimeoutSlider._liveValue) + " min"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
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

                // Row 4: System sleep inline slider
                Item {
                    Layout.fillWidth: true
                    height: Math.round(48 * Math.max(1.0, Theme.fontScale))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Put computer to sleep"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.minimumWidth: 130
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: sleepSlider
                                Layout.preferredWidth: pageColumn.sliderWidth
                                width: pageColumn.sliderWidth
                                from: 5
                                to: 120
                                stepSize: 5
                                value: root.curSleepAfter
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setSleepAfterMin(Math.round(val)) }
                            }

                            Text {
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(sleepSlider._liveValue) + " min"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                            }
                        }
                    }
                }
            }
        }

        // ── Section 2: Lock Screen ─────────────────────────────────────────
        Text {
            text: "Lock Screen"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: lockCol.implicitHeight

            ColumnLayout {
                id: lockCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Require password after display turns off"
                    subtitle: "Locks the session automatically before sleep or screen blank"
                    showSeparator: false

                    TinexusSwitch {
                        checked: root.curLockOnSleep
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setLockOnSleep(val) }
                    }
                }
            }
        }

        // ── Section 3: Clipboard History ───────────────────────────────────
        Text {
            text: "Clipboard"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: clipCol.implicitHeight

            ColumnLayout {
                id: clipCol
                anchors.fill: parent
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    height: Math.round(46 * Math.max(1.0, Theme.fontScale))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Clipboard History Capacity"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: clipSlider
                                Layout.preferredWidth: pageColumn.sliderWidth
                                width: pageColumn.sliderWidth
                                from: 10
                                to: 200
                                stepSize: 10
                                value: root.curClipSize
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setClipboardHistorySize(Math.round(val)) }
                            }

                            Text {
                                Layout.preferredWidth: 54
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(clipSlider._liveValue) + " items"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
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
                    title: "Clear Clipboard History"
                    subtitle: root.curClipCount + " cached item(s) saved"
                    showSeparator: false

                    TinexusButton {
                        text: "Clear Now"
                        iconName: "edit-paste-symbolic"
                        destructive: true
                        onClicked: if (typeof bridge !== "undefined") bridge.clearClipboardHistory()
                    }
                }
            }
        }

        Item { height: 14 }
    }

    Popup {
        id: systemPowerConfirmPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(380, Math.max(280, root.width - 40))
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
                font.pixelSize: Theme.sp(15)
                font.weight: Font.DemiBold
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
                font.pixelSize: Theme.sp(12)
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
                    iconName: root.pendingPowerAct === "shutdown"
                              ? "system-shutdown-symbolic"
                              : (root.pendingPowerAct === "reboot" ? "system-reboot-symbolic" : "weather-clear-night-symbolic")
                    destructive: root.pendingPowerAct === "shutdown"
                    primary: root.pendingPowerAct !== "shutdown"
                    onClicked: root.confirmPowerAct()
                }
            }
        }
    }
}
