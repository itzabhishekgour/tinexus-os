// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// CalendarFlyout.qml — Floating Calendar & Stacked Notifications Panel
// Order: Calendar card (top) -> Notification header pill -> Notification cards.
// Width: 288px for every card. Height grows down to 21px above screen bottom,
// then scrolls smoothly with a clipped half-card peek & live blur-rect sync.
// ============================================================================
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 288
    readonly property int gap: Theme.jelly.spaceSm // 8
    readonly property int bottomScreenMargin: 21
    readonly property bool perTileBlur: true
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property bool reducedMotion: Theme.motion.reducedMotion ||
                                          (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)

    // Parent shell passes container.height - (topBar.height + 8) - 21; fallback matches 1366x768
    property real maxPanelHeight: Math.max(260, (Screen.height > 0 ? Screen.height : 768) - 40 - bottomScreenMargin)

    // Per-app stack expansion state: { "AppName": true }
    property var expandedApps: ({})

    function requestOverlaySync() {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.syncOverlayGeometry === "function") {
            bridge.syncOverlayGeometry()
        }
    }

    function toggleAppStack(appKey) {
        var next = {}
        for (var k in expandedApps) {
            if (expandedApps.hasOwnProperty(k)) next[k] = expandedApps[k]
        }
        next[appKey] = !next[appKey]
        expandedApps = next
        Qt.callLater(requestOverlaySync)
    }

    readonly property var notifModel: (typeof bridge !== "undefined" && bridge.notifications) ? bridge.notifications : []

    readonly property var displayRows: {
        var groups = []
        var byApp = {}
        for (var i = 0; i < notifModel.length; ++i) {
            var n = notifModel[i]
            if (!n) continue
            var key = (n.appId && String(n.appId).length > 0) ? String(n.appId) : "System"
            if (!byApp.hasOwnProperty(key)) {
                var g = { appKey: key, items: [] }
                byApp[key] = g
                groups.push(g)
            }
            byApp[key].items.push({ item: n, origIndex: i })
        }
        var rows = []
        for (var gi = 0; gi < groups.length; ++gi) {
            var grp = groups[gi]
            var isExpanded = expandedApps[grp.appKey] === true
            if (grp.items.length > 1 && !isExpanded) {
                var head = grp.items[0]
                rows.push({
                    appKey: grp.appKey,
                    item: head.item,
                    origIndex: head.origIndex,
                    isStacked: true,
                    extraCount: grp.items.length - 1,
                    isExpandedHead: false
                })
            } else {
                for (var ji = 0; ji < grp.items.length; ++ji) {
                    var entry = grp.items[ji]
                    rows.push({
                        appKey: grp.appKey,
                        item: entry.item,
                        origIndex: entry.origIndex,
                        isStacked: false,
                        extraCount: 0,
                        isExpandedHead: (grp.items.length > 1 && ji === 0)
                    })
                }
            }
        }
        return rows
    }

    readonly property int rowCount: displayRows.length
    readonly property int totalNotifCount: notifModel.length
    readonly property int headerPillH: 32
    readonly property int headerPillR: Math.min(Theme.jelly.radiusPopup, Math.round(headerPillH * 0.5)) // 16
    readonly property int notifCardH: 50
    readonly property int notifCardR: Math.min(Theme.jelly.radiusPopup, Math.round(notifCardH * 0.5)) // 25

    // Calendar date calculations (dynamic 5 or 6 week rows, NO footer)
    property int monthOffset: 0
    property int selectedDay: -1
    property var currentDate: new Date()

    readonly property var displayedDate: new Date(root.currentDate.getFullYear(), root.currentDate.getMonth() + root.monthOffset, 1)
    readonly property int displayedYear: displayedDate.getFullYear()
    readonly property int displayedMonth: displayedDate.getMonth()
    readonly property var monthNames: [
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    ]
    readonly property string headerTitle: monthNames[displayedMonth] + " " + displayedYear
    readonly property int totalDaysInMonth: new Date(displayedYear, displayedMonth + 1, 0).getDate()
    readonly property int prevMonthDays: new Date(displayedYear, displayedMonth, 0).getDate()
    readonly property int firstDayOfWeek: new Date(displayedYear, displayedMonth, 1).getDay()
    readonly property bool isCurrentMonth: root.monthOffset === 0
    readonly property int todayMday: root.currentDate.getDate()
    readonly property int weekCount: Math.ceil((firstDayOfWeek + totalDaysInMonth) / 7)
    readonly property int dayRowH: 22

    readonly property var calendarCells: {
        var cells = []
        for (var p = firstDayOfWeek - 1; p >= 0; --p) {
            cells.push({ day: prevMonthDays - p, inMonth: false, today: false })
        }
        for (var d = 1; d <= totalDaysInMonth; ++d) {
            cells.push({ day: d, inMonth: true, today: (isCurrentMonth && d === todayMday) })
        }
        var rem = weekCount * 7 - cells.length
        for (var n = 1; n <= rem; ++n) {
            cells.push({ day: n, inMonth: false, today: false })
        }
        return cells
    }

    // Calendar card exact height: 12 top + 24 monthHdr + 4 gap + 16 weekday + 2 gap + weekCount*22 + 12 bottom
    readonly property int calCardH: 70 + weekCount * dayRowH
    readonly property int calCardR: Theme.jelly.radiusPopup // 28

    // Full content height of all notification rows
    readonly property int naturalNotifListH: rowCount > 0
        ? (rowCount * notifCardH + (rowCount - 1) * gap)
        : 0
    // Remaining vertical space down to 21px above screen bottom
    readonly property int availableNotifListH: Math.max(
        notifCardH,
        Math.floor(root.maxPanelHeight - (calCardH + gap + headerPillH + gap))
    )
    readonly property int notifListH: rowCount > 0
        ? Math.min(naturalNotifListH, availableNotifListH)
        : 0
    readonly property bool notifListOverflowing: naturalNotifListH > availableNotifListH

    // Expose scroll property for automated proof harness (e.g., mid-scroll verification)
    property alias listViewItem: calNotifList

    // Exact panel height: Calendar + gap + Header Pill (+ gap + List when non-empty)
    readonly property int cardHeight: calCardH + gap + headerPillH
        + (notifListH > 0 ? (gap + notifListH) : 0)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    onCardHeightChanged: Qt.callLater(requestOverlaySync)

    Timer {
        interval: 60000
        running: root.visible
        repeat: true
        onTriggered: root.currentDate = new Date()
    }

    Item {
        id: cardsRoot
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        // ── 1. Floating Compact Calendar Card (TOP, No Footer) ───────
        Item {
            id: calendarCard
            property bool jellyBlurTile: true
            x: 0
            y: 0
            width: root.cardWidth
            height: root.calCardH

            JellyFluid {
                anchors.fill: parent
                materialType: "popover"
                jellyStyleV1: true
                usePanelOpacity: true
                elevation: 2
                darkMode: root.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: root.calCardR
                reducedMotion: root.reducedMotion
                traceLabel: "CalendarGridCard"
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onWheel: (wheel) => { wheel.accepted = true }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                anchors.topMargin: 12
                anchors.bottomMargin: 12
                spacing: 2

                // Month Header + Today chip + Arrows
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 24
                    spacing: 4

                    Text {
                        text: root.headerTitle
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.bold: true
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        visible: root.monthOffset !== 0
                        Layout.preferredWidth: todayTxt.implicitWidth + 10
                        Layout.preferredHeight: 18
                        radius: 9
                        color: todayMouse.containsMouse ? root.acc.selected_tint : root.pal.hoverFill
                        border.color: root.acc.primary

                        Text {
                            id: todayTxt
                            anchors.centerIn: parent
                            text: "Today"
                            color: root.acc.primary
                            font.family: "Inter"
                            font.pixelSize: 9
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: todayMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.monthOffset = 0
                                root.selectedDay = -1
                            }
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        radius: 11
                        color: prevMouse.containsMouse ? root.pal.pressedFill : root.pal.glassRowBg

                        Image {
                            anchors.centerIn: parent
                            width: 11
                            height: 11
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/go-previous-symbolic?color=" + encodeURIComponent(root.pal.textPrimary)
                        }

                        MouseArea {
                            id: prevMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.monthOffset--
                                root.selectedDay = -1
                            }
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        radius: 11
                        color: nextMouse.containsMouse ? root.pal.pressedFill : root.pal.glassRowBg

                        Image {
                            anchors.centerIn: parent
                            width: 11
                            height: 11
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/go-next-symbolic?color=" + encodeURIComponent(root.pal.textPrimary)
                        }

                        MouseArea {
                            id: nextMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.monthOffset++
                                root.selectedDay = -1
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 2 }

                // Weekday strip (7 x 36 = 252)
                Grid {
                    columns: 7
                    width: 252
                    spacing: 0
                    Layout.alignment: Qt.AlignHCenter

                    Repeater {
                        model: ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"]
                        delegate: Text {
                            width: 36
                            height: 16
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: modelData
                            color: root.pal.glassTextSecondary
                            font.family: "Inter"
                            font.pixelSize: 9
                            font.weight: Font.DemiBold
                        }
                    }
                }

                // Dynamic 5-or-6-row date grid (22px rows)
                Grid {
                    columns: 7
                    width: 252
                    spacing: 0
                    Layout.alignment: Qt.AlignHCenter

                    Repeater {
                        model: root.calendarCells
                        delegate: Item {
                            width: 36
                            height: root.dayRowH

                            readonly property bool isToday: modelData.today
                            readonly property bool isSelected: modelData.inMonth && root.selectedDay === modelData.day && !isToday

                            Rectangle {
                                anchors.centerIn: parent
                                width: 20
                                height: 20
                                radius: 10
                                color: isToday
                                       ? root.acc.primary
                                       : (isSelected
                                          ? root.acc.selected_tint
                                          : (cellMouse.containsMouse && modelData.inMonth ? root.pal.hoverFill : "transparent"))
                                border.color: isToday
                                              ? root.pal.borderSubtle
                                              : (isSelected ? root.acc.primary : "transparent")
                                border.width: (isToday || isSelected) ? 1 : 0
                            }

                            Text {
                                anchors.centerIn: parent
                                text: modelData.day.toString()
                                color: isToday
                                       ? root.acc.btn_text
                                       : (modelData.inMonth ? root.pal.textPrimary : root.pal.textDisabled)
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: isToday ? Font.Bold : (modelData.inMonth ? Font.Medium : Font.Normal)
                            }

                            MouseArea {
                                id: cellMouse
                                anchors.fill: parent
                                hoverEnabled: modelData.inMonth
                                enabled: modelData.inMonth
                                cursorShape: modelData.inMonth ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: root.selectedDay = modelData.day
                            }
                        }
                    }
                }
            }
        }

        // ── 2. Floating Notification Header Pill (MIDDLE) ────────────
        Item {
            id: notifHeaderPill
            property bool jellyBlurTile: true
            x: 0
            y: root.calCardH + root.gap
            width: root.cardWidth
            height: root.headerPillH

            JellyFluid {
                anchors.fill: parent
                materialType: "capsule"
                jellyStyleV1: true
                usePanelOpacity: true
                elevation: 2
                darkMode: root.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: root.headerPillR
                reducedMotion: root.reducedMotion
                traceLabel: "CalendarNotifHeader"
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onWheel: (wheel) => { wheel.accepted = true }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                spacing: 8

                Text {
                    text: "Notifications" + (root.totalNotifCount > 0 ? (" (" + root.totalNotifCount + ")") : "")
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.bold: true
                    Layout.fillWidth: true
                }

                // Slim inline empty hint (no extra empty box)
                Text {
                    visible: root.totalNotifCount === 0
                    text: "None"
                    color: root.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Rectangle {
                    visible: root.totalNotifCount > 0
                    Layout.preferredWidth: clearAllLbl.implicitWidth + 12
                    Layout.preferredHeight: 20
                    radius: 10
                    color: clearAllMouse.containsMouse ? root.pal.pressedFill : root.pal.glassRowBg

                    Text {
                        id: clearAllLbl
                        anchors.centerIn: parent
                        text: "Clear"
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
                            root.expandedApps = ({})
                            if (typeof bridge !== "undefined") bridge.clearNotifications()
                        }
                    }
                }
            }
        }

        // ── 3. Full-288px Per-Notification Cards (BOTTOM, clipped scroll) ──
        // Marked jellyClipContainer so main.cpp clips mid-scroll card blur rects
        // strictly to this viewport boundary.
        Item {
            id: notifListViewport
            property bool jellyClipContainer: true
            visible: root.rowCount > 0
            x: 0
            y: root.calCardH + root.gap + root.headerPillH + root.gap
            width: root.cardWidth
            height: root.notifListH
            clip: true

            ListModel { id: notifListModel }

            function syncNotifModel() {
                const src = root.displayRows
                const common = Math.min(notifListModel.count, src.length)
                for (let i = 0; i < common; ++i) {
                    const row = src[i]
                    const cur = notifListModel.get(i)
                    if (cur.appKey !== row.appKey || cur.origIndex !== row.origIndex ||
                        cur.isStacked !== row.isStacked || cur.extraCount !== row.extraCount ||
                        cur.isExpandedHead !== row.isExpandedHead || cur.title !== (row.item.title || "") ||
                        cur.message !== (row.item.message || "") ||
                        cur.icon !== (row.item.icon || "")) {
                        notifListModel.set(i, {
                            appKey: row.appKey,
                            origIndex: row.origIndex,
                            isStacked: row.isStacked,
                            extraCount: row.extraCount,
                            isExpandedHead: row.isExpandedHead,
                            title: row.item.title || "",
                            message: row.item.message || "",
                            time: row.item.time || "",
                            icon: row.item.icon || ""
                        })
                    }
                }
                while (notifListModel.count > src.length) {
                    notifListModel.remove(notifListModel.count - 1)
                }
                for (let i = common; i < src.length; ++i) {
                    const row = src[i]
                    notifListModel.append({
                        appKey: row.appKey,
                        origIndex: row.origIndex,
                        isStacked: row.isStacked,
                        extraCount: row.extraCount,
                        isExpandedHead: row.isExpandedHead,
                        title: row.item.title || "",
                        message: row.item.message || "",
                        time: row.item.time || "",
                        icon: row.item.icon || ""
                    })
                }
            }

            Connections {
                target: root
                function onDisplayRowsChanged() { notifListViewport.syncNotifModel() }
            }
            Component.onCompleted: syncNotifModel()

            ListView {
                id: calNotifList
                anchors.fill: parent
                bottomMargin: 4
                spacing: root.gap
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: notifListModel

                onContentYChanged: root.requestOverlaySync()
                onContentHeightChanged: Qt.callLater(root.requestOverlaySync)

                delegate: Item {
                    id: notifCardItem
                    required property string appKey
                    required property int origIndex
                    required property bool isStacked
                    required property int extraCount
                    required property bool isExpandedHead
                    required property string title
                    required property string message
                    required property string icon
                    property bool jellyBlurTile: true
                    width: calNotifList.width // exact 288px (matches calendar & header)
                    height: root.notifCardH

                    transform: Scale {
                        origin.x: notifCardItem.width * 0.5
                        origin.y: notifCardItem.height * 0.5
                        xScale: (!root.reducedMotion && rowHoverMouse.pressed) ? 0.97 : 1.0
                        yScale: (!root.reducedMotion && rowHoverMouse.pressed) ? 0.88 : 1.0
                        Behavior on xScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (rowHoverMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: rowHoverMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                        Behavior on yScale {
                            NumberAnimation {
                                duration: root.reducedMotion ? 0 : (rowHoverMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                                easing.type: rowHoverMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                                easing.amplitude: 1.0
                                easing.period: 0.42
                            }
                        }
                    }

                    // Thin stacked back-card edge (no blue border on the card!)
                    Rectangle {
                        visible: notifCardItem.isStacked
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: -4
                        height: 14
                        radius: 9
                        color: root.isDark
                            ? Qt.rgba(244 / 255.0, 242 / 255.0, 237 / 255.0, 0.14)
                            : Qt.rgba(255 / 255.0, 255 / 255.0, 255 / 255.0, 0.58)
                        border.color: root.pal.glassRowBorder
                        border.width: 1
                    }

                    JellyFluid {
                        anchors.fill: parent
                        materialType: "popover"
                        jellyStyleV1: true
                        usePanelOpacity: true
                        elevation: 2
                        darkMode: root.isDark
                        accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                        cornerRadius: root.notifCardR
                        reducedMotion: root.reducedMotion
                        traceLabel: "CalendarNotifCard"
                    }

                    MouseArea {
                        id: rowHoverMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: (notifCardItem.isStacked || notifCardItem.isExpandedHead) ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (notifCardItem.isStacked || notifCardItem.isExpandedHead) {
                                root.toggleAppStack(notifCardItem.appKey)
                            }
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 11
                        anchors.rightMargin: 12
                        spacing: 8
                        z: 2

                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            radius: 14
                            color: root.acc.selected_tint

                            Image {
                                anchors.centerIn: parent
                                width: 14
                                height: 14
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + ((notifCardItem.icon && notifCardItem.icon.length > 0)
                                    ? String(notifCardItem.icon).split(/[?#]/)[0]
                                    : "dialog-information-symbolic") + "?color=" + encodeURIComponent(root.acc.primary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    text: notifCardItem.title || "Notification"
                                    textFormat: Text.PlainText
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: notifCardItem.isStacked
                                    Layout.preferredWidth: stackLbl.implicitWidth + 8
                                    Layout.preferredHeight: 15
                                    radius: 7.5
                                    color: root.pal.glassRowBg
                                    border.color: root.pal.glassRowBorder
                                    border.width: 1

                                    Text {
                                        id: stackLbl
                                        anchors.centerIn: parent
                                        text: "+" + notifCardItem.extraCount + " more"
                                        color: root.pal.glassTextSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 9
                                        font.weight: Font.DemiBold
                                    }
                                }

                                Text {
                                    visible: notifCardItem.isExpandedHead
                                    text: "Hide"
                                    color: root.acc.primary
                                    font.family: "Inter"
                                    font.pixelSize: 9
                                    font.weight: Font.DemiBold
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: notifCardItem.message || ""
                                textFormat: Text.PlainText
                                color: root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            radius: 12
                            color: rowDismissMouse.containsMouse ? root.pal.pressedFill : root.pal.glassRowBg

                            Text {
                                anchors.centerIn: parent
                                text: "\u00D7"
                                color: root.pal.glassTextSecondary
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
                                        bridge.dismissNotification(notifCardItem.origIndex)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
