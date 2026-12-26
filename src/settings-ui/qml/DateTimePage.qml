// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    objectName: "dateTimePage"
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool autoTime: (typeof bridge !== "undefined") ? bridge.automaticTime : true
    readonly property bool synced: (typeof bridge !== "undefined") ? bridge.ntpSynchronized : false
    readonly property bool syncing: (typeof bridge !== "undefined") ? bridge.syncInProgress : false
    readonly property string syncErr: (typeof bridge !== "undefined") ? bridge.syncError : ""
    readonly property string lastSync: (typeof bridge !== "undefined") ? bridge.lastSyncText : "Not yet synced"
    readonly property string syncServer: (typeof bridge !== "undefined") ? bridge.syncServerName : ""
    readonly property string tzId: (typeof bridge !== "undefined") ? bridge.timezone : "Etc/UTC"
    readonly property string tzOffset: (typeof bridge !== "undefined") ? bridge.timezoneOffset : "UTC+00:00"
    readonly property bool use24h: (typeof bridge !== "undefined") ? bridge.clock24h : false

    property bool timezonePickerOpen: false
    property int editYear: 2026
    property int editMonth: 12
    property int editDay: 24
    property int editHour: 18
    property int editMinute: 5

    function openTimezonePicker() {
        timezonePickerOpen = true
        if (typeof bridge !== "undefined") {
            tzSearchInput.text = bridge.timezoneSearch
        }
        tzSearchInput.forceActiveFocus()
    }

    function syncManualSpinnersFromBridge() {
        if (typeof bridge === "undefined") return
        editYear = bridge.manualYear
        editMonth = bridge.manualMonth
        editDay = bridge.manualDay
        editHour = bridge.manualHour
        editMinute = bridge.manualMinute
    }

    Component.onCompleted: syncManualSpinnersFromBridge()

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onDateTimeStateChanged() {
            // Snapshot fresh values when entering or staying in automatic mode; freeze while user edits manually.
            if (root.autoTime) root.syncManualSpinnersFromBridge()
        }
        function onDateTimeClockTicked() {
            if (root.autoTime) root.syncManualSpinnersFromBridge()
        }
    }

    // Inline styled SpinBox component using Tinexus Theme tokens (Dark + Light)
    component DateSpinBox: SpinBox {
        id: sb
        editable: true
        implicitHeight: 30

        contentItem: TextInput {
            text: sb.textFromValue(sb.value, sb.locale)
            font.pixelSize: Theme.sp(12)
            font.family: "JetBrains Mono"
            color: sb.enabled ? root.pal.textPrimary : root.pal.textDisabled
            horizontalAlignment: Qt.AlignHCenter
            verticalAlignment: Qt.AlignVCenter
            readOnly: !sb.editable || !sb.enabled
            validator: sb.validator
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            selectByMouse: true
        }

        up.indicator: Rectangle {
            x: sb.width - width
            height: sb.height / 2
            width: 20
            color: sb.up.pressed ? root.pal.pressedFill : (sb.up.hovered ? root.pal.hoverFill : "transparent")
            border.color: root.pal.borderHairline
            border.width: 1
            radius: 0
            Text {
                text: "+"
                anchors.centerIn: parent
                font.pixelSize: 10
                color: sb.enabled ? root.pal.textSecondary : root.pal.textDisabled
            }
        }

        down.indicator: Rectangle {
            x: sb.width - width
            y: sb.height / 2
            height: sb.height / 2
            width: 20
            color: sb.down.pressed ? root.pal.pressedFill : (sb.down.hovered ? root.pal.hoverFill : "transparent")
            border.color: root.pal.borderHairline
            border.width: 1
            radius: 0
            Text {
                text: "−"
                anchors.centerIn: parent
                font.pixelSize: 10
                color: sb.enabled ? root.pal.textSecondary : root.pal.textDisabled
            }
        }

        background: Rectangle {
            implicitWidth: 74
            implicitHeight: 30
            radius: 6
            color: sb.enabled ? root.pal.inputBg : (root.isDark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(0, 0, 0, 0.03))
            border.color: sb.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
            border.width: sb.activeFocus ? 2 : 1
        }
    }

    ColumnLayout {
        id: pageColumn
        width: Math.max(320, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 12

        Item { Layout.preferredHeight: 4 }

        // ── Live Clock Summary Card ────────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            Layout.preferredHeight: heroRow.implicitHeight + 32
            topMargin: 16
            bottomMargin: 16
            leftMargin: 18
            rightMargin: 18

            RowLayout {
                id: heroRow
                width: parent.width
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: (typeof bridge !== "undefined") ? bridge.currentTime : "18:05:42"
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(30)
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                    }

                    Text {
                        text: (typeof bridge !== "undefined") ? bridge.currentDate : "Thursday, December 24, 2026"
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(13)
                        font.weight: Font.Normal
                    }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    spacing: 6

                    Rectangle {
                        Layout.alignment: Qt.AlignRight
                        implicitHeight: 24
                        implicitWidth: tzBadgeText.implicitWidth + 18
                        radius: 12
                        color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
                        border.color: root.pal.borderHairline
                        border.width: 1

                        Text {
                            id: tzBadgeText
                            anchors.centerIn: parent
                            text: root.tzId.replace(/_/g, " ") + "  ·  " + root.tzOffset
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(11)
                            font.weight: Font.Medium
                        }
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignRight
                        implicitHeight: 22
                        implicitWidth: syncBadgeRow.implicitWidth + 16
                        radius: 11
                        color: {
                            if (root.syncErr.length > 0) return Qt.rgba(0.92, 0.25, 0.20, 0.14)
                            if (root.synced) return Qt.rgba(0.19, 0.82, 0.35, 0.14)
                            return root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
                        }
                        border.color: {
                            if (root.syncErr.length > 0) return Qt.rgba(0.92, 0.25, 0.20, 0.45)
                            if (root.synced) return Qt.rgba(0.19, 0.82, 0.35, 0.45)
                            return root.pal.borderHairline
                        }
                        border.width: 1

                        Row {
                            id: syncBadgeRow
                            anchors.centerIn: parent
                            spacing: 6

                            Rectangle {
                                width: 6
                                height: 6
                                radius: 3
                                anchors.verticalCenter: parent.verticalCenter
                                color: {
                                    if (root.syncErr.length > 0) return root.pal.error
                                    if (root.synced) return "#30D158"
                                    return root.pal.textSecondary
                                }
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: {
                                    if (root.syncing) return "Synchronizing..."
                                    if (root.syncErr.length > 0) return "Sync failed"
                                    if (root.synced) return "Synchronized"
                                    return root.autoTime ? "Waiting for sync" : "Manual time"
                                }
                                color: root.syncErr.length > 0 ? root.pal.error : root.pal.textPrimary
                                font.pixelSize: Theme.sp(10)
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }

        // ── Time & Synchronization ─────────────────────────────────────────
        Text {
            text: "Time & Synchronization"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(11)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            Layout.preferredHeight: syncCardCol.implicitHeight

            ColumnLayout {
                id: syncCardCol
                width: parent.width
                spacing: 0

                TinexusSettingRow {
                    title: "Set time automatically"
                    subtitle: "Synchronize clock with network time servers (requires administrator approval)"

                    TinexusSwitch {
                        id: autoTimeSwitch
                        checked: root.autoTime
                        optimisticToggle: false
                        enabled: (typeof bridge !== "undefined") ? bridge.canNtp : true
                        onToggled: (v) => {
                            if (typeof bridge !== "undefined") bridge.setAutomaticTime(v)
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Synchronize your clock"
                    subtitle: {
                        var base = "Last successful sync: " + root.lastSync
                        if (root.syncServer.length > 0) base += "  (" + root.syncServer + ")"
                        return base
                    }
                    showSeparator: true

                    TinexusButton {
                        text: root.syncing ? "Syncing..." : "Sync now"
                        enabled: !root.syncing
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.syncNow()
                        }
                    }
                }

                // Clear inline offline / sync error banner
                Item {
                    visible: root.syncErr.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.syncErr.length > 0 ? errBanner.implicitHeight + 12 : 0

                    Rectangle {
                        id: errBanner
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        radius: 8
                        color: Qt.rgba(0.92, 0.25, 0.20, root.isDark ? 0.16 : 0.10)
                        border.color: Qt.rgba(0.92, 0.25, 0.20, 0.45)
                        border.width: 1
                        implicitHeight: errRow.implicitHeight + 16

                        RowLayout {
                            id: errRow
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            Image {
                                Layout.preferredWidth: 15
                                Layout.preferredHeight: 15
                                sourceSize: Qt.size(15, 15)
                                source: "image://tinexus/dialog-warning-symbolic?color=" + encodeURIComponent(root.pal.error)
                                fillMode: Image.PreserveAspectFit
                            }

                            Text {
                                Layout.fillWidth: true
                                text: root.syncErr
                                color: root.isDark ? "#FF9F9A" : "#A61B14"
                                font.pixelSize: Theme.sp(12)
                                font.weight: Font.Medium
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                // Manual date and time (disabled while automatic is ON)
                ColumnLayout {
                    id: manualSection
                    Layout.fillWidth: true
                    spacing: 8
                    opacity: root.autoTime ? 0.48 : 1.0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 10
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            spacing: 2

                            Text {
                                text: "Set the date and time manually"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                                Layout.fillWidth: true
                            }

                            Text {
                                text: root.autoTime
                                      ? "Turn off \"Set time automatically\" to edit manually"
                                      : "Changes apply immediately using the selected time zone"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                Layout.fillWidth: true
                            }
                        }

                        TinexusButton {
                            id: applyManualBtn
                            text: "Apply"
                            primary: !root.autoTime
                            enabled: !root.autoTime
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                            onClicked: {
                                // Move focus out of any active editable DateSpinBox so pending typed text commits
                                applyManualBtn.forceActiveFocus()
                                if (typeof bridge !== "undefined") {
                                    bridge.setManualDateTime(
                                        root.editYear, root.editMonth, root.editDay,
                                        root.editHour, root.editMinute, 0)
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.bottomMargin: 14
                        spacing: 8

                        ColumnLayout {
                            spacing: 3
                            Text { text: "Year"; color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                            DateSpinBox {
                                enabled: !root.autoTime
                                from: 2000; to: 2099
                                value: root.editYear
                                onValueModified: root.editYear = value
                                implicitWidth: 92
                            }
                        }

                        ColumnLayout {
                            spacing: 3
                            Text { text: "Month"; color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                            DateSpinBox {
                                enabled: !root.autoTime
                                from: 1; to: 12
                                value: root.editMonth
                                onValueModified: root.editMonth = value
                                implicitWidth: 74
                            }
                        }

                        ColumnLayout {
                            spacing: 3
                            Text { text: "Day"; color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                            DateSpinBox {
                                enabled: !root.autoTime
                                from: 1; to: 31
                                value: root.editDay
                                onValueModified: root.editDay = value
                                implicitWidth: 74
                            }
                        }

                        Item { Layout.preferredWidth: 10 }

                        ColumnLayout {
                            spacing: 3
                            Text { text: "Hour (0–23)"; color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                            DateSpinBox {
                                enabled: !root.autoTime
                                from: 0; to: 23
                                value: root.editHour
                                onValueModified: root.editHour = value
                                implicitWidth: 74
                            }
                        }

                        ColumnLayout {
                            spacing: 3
                            Text { text: "Minute"; color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                            DateSpinBox {
                                enabled: !root.autoTime
                                from: 0; to: 59
                                value: root.editMinute
                                onValueModified: root.editMinute = value
                                implicitWidth: 74
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }
                }
            }
        }

        // ── Time Zone ──────────────────────────────────────────────────────
        Text {
            text: "Time Zone"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(11)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            Layout.preferredHeight: tzCardCol.implicitHeight

            ColumnLayout {
                id: tzCardCol
                width: parent.width
                spacing: 0

                TinexusSettingRow {
                    title: "Time zone"
                    subtitle: root.tzId.replace(/_/g, " ") + " (" + root.tzOffset + ")"
                    showSeparator: root.timezonePickerOpen

                    TinexusButton {
                        text: root.timezonePickerOpen ? "Close" : "Change"
                        onClicked: {
                            if (root.timezonePickerOpen) {
                                root.timezonePickerOpen = false
                            } else {
                                root.openTimezonePicker()
                            }
                        }
                    }
                }

                // Inline searchable timezone picker
                ColumnLayout {
                    visible: root.timezonePickerOpen
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 10
                    Layout.bottomMargin: 12
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        radius: 8
                        color: root.pal.inputBg
                        border.color: tzSearchInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                        border.width: tzSearchInput.activeFocus ? 2 : 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Image {
                                Layout.preferredWidth: 13
                                Layout.preferredHeight: 13
                                sourceSize: Qt.size(13, 13)
                                source: "image://tinexus/edit-find-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                fillMode: Image.PreserveAspectFit
                            }

                            TextInput {
                                id: tzSearchInput
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                verticalAlignment: TextInput.AlignVCenter
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(12)
                                selectByMouse: true
                                clip: true
                                text: (typeof bridge !== "undefined") ? bridge.timezoneSearch : ""
                                onTextEdited: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.setTimezoneSearch(text)
                                    }
                                }
                                Keys.onEscapePressed: root.timezonePickerOpen = false

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: "Search city, region, or UTC offset (e.g. Kolkata, UTC+05:30)"
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(12)
                                    visible: !tzSearchInput.text && !tzSearchInput.activeFocus
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 180
                        radius: 8
                        color: root.pal.bgCanvas
                        border.color: root.pal.borderHairline
                        border.width: 1
                        clip: true

                        ListView {
                            id: tzList
                            anchors.fill: parent
                            anchors.margins: 4
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: (typeof bridge !== "undefined") ? bridge.filteredTimezones : []

                            delegate: Rectangle {
                                width: tzList.width
                                height: 34
                                radius: 6
                                color: {
                                    if (modelData.active) return root.isDark ? Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.22) : Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.14)
                                    if (tzRowArea.containsMouse) return root.pal.hoverFill
                                    return "transparent"
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.label
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: modelData.active ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        text: modelData.offset
                                        color: modelData.active ? root.acc.primary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        font.family: "JetBrains Mono"
                                    }
                                }

                                MouseArea {
                                    id: tzRowArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined") {
                                            bridge.setTimezone(modelData.id)
                                        }
                                        root.timezonePickerOpen = false
                                    }
                                }
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: tzList.count === 0
                                text: "No matching time zones"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(12)
                            }
                        }
                    }
                }
            }
        }

        // ── Clock Format ───────────────────────────────────────────────────
        Text {
            text: "Clock Format"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(11)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            Layout.preferredHeight: fmtCardCol.implicitHeight

            ColumnLayout {
                id: fmtCardCol
                width: parent.width
                spacing: 0

                TinexusSettingRow {
                    title: "Use 24-hour clock"
                    subtitle: "Applies to Top Bar and Lock Screen (preview: " +
                              ((typeof bridge !== "undefined") ? bridge.timeFormatPreview : "6:05 PM") + ")"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.use24h
                        onToggled: (v) => {
                            if (typeof bridge !== "undefined") bridge.setClock24h(v)
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Use local time for hardware clock (RTC)"
                    subtitle: ((typeof bridge !== "undefined" && bridge.localRtc)
                               ? "Currently Local Time (recommended when dual-booting default Windows)"
                               : "Currently UTC (standard Linux mode; use Local Time if Windows shifts the clock)")
                    showSeparator: false

                    TinexusSwitch {
                        optimisticToggle: false
                        checked: (typeof bridge !== "undefined") ? bridge.localRtc : false
                        onToggled: (v) => {
                            if (typeof bridge !== "undefined") bridge.setLocalRtc(v)
                        }
                    }
                }
            }
        }

        Item { Layout.preferredHeight: 16 }
    }
}
