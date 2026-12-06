// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AuraHubFlyout.qml — Unified Aura Hub (Control Center + Sliders + Calendar + Notifications)
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 344
    readonly property int cardHeight: 544
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property int notifCount: (typeof bridge !== "undefined" && bridge.notifications) ? bridge.notifications.length : 0

    property int monthOffset: 0
    property int selectedDay: -1
    property var currentDate: new Date()

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onTimeChanged() {
            root.currentDate = new Date()
        }
    }

    readonly property var displayedDate: new Date(currentDate.getFullYear(), currentDate.getMonth() + monthOffset, 1)
    readonly property int displayedYear: displayedDate.getFullYear()
    readonly property int displayedMonth: displayedDate.getMonth()
    readonly property var monthNames: [
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    ]
    readonly property string calendarTitle: monthNames[displayedMonth] + " " + displayedYear
    readonly property int totalDaysInMonth: new Date(displayedYear, displayedMonth + 1, 0).getDate()
    readonly property int prevMonthDays: new Date(displayedYear, displayedMonth, 0).getDate()
    readonly property int firstDayOfWeek: new Date(displayedYear, displayedMonth, 1).getDay()
    readonly property int todayMday: currentDate.getDate()

    readonly property var calendarCells: {
        var cells = []
        for (var p = firstDayOfWeek - 1; p >= 0; --p) {
            cells.push({ day: prevMonthDays - p, inMonth: false, today: false })
        }
        for (var d = 1; d <= totalDaysInMonth; ++d) {
            cells.push({ day: d, inMonth: true, today: (monthOffset === 0 && d === todayMday) })
        }
        var rem = 42 - cells.length
        for (var n = 1; n <= rem; ++n) {
            cells.push({ day: n, inMonth: false, today: false })
        }
        return cells
    }

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 16
            blurAmount: 28
            fluidOpacity: root.isDark ? 0.84 : 0.88
            shadowEnabled: true
            topSpecularOpacity: root.isDark ? 0.16 : 0.45
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            // ── Header ───────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                height: 24
                spacing: 8

                Text {
                    text: "Aura Hub"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 14
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    text: typeof bridge !== "undefined" ? (bridge.currentTime + "  •  " + bridge.currentDate) : ""
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Rectangle {
                    width: 24
                    height: 24
                    radius: 6
                    color: gearMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    Image {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/preferences-system-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    }

                    MouseArea {
                        id: gearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.launchApp("tinexus-settings-ui")
                                bridge.closeAllFlyouts()
                            }
                        }
                    }
                }
            }

            // ── 2x2 Quick Toggle Pills ───────────────────────────────
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 8
                rowSpacing: 8

                // 1. Wi-Fi Toggle Pill
                Rectangle {
                    id: wifiPill
                    readonly property bool active: typeof bridge !== "undefined" && bridge.wifiEnabled
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: 11
                    color: wifiPill.active ? root.acc.selected_tint : root.pal.bgCard
                    border.color: wifiPill.active ? root.acc.primary : root.pal.borderHairline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 8
                            color: wifiPill.active ? root.acc.primary : root.pal.hoverFill

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + (wifiPill.active
                                    ? "network-wireless-signal-excellent-symbolic"
                                    : "network-wireless-offline-symbolic") + "?color=" + encodeURIComponent(wifiPill.active ? root.acc.btn_text : root.pal.textPrimary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: "Wi-Fi"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                text: typeof bridge !== "undefined"
                                    ? (bridge.wifiConnected && bridge.connectedSsid.length > 0 ? bridge.connectedSsid : (bridge.wifiEnabled ? "On" : "Off"))
                                    : "On"
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.setWifiEnabled(!bridge.wifiEnabled)
                            }
                        }
                    }
                }

                // 2. Bluetooth Toggle Pill
                Rectangle {
                    id: btPill
                    readonly property bool active: typeof bridge !== "undefined" && bridge.bluetoothEnabled
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: 11
                    color: btPill.active ? root.acc.selected_tint : root.pal.bgCard
                    border.color: btPill.active ? root.acc.primary : root.pal.borderHairline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 8
                            color: btPill.active ? root.acc.primary : root.pal.hoverFill

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/bluetooth-active-symbolic?color=" + encodeURIComponent(btPill.active ? root.acc.btn_text : root.pal.textPrimary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: "Bluetooth"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.fillWidth: true
                                text: typeof bridge !== "undefined"
                                    ? (bridge.bluetoothEnabled ? "On" : (bridge.bluetoothAvailable ? "Off" : "Unavailable"))
                                    : "Off"
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                if (bridge.bluetoothAvailable) {
                                    bridge.toggleBluetooth()
                                } else {
                                    bridge.openBluetoothSettings()
                                }
                            }
                        }
                    }
                }

                // 3. Dark / Light Appearance Toggle Pill
                Rectangle {
                    id: themePill
                    readonly property bool active: root.isDark
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: 11
                    color: themePill.active ? root.acc.selected_tint : root.pal.bgCard
                    border.color: themePill.active ? root.acc.primary : root.pal.borderHairline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 8
                            color: themePill.active ? root.acc.primary : root.pal.hoverFill

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/weather-clear-night-symbolic?color=" + encodeURIComponent(themePill.active ? root.acc.btn_text : root.pal.textPrimary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: root.isDark ? "Dark Mode" : "Light Mode"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: root.isDark ? "Dusk Palette" : "Daylight Palette"
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.toggleDarkMode()
                            }
                        }
                    }
                }

                // 4. Energy Saver Toggle Pill
                Rectangle {
                    id: saverPill
                    readonly property bool active: typeof bridge !== "undefined" && bridge.energySaverEnabled
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: 11
                    color: saverPill.active ? root.acc.selected_tint : root.pal.bgCard
                    border.color: saverPill.active ? root.acc.primary : root.pal.borderHairline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 8
                            color: saverPill.active ? root.pal.warning : root.pal.hoverFill

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/power-profile-power-saver-symbolic?color=" + encodeURIComponent(saverPill.active ? "#191816" : root.pal.textPrimary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: "Energy Saver"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: saverPill.active ? "Power Saver" : "Balanced"
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.toggleEnergySaver()
                            }
                        }
                    }
                }
            }

            // ── Display Brightness & System Volume Sliders ───────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 82
                radius: 12
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.topMargin: 8
                    anchors.bottomMargin: 8
                    spacing: 6

                    // Brightness Row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Item {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/display-brightness-symbolic?color=" + encodeURIComponent(root.pal.warning)
                            }
                        }

                        TinexusSlider {
                            id: hubBriSlider
                            Layout.fillWidth: true
                            from: 5
                            to: 100
                            stepSize: 1
                            value: typeof bridge !== "undefined" ? bridge.brightness : 45
                            onPressedChanged: {
                                if (typeof bridge !== "undefined" && pressed) {
                                    bridge.beginBrightnessDrag()
                                }
                            }
                            onMoved: (val) => {
                                if (typeof bridge !== "undefined") bridge.brightness = Math.round(val)
                            }
                            onReleased: (val) => {
                                if (typeof bridge !== "undefined") {
                                    bridge.brightness = Math.round(val)
                                    bridge.endBrightnessDrag()
                                }
                            }
                        }

                        Text {
                            Layout.preferredWidth: 34
                            horizontalAlignment: Text.AlignRight
                            text: Math.round(hubBriSlider._liveValue) + "%"
                            color: root.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    // Volume Row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            radius: 6
                            color: volMuteMouse.containsMouse ? root.pal.hoverFill : "transparent"

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + ((typeof bridge !== "undefined" && (bridge.soundMuted || hubVolSlider._liveValue === 0))
                                    ? "audio-volume-muted-symbolic?color=" + encodeURIComponent(root.pal.error)
                                    : "audio-volume-high-symbolic?color=" + encodeURIComponent(root.acc.primary))
                            }

                            MouseArea {
                                id: volMuteMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") bridge.soundMuted = !bridge.soundMuted
                                }
                            }
                        }

                        TinexusSlider {
                            id: hubVolSlider
                            Layout.fillWidth: true
                            from: 0
                            to: 100
                            stepSize: 1
                            value: typeof bridge !== "undefined" ? bridge.volume : 75
                            onPressedChanged: {
                                if (typeof bridge !== "undefined" && pressed) {
                                    bridge.beginVolumeDrag()
                                }
                            }
                            onMoved: (val) => {
                                if (typeof bridge !== "undefined") bridge.volume = Math.round(val)
                            }
                            onReleased: (val) => {
                                if (typeof bridge !== "undefined") {
                                    bridge.volume = Math.round(val)
                                    bridge.endVolumeDrag()
                                }
                            }
                        }

                        Text {
                            Layout.preferredWidth: 34
                            horizontalAlignment: Text.AlignRight
                            text: (typeof bridge !== "undefined" && bridge.soundMuted) ? "Mute" : (Math.round(hubVolSlider._liveValue) + "%")
                            color: root.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }

            // ── Integrated Compact Calendar ──────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 162
                radius: 12
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        height: 20

                        Text {
                            text: root.calendarTitle
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                        }

                        Rectangle {
                            visible: root.monthOffset !== 0
                            Layout.preferredWidth: todayBtnTxt.implicitWidth + 10
                            Layout.preferredHeight: 18
                            radius: 9
                            color: todayBtnMouse.containsMouse ? root.pal.hoverFill : root.acc.selected_tint
                            Text {
                                id: todayBtnTxt
                                anchors.centerIn: parent
                                text: "Today"
                                color: root.acc.primary
                                font.family: "Inter"
                                font.pixelSize: 9
                                font.weight: Font.DemiBold
                            }
                            MouseArea {
                                id: todayBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { root.monthOffset = 0; root.selectedDay = -1 }
                            }
                        }

                        Rectangle {
                            width: 20
                            height: 20
                            radius: 6
                            color: calPrevMouse.containsMouse ? root.pal.hoverFill : "transparent"
                            Text { anchors.centerIn: parent; text: "<"; color: root.pal.textSecondary; font.pixelSize: 11; font.bold: true }
                            MouseArea {
                                id: calPrevMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { root.monthOffset--; root.selectedDay = -1 }
                            }
                        }

                        Rectangle {
                            width: 20
                            height: 20
                            radius: 6
                            color: calNextMouse.containsMouse ? root.pal.hoverFill : "transparent"
                            Text { anchors.centerIn: parent; text: ">"; color: root.pal.textSecondary; font.pixelSize: 11; font.bold: true }
                            MouseArea {
                                id: calNextMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { root.monthOffset++; root.selectedDay = -1 }
                            }
                        }
                    }

                    Row {
                        Layout.fillWidth: true
                        height: 14
                        Repeater {
                            model: ["S", "M", "T", "W", "T", "F", "S"]
                            delegate: Text {
                                width: Math.floor((root.cardWidth - 48) / 7)
                                horizontalAlignment: Text.AlignHCenter
                                text: modelData
                                color: root.pal.textDisabled
                                font.family: "Inter"
                                font.pixelSize: 9
                                font.weight: Font.Bold
                            }
                        }
                    }

                    Grid {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        columns: 7

                        Repeater {
                            model: root.calendarCells
                            delegate: Item {
                                width: Math.floor((root.cardWidth - 48) / 7)
                                height: 17

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 17
                                    height: 17
                                    radius: 8.5
                                    color: modelData.today
                                        ? root.acc.primary
                                        : ((modelData.inMonth && root.selectedDay === modelData.day) ? root.acc.selected_tint : "transparent")

                                    Text {
                                        anchors.centerIn: parent
                                        text: String(modelData.day)
                                        color: modelData.today
                                            ? root.acc.btn_text
                                            : (modelData.inMonth ? root.pal.textPrimary : root.pal.textDisabled)
                                        font.family: "Inter"
                                        font.pixelSize: 10
                                        font.weight: modelData.today ? Font.Bold : Font.Normal
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: modelData.inMonth
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: root.selectedDay = modelData.day
                                }
                            }
                        }
                    }
                }
            }

            // ── Integrated Live Notifications Feed ───────────────────
            RowLayout {
                Layout.fillWidth: true
                height: 20

                Text {
                    text: "Notifications" + (root.notifCount > 0 ? (" (" + root.notifCount + ")") : "")
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }

                Rectangle {
                    visible: root.notifCount > 0
                    Layout.preferredWidth: clearAllLbl.implicitWidth + 14
                    Layout.preferredHeight: 20
                    radius: 10
                    color: clearAllMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill

                    Text {
                        id: clearAllLbl
                        anchors.centerIn: parent
                        text: "Clear All"
                        color: clearAllMouse.containsMouse ? root.acc.primary : root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: clearAllMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.clearNotifications()
                        }
                    }
                }
            }

            ListView {
                id: hubNotifList
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                visible: root.notifCount > 0
                model: typeof bridge !== "undefined" ? bridge.notifications : []

                delegate: Rectangle {
                    width: hubNotifList.width
                    height: 52
                    radius: 10
                    color: root.pal.bgCard
                    border.color: root.pal.borderHairline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 8

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 7
                            color: root.acc.selected_tint

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + ((modelData.icon && modelData.icon.length > 0)
                                    ? modelData.icon
                                    : "dialog-information-symbolic") + "?color=" + encodeURIComponent(root.acc.primary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                text: modelData.title || "Notification"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: modelData.message || ""
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        Rectangle {
                            width: 20
                            height: 20
                            radius: 10
                            color: rowDismissMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill

                            Text {
                                anchors.centerIn: parent
                                text: "\u00D7"
                                color: root.pal.textSecondary
                                font.pixelSize: 12
                                font.bold: true
                            }

                            MouseArea {
                                id: rowDismissMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && typeof bridge.dismissNotification === "function") {
                                        bridge.dismissNotification(index)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                visible: root.notifCount === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "No New Notifications"
                    color: root.pal.textDisabled
                    font.family: "Inter"
                    font.pixelSize: 11
                }
            }
        }
    }
}
