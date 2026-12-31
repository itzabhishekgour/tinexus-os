// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "dateTimePage"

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

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() {
        timezonePickerOpen = false
        pageStack.popSubPage()
    }
    function resetSubPage() {
        timezonePickerOpen = false
        pageStack.resetToRoot()
    }

    onTimezonePickerOpenChanged: {
        if (timezonePickerOpen) {
            if (pageStack.depth === 1) {
                pageStack.pushSubPage(timezoneSubPage)
            }
        } else {
            if (pageStack.depth > 1 && pageStack.currentSubTitle === qsTr("Time Zone")) {
                pageStack.popSubPage()
            }
        }
    }

    function openTimezonePicker() {
        timezonePickerOpen = true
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
            if (root.autoTime) root.syncManualSpinnersFromBridge()
        }
        function onDateTimeClockTicked() {
            if (root.autoTime) root.syncManualSpinnersFromBridge()
        }
    }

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

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: dateTimeRootPage
        onDepthChanged: {
            if (depth === 1 && root.timezonePickerOpen) {
                root.timezonePickerOpen = false
            }
        }
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: dateTimeRootPage

        ScrollView {
            id: dtRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                width: Math.max(320, Math.min(dtRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { Layout.preferredHeight: 2 }

                // Live Clock Summary Card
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
                                            if (root.syncing) return qsTr("Synchronizing...")
                                            if (root.syncErr.length > 0) return qsTr("Sync failed")
                                            if (root.synced) return qsTr("Synchronized")
                                            return root.autoTime ? qsTr("Waiting for sync") : qsTr("Manual time")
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

                // Time & Synchronization
                Text {
                    text: qsTr("Time & Synchronization")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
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
                            title: qsTr("Set time automatically")
                            subtitle: qsTr("Synchronize clock with network time servers")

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
                            title: qsTr("Synchronize your clock")
                            subtitle: {
                                var base = qsTr("Last sync: %1").arg(root.lastSync)
                                if (root.syncServer.length > 0) base += " (" + root.syncServer + ")"
                                return base
                            }
                            showSeparator: root.syncErr.length > 0

                            TinexusButton {
                                text: root.syncing ? qsTr("Syncing...") : qsTr("Sync now")
                                enabled: !root.syncing
                                onClicked: {
                                    if (typeof bridge !== "undefined") bridge.syncNow()
                                }
                            }
                        }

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
                    }
                }

                // Region & Manual Setup
                TinexusCard {
                    Layout.fillWidth: true
                    Layout.preferredHeight: tzNavCardCol.implicitHeight

                    ColumnLayout {
                        id: tzNavCardCol
                        width: parent.width
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("Time Zone")
                            subtitle: qsTr("Choose your city, region, or UTC offset")
                            iconName: "preferences-system-time-symbolic"
                            iconColor: root.acc.primary
                            valueText: root.tzId.replace(/_/g, " ")
                            isFirst: true
                            showSeparator: true
                            onClicked: root.openTimezonePicker()
                        }

                        TinexusNavRow {
                            title: qsTr("Manual Date & Time")
                            subtitle: root.autoTime
                                      ? qsTr("Turn off automatic time to edit manually")
                                      : qsTr("Set year, month, day, hour, and minute")
                            iconName: "x-office-calendar-symbolic"
                            iconColor: "#30D158"
                            valueText: root.autoTime ? qsTr("Automatic") : qsTr("Manual")
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(manualSubPage)
                        }
                    }
                }

                // Clock Format
                Text {
                    text: qsTr("Clock Format")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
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
                            title: qsTr("Use 24-hour clock")
                            subtitle: qsTr("Preview: %1").arg((typeof bridge !== "undefined") ? bridge.timeFormatPreview : "6:05 PM")
                            showSeparator: true

                            TinexusSwitch {
                                checked: root.use24h
                                onToggled: (v) => {
                                    if (typeof bridge !== "undefined") bridge.setClock24h(v)
                                }
                            }
                        }

                        TinexusSettingRow {
                            title: qsTr("Use local time for hardware clock (RTC)")
                            subtitle: (typeof bridge !== "undefined" && bridge.localRtc)
                                      ? qsTr("Local Time (for dual-boot setups that expect local RTC)")
                                      : qsTr("UTC (recommended default)")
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
    }

    // ── Subpage 1: Time Zone Picker ────────────────────────────────────────
    Component {
        id: timezoneSubPage

        ScrollView {
            id: tzScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Time Zone")

            ColumnLayout {
                width: Math.max(320, Math.min(tzScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                TinexusCard {
                    Layout.fillWidth: true
                    Layout.preferredHeight: tzCol.implicitHeight + 24

                    ColumnLayout {
                        id: tzCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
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
                                    Component.onCompleted: {
                                        if (typeof bridge !== "undefined") text = bridge.timezoneSearch
                                        forceActiveFocus()
                                    }
                                    onTextEdited: {
                                        if (typeof bridge !== "undefined") {
                                            bridge.setTimezoneSearch(text)
                                        }
                                    }
                                    Keys.onEscapePressed: root.popSubPage()

                                    Text {
                                        anchors.fill: parent
                                        verticalAlignment: Text.AlignVCenter
                                        text: qsTr("Search city, region, or UTC offset (e.g. Kolkata, UTC+05:30)")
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
                            Layout.preferredHeight: 320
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
                                    required property var modelData
                                    width: tzList.width
                                    height: 36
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
                                            root.popSubPage()
                                        }
                                    }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    visible: tzList.count === 0
                                    text: qsTr("No matching time zones")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(12)
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 2: Manual Date & Time ──────────────────────────────────────
    Component {
        id: manualSubPage

        ScrollView {
            id: manualScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Manual Date & Time")

            ColumnLayout {
                width: Math.max(320, Math.min(manualScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                TinexusCard {
                    Layout.fillWidth: true
                    Layout.preferredHeight: manualCol.implicitHeight + 28

                    ColumnLayout {
                        id: manualCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: qsTr("Set the date and time manually")
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(13)
                                    font.weight: Font.Medium
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: root.autoTime
                                          ? qsTr("Turn off \"Set time automatically\" to edit manually")
                                          : qsTr("Changes apply immediately using the selected time zone")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    Layout.fillWidth: true
                                }
                            }

                            TinexusButton {
                                id: applyManualBtn
                                text: qsTr("Apply")
                                primary: !root.autoTime
                                enabled: !root.autoTime
                                onClicked: {
                                    applyManualBtn.forceActiveFocus()
                                    if (typeof bridge !== "undefined") {
                                        bridge.setManualDateTime(
                                            root.editYear, root.editMonth, root.editDay,
                                            root.editHour, root.editMinute, 0)
                                    }
                                }
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 10
                            opacity: root.autoTime ? 0.5 : 1.0

                            ColumnLayout {
                                spacing: 3
                                Text { text: qsTr("Year"); color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                                DateSpinBox {
                                    enabled: !root.autoTime
                                    from: 2000; to: 2099
                                    value: root.editYear
                                    onValueModified: root.editYear = value
                                    implicitWidth: 96
                                }
                            }

                            ColumnLayout {
                                spacing: 3
                                Text { text: qsTr("Month"); color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                                DateSpinBox {
                                    enabled: !root.autoTime
                                    from: 1; to: 12
                                    value: root.editMonth
                                    onValueModified: root.editMonth = value
                                    implicitWidth: 78
                                }
                            }

                            ColumnLayout {
                                spacing: 3
                                Text { text: qsTr("Day"); color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                                DateSpinBox {
                                    enabled: !root.autoTime
                                    from: 1; to: 31
                                    value: root.editDay
                                    onValueModified: root.editDay = value
                                    implicitWidth: 78
                                }
                            }

                            ColumnLayout {
                                spacing: 3
                                Text { text: qsTr("Hour (0–23)"); color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                                DateSpinBox {
                                    enabled: !root.autoTime
                                    from: 0; to: 23
                                    value: root.editHour
                                    onValueModified: root.editHour = value
                                    implicitWidth: 78
                                }
                            }

                            ColumnLayout {
                                spacing: 3
                                Text { text: qsTr("Minute"); color: root.pal.textSecondary; font.pixelSize: Theme.sp(10) }
                                DateSpinBox {
                                    enabled: !root.autoTime
                                    from: 0; to: 59
                                    value: root.editMinute
                                    onValueModified: root.editMinute = value
                                    implicitWidth: 78
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }
}
