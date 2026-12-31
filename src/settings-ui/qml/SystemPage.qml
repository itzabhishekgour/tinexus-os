// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "systemPage"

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

    readonly property bool isCharging: curBatState.trim().toLowerCase() === "charging" && !curOnBattery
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
    readonly property string profileLabel: curProfileIdx === 0
                                           ? qsTr("Power Saver")
                                           : (curProfileIdx === 2 ? qsTr("Performance") : qsTr("Balanced"))

    property string pendingPowerAct: "" // "" | "sleep" | "reboot" | "shutdown"

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }
    function openSubPage(name) {
        if (name === "energy") pageStack.pushSubPage(energySubPage)
        else if (name === "sleep") pageStack.pushSubPage(sleepSubPage)
        else if (name === "clipboard") pageStack.pushSubPage(clipboardSubPage)
    }

    function confirmPowerAct() {
        var act = pendingPowerAct
        pendingPowerAct = ""
        if (typeof bridge === "undefined") return
        if (act === "sleep") bridge.sessionSuspend()
        else if (act === "reboot") bridge.sessionReboot()
        else if (act === "shutdown") bridge.sessionShutdown()
    }

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: systemRootPage
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: systemRootPage

        ScrollView {
            id: sysRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                id: rootCol
                width: Math.max(300, Math.min(sysRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                // Battery Status & Quick Session Actions Card
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: topCardCol.implicitHeight

                    ColumnLayout {
                        id: topCardCol
                        anchors.fill: parent
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            implicitHeight: Math.round((root.curHasBattery ? 80 : 66) * Math.max(1.0, Theme.fontScale * 0.94))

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
                                        width: 40
                                        height: 40
                                        radius: 11
                                        color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, root.isDark ? 0.16 : 0.12)
                                        border.color: Qt.rgba(root.batteryTint.r, root.batteryTint.g, root.batteryTint.b, 0.35)
                                        border.width: 1

                                        Image {
                                            width: 22
                                            height: 22
                                            anchors.centerIn: parent
                                            sourceSize: Qt.size(44, 44)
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
                                                  ? qsTr("Battery Level: %1%").arg(root.curBatPct)
                                                  : qsTr("External AC Power")
                                            color: root.pal.textPrimary
                                            font.pixelSize: Theme.sp(14)
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Text {
                                            text: root.curBatState + (root.curOnBattery ? qsTr("  •  Running on battery") : qsTr("  •  Connected"))
                                            textFormat: Text.PlainText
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

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(48 * Math.max(1.0, Theme.fontScale * 0.94))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 8

                                Text {
                                    visible: rootCol.width >= 480
                                    text: qsTr("Session Actions")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: Font.Medium
                                    Layout.fillWidth: true
                                }

                                Item {
                                    visible: rootCol.width < 480
                                    Layout.fillWidth: true
                                }

                                TinexusButton {
                                    text: qsTr("Lock")
                                    iconName: "system-lock-screen-symbolic"
                                    onClicked: if (typeof bridge !== "undefined") bridge.sessionLock()
                                }
                                TinexusButton {
                                    text: qsTr("Sleep")
                                    iconName: "weather-clear-night-symbolic"
                                    onClicked: root.pendingPowerAct = "sleep"
                                }
                                TinexusButton {
                                    text: qsTr("Restart")
                                    iconName: "system-reboot-symbolic"
                                    onClicked: root.pendingPowerAct = "reboot"
                                }
                                TinexusButton {
                                    text: qsTr("Shut Down")
                                    iconName: "system-shutdown-symbolic"
                                    destructive: true
                                    onClicked: root.pendingPowerAct = "shutdown"
                                }
                            }
                        }
                    }
                }

                // Clean Drill-Down Options
                Text {
                    text: qsTr("Power & Behavior")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: navCol.implicitHeight

                    ColumnLayout {
                        id: navCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("Energy Mode")
                            subtitle: qsTr("Performance profile and top bar battery display")
                            iconName: root.profileIconName + "-symbolic"
                            iconColor: root.pal.success
                            valueText: root.profileLabel
                            isFirst: true
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(energySubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Screen & Sleep")
                            subtitle: qsTr("Idle timeouts for display off and suspend")
                            iconName: "weather-clear-night-symbolic"
                            iconColor: root.acc.primary
                            valueText: qsTr("%1m · %2m").arg(root.curScreenTimeout).arg(root.curSleepAfter)
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(sleepSubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Clipboard History")
                            subtitle: qsTr("Capacity limit and history cleanup")
                            iconName: "edit-paste-symbolic"
                            iconColor: "#AF52DE"
                            valueText: qsTr("%1 max").arg(root.curClipSize)
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(clipboardSubPage)
                        }
                    }
                }

                // Single Inline Toggle for Lock Screen
                Text {
                    text: qsTr("Lock Screen")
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
                            title: qsTr("Require password after display turns off")
                            subtitle: qsTr("Locks the session automatically before sleep or screen blank")
                            showSeparator: false

                            TinexusSwitch {
                                checked: root.curLockOnSleep
                                onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setLockOnSleep(val) }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 1: Energy Mode ─────────────────────────────────────────────
    Component {
        id: energySubPage

        ScrollView {
            id: energyScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Energy Mode")

            ColumnLayout {
                id: energyCol
                width: Math.max(300, Math.min(energyScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                readonly property int comboWidth: Math.max(136, Math.min(204, Math.round(width * 0.36)))

                Item { height: 2 }

                Text {
                    text: qsTr("Power Profile")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: energyCardCol.implicitHeight

                    ColumnLayout {
                        id: energyCardCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Energy Mode")
                            subtitle: qsTr("Balance battery life and performance")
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
                                    Layout.preferredWidth: Math.min(energyCol.comboWidth, 168)
                                    width: Layout.preferredWidth
                                    model: [qsTr("Power Saver"), qsTr("Balanced"), qsTr("Performance")]
                                    currentIndex: root.curProfileIdx
                                    onActivated: (index) => { if (typeof bridge !== "undefined") bridge.setPowerProfileIndex(index) }
                                }
                            }
                        }

                        TinexusSettingRow {
                            title: qsTr("Top Bar Battery Percentage")
                            subtitle: qsTr("Display level inside the top bar")
                            showSeparator: false

                            TinexusComboBox {
                                Layout.preferredWidth: energyCol.comboWidth
                                width: energyCol.comboWidth
                                model: [qsTr("Off"), qsTr("Inside Battery"), qsTr("Outside Battery")]
                                currentIndex: root.curPctMode
                                onActivated: (index) => { if (typeof bridge !== "undefined") bridge.setBatteryPctMode(index) }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 2: Screen & Sleep ──────────────────────────────────────────
    Component {
        id: sleepSubPage

        ScrollView {
            id: sleepScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Screen & Sleep")

            ColumnLayout {
                id: sleepCol
                width: Math.max(300, Math.min(sleepScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                readonly property int sliderWidth: Math.max(116, Math.min(184, Math.round(width * 0.30)))

                Item { height: 2 }

                Text {
                    text: qsTr("Inactivity Timeouts")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: sleepCardCol.implicitHeight

                    ColumnLayout {
                        id: sleepCardCol
                        anchors.fill: parent
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(52 * Math.max(1.0, Theme.fontScale))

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
                                        text: qsTr("Turn display off when inactive")
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: qsTr("Applies on battery power")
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
                                        Layout.preferredWidth: sleepCol.sliderWidth
                                        width: sleepCol.sliderWidth
                                        from: 1
                                        to: 60
                                        stepSize: 1
                                        value: root.curScreenTimeout
                                        onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setScreenTimeoutMin(Math.round(val)) }
                                    }

                                    Text {
                                        Layout.preferredWidth: 58
                                        horizontalAlignment: Text.AlignRight
                                        text: qsTr("%1 min").arg(Math.round(screenTimeoutSlider._liveValue))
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

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(52 * Math.max(1.0, Theme.fontScale))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                Text {
                                    text: qsTr("Put computer to sleep")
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
                                        Layout.preferredWidth: sleepCol.sliderWidth
                                        width: sleepCol.sliderWidth
                                        from: 5
                                        to: 120
                                        stepSize: 5
                                        value: root.curSleepAfter
                                        onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setSleepAfterMin(Math.round(val)) }
                                    }

                                    Text {
                                        Layout.preferredWidth: 58
                                        horizontalAlignment: Text.AlignRight
                                        text: qsTr("%1 min").arg(Math.round(sleepSlider._liveValue))
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                    }
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 3: Clipboard History ───────────────────────────────────────
    Component {
        id: clipboardSubPage

        ScrollView {
            id: clipScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Clipboard History")

            ColumnLayout {
                id: clipPageCol
                width: Math.max(300, Math.min(clipScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                readonly property int sliderWidth: Math.max(116, Math.min(184, Math.round(width * 0.30)))

                Item { height: 2 }

                Text {
                    text: qsTr("History & Storage")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: clipCardCol.implicitHeight

                    ColumnLayout {
                        id: clipCardCol
                        anchors.fill: parent
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(50 * Math.max(1.0, Theme.fontScale))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                Text {
                                    text: qsTr("Clipboard History Capacity")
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
                                        Layout.preferredWidth: clipPageCol.sliderWidth
                                        width: clipPageCol.sliderWidth
                                        from: 10
                                        to: 200
                                        stepSize: 10
                                        value: root.curClipSize
                                        onMoved: (val) => { if (typeof bridge !== "undefined") bridge.setClipboardHistorySize(Math.round(val)) }
                                    }

                                    Text {
                                        Layout.preferredWidth: 58
                                        horizontalAlignment: Text.AlignRight
                                        text: qsTr("%1 items").arg(Math.round(clipSlider._liveValue))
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
                            title: qsTr("Clear Clipboard History")
                            subtitle: qsTr("%1 cached item(s) saved").arg(root.curClipCount)
                            showSeparator: false

                            TinexusButton {
                                text: qsTr("Clear Now")
                                iconName: "edit-paste-symbolic"
                                destructive: true
                                onClicked: if (typeof bridge !== "undefined") bridge.clearClipboardHistory()
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    BaseModal {
        id: systemPowerConfirmPopup
        open: root.pendingPowerAct.length > 0
        cardWidth: Math.min(380, Math.max(280, width - 40))
        cardHeight: 176
        scrimOpacity: root.isDark ? 0.52 : 0.30
        onCloseRequested: root.pendingPowerAct = ""

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.pendingPowerAct === "shutdown"
                      ? qsTr("Shut Down Computer")
                      : (root.pendingPowerAct === "reboot" ? qsTr("Restart Computer") : qsTr("Put Computer to Sleep"))
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(15)
                font.weight: Font.DemiBold
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.pendingPowerAct === "shutdown"
                      ? qsTr("Are you sure you want to shut down your computer now?")
                      : (root.pendingPowerAct === "reboot"
                         ? qsTr("Are you sure you want to restart your computer now?")
                         : qsTr("Are you sure you want to suspend this computer to RAM now?"))
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 12

                TinexusButton {
                    text: qsTr("Cancel")
                    onClicked: root.pendingPowerAct = ""
                }
                TinexusButton {
                    text: root.pendingPowerAct === "shutdown"
                          ? qsTr("Shut Down")
                          : (root.pendingPowerAct === "reboot" ? qsTr("Restart") : qsTr("Sleep"))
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
