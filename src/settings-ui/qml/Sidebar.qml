// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: root
    objectName: "sidebarRoot"
    width: 236
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property bool isSearching: root.searchText.trim().length > 0
    readonly property int curPage: (typeof bridge !== "undefined") ? bridge.currentPage : 0
    readonly property var searchMatches: (root.isSearching && typeof bridge !== "undefined") ? bridge.searchResults : []

    readonly property color quietActiveBg: root.acc.selected_tint
    readonly property color quietActiveHoverBg: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.21 : 0.14)
    readonly property color quietActivePressedBg: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.26 : 0.18)
    readonly property color quietActiveBorder: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.30 : 0.22)
    readonly property color softFieldBg: root.isDark ? Qt.rgba(1, 1, 1, 0.055) : Qt.rgba(0, 0, 0, 0.045)
    readonly property color softFieldBorder: root.isDark ? Qt.rgba(1, 1, 1, 0.085) : Qt.rgba(0, 0, 0, 0.085)
    readonly property color profileIdleBg: root.isDark ? Qt.rgba(1, 1, 1, 0.035) : Qt.rgba(1, 1, 1, 0.65)

    // Layer 1 (Base Panel): solid opaque gutter flush with left window frame
    color: root.pal.bgSidebar

    // Subtle right hairline separator between sidebar gutter and content pane
    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: root.pal.borderHairline
    }

    property string searchText: ""

    readonly property var navItems: [
        { name: "Network",            icon: "network-wireless-signal-excellent", page: 3,  group: "CONNECTIVITY" },
        { name: "Bluetooth",          icon: "bluetooth",                         page: 8,  group: "CONNECTIVITY" },
        { name: "Sound",              icon: "audio-volume-high",                 page: 1,  group: "CONNECTIVITY" },
        { name: "Appearance",         icon: "appearance-contrast",               page: 2,  group: "LOOK & DISPLAY" },
        { name: "Displays",           icon: "video-display",                     page: 0,  group: "LOOK & DISPLAY" },
        { name: "RestInTray",         icon: "view-app-grid",                     page: 10, group: "LOOK & DISPLAY" },
        { name: "Battery & Power",    icon: "battery-level-100",                 page: 4,  group: "SYSTEM" },
        { name: "Keyboard",           icon: "input-keyboard",                    page: 5,  group: "SYSTEM" },
        { name: "Date & Time",        icon: "clock",                             page: 11, group: "SYSTEM" },
        { name: "Privacy & Security", icon: "polkit-shield-lock",                page: 6,  group: "SYSTEM" },
        { name: "Users & Accounts",   icon: "system-users",                      page: 9,  group: "SYSTEM" },
        { name: "General",            icon: "preferences-system",                page: 7,  group: "SYSTEM" }
    ]

    readonly property var visibleNavItems: {
        if (typeof bridge !== "undefined") {
            void(bridge.searchResults)
        }
        var q = root.searchText.trim().toLowerCase()
        var out = []
        var prevGroup = ""
        for (var i = 0; i < root.navItems.length; ++i) {
            var it = root.navItems[i]
            var matched = !q
            if (!matched) {
                if (typeof bridge !== "undefined" && bridge.isPageMatching(it.page)) {
                    matched = true
                } else if (it.name.toLowerCase().indexOf(q) !== -1) {
                    matched = true
                }
            }
            if (matched) {
                out.push({
                    name: it.name,
                    icon: it.icon,
                    page: it.page,
                    group: it.group,
                    showGroupHeader: (!q && it.group !== prevGroup)
                })
                prevGroup = it.group
            }
        }
        return out
    }

    function activateSearchResult() {
        if (root.searchMatches.length > 0 && typeof bridge !== "undefined") {
            bridge.selectPage(root.searchMatches[0].page)
        } else if (root.visibleNavItems.length > 0 && typeof bridge !== "undefined") {
            bridge.selectPage(root.visibleNavItems[0].page)
        }
    }

    function focusSearch() {
        searchInput.forceActiveFocus(Qt.ShortcutFocusReason)
        searchInput.selectAll()
    }

    function clearSearchAndBlur() {
        searchInput.text = ""
        root.searchText = ""
        if (typeof bridge !== "undefined") bridge.clearSearch()
        blurSearch()
    }

    function blurSearch() {
        const win = root.Window.window
        if (win && win.activeFocusItem) {
            win.activeFocusItem.focus = false
        } else {
            searchInput.focus = false
        }
    }

    function ensureVisible(item) {
        if (!item || !navScroll.contentItem) return
        var flick = navScroll.contentItem
        if (typeof flick.contentY !== "number" || typeof flick.height !== "number") return
        var pos = item.mapToItem(navColumn, 0, 0)
        var top = pos.y
        var bottom = top + item.height
        if (top < flick.contentY) {
            flick.contentY = Math.max(0, top - 6)
        } else if (bottom > flick.contentY + flick.height) {
            flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), bottom - flick.height + 6)
        }
    }

    function focusNavRow(idx) {
        if (idx < 0 || idx >= navRepeater.count) return false
        var entry = navRepeater.itemAt(idx)
        if (!entry) return false
        entry.focusRow()
        return true
    }

    function focusSubRow(idx) {
        if (idx < 0 || idx >= subRepeater.count) return false
        var item = subRepeater.itemAt(idx)
        if (!item) return false
        item.forceActiveFocus(Qt.TabFocusReason)
        root.ensureVisible(item)
        return true
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 0
        anchors.bottomMargin: 12
        anchors.leftMargin: 12
        anchors.rightMargin: 13
        spacing: 0

        // ── Top Header: Drag Area & App Title (aligned with right 48px header bar) ──
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            Layout.leftMargin: 4

            MouseArea {
                anchors.fill: parent
                onPressed: {
                    var win = root.Window.window
                    if (win && typeof win.startSystemMove === "function") {
                        win.startSystemMove()
                    }
                }
            }

            RowLayout {
                anchors.fill: parent
                spacing: 8

                Image {
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    source: "image://tinexus/tinexus-settings"
                    sourceSize: Qt.size(18, 18)
                    fillMode: Image.PreserveAspectFit
                    Layout.alignment: Qt.AlignVCenter
                    Accessible.ignored: true
                }

                Text {
                    text: qsTr("Settings")
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    Layout.alignment: Qt.AlignVCenter
                }

                Item { Layout.fillWidth: true }
            }
        }

        // ── Quiet Search Bar ─────────────────────────────────────────────
        Rectangle {
            id: searchBox
            objectName: "sidebarSearchBox"
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            Layout.bottomMargin: 10
            radius: 8
            color: searchInput.activeFocus ? root.pal.inputBg : root.softFieldBg
            border.color: searchInput.activeFocus ? root.acc.focus_ring : root.softFieldBorder
            border.width: searchInput.activeFocus ? 2 : 1

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.IBeamCursor
                onClicked: searchInput.forceActiveFocus(Qt.MouseFocusReason)
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 7
                spacing: 8

                Image {
                    Layout.preferredWidth: 13
                    Layout.preferredHeight: 13
                    Layout.alignment: Qt.AlignVCenter
                    sourceSize: Qt.size(13, 13)
                    source: "image://tinexus/edit-find-symbolic?color=" + encodeURIComponent(
                                searchInput.activeFocus ? root.acc.primary : root.pal.textSecondary)
                    fillMode: Image.PreserveAspectFit
                    opacity: searchInput.activeFocus ? 1.0 : 0.78
                    Accessible.ignored: true
                }

                TextInput {
                    id: searchInput
                    objectName: "sidebarSearchInput"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    verticalAlignment: TextInput.AlignVCenter
                    font.family: "Inter"
                    font.pixelSize: 12
                    color: root.pal.textPrimary
                    selectByMouse: true
                    activeFocusOnTab: true
                    clip: true
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Search settings")

                    onTextChanged: {
                        if (typeof bridge !== "undefined") {
                            bridge.setSearchQuery(text)
                        }
                        root.searchText = text
                    }

                    Keys.onEscapePressed: (event) => {
                        if (text.length > 0) {
                            text = ""
                            root.searchText = ""
                            if (typeof bridge !== "undefined") bridge.clearSearch()
                        } else {
                            root.blurSearch()
                        }
                        event.accepted = true
                    }

                    Keys.onDownPressed: (event) => {
                        if (root.isSearching) {
                            if (!root.focusNavRow(0)) {
                                root.focusSubRow(0)
                            }
                        } else if (profileCard.visible) {
                            profileCard.forceActiveFocus(Qt.TabFocusReason)
                        } else {
                            root.focusNavRow(0)
                        }
                        event.accepted = true
                    }

                    Keys.onReturnPressed: (event) => {
                        root.activateSearchResult()
                        event.accepted = true
                    }

                    Keys.onEnterPressed: (event) => {
                        root.activateSearchResult()
                        event.accepted = true
                    }

                    Text {
                        anchors.fill: parent
                        text: qsTr("Search settings")
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        visible: !searchInput.text && !searchInput.activeFocus
                        opacity: 0.85
                    }
                }

                Rectangle {
                    visible: !searchInput.text && !searchInput.activeFocus
                    Layout.preferredHeight: 18
                    Layout.preferredWidth: hintLabel.implicitWidth + 10
                    radius: 5
                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
                    border.color: root.softFieldBorder
                    border.width: 1

                    Text {
                        id: hintLabel
                        anchors.centerIn: parent
                        text: qsTr("Ctrl+F")
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 9
                        font.weight: Font.Medium
                    }
                }

                Item {
                    id: clearBtn
                    objectName: "sidebarSearchClear"
                    visible: searchInput.text.length > 0
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Clear search")

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: clearArea.containsMouse ? root.pal.textPrimary : root.pal.textSecondary
                        font.pixelSize: 14
                        font.bold: true
                    }

                    MouseArea {
                        id: clearArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            searchInput.text = ""
                            root.searchText = ""
                            if (typeof bridge !== "undefined") bridge.clearSearch()
                            searchInput.forceActiveFocus(Qt.MouseFocusReason)
                        }
                    }
                }
            }
        }

        // ── Compact Profile Card ─────────────────────────────────────────
        Rectangle {
            id: profileCard
            objectName: "sidebarProfileCard"
            visible: !root.isSearching
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            Layout.bottomMargin: 12
            radius: 10
            activeFocusOnTab: visible
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Users and Accounts")

            readonly property bool isSelected: root.curPage === 9

            color: profileCard.isSelected
                   ? (profileArea.pressed
                      ? root.quietActivePressedBg
                      : (profileArea.containsMouse ? root.quietActiveHoverBg : root.quietActiveBg))
                   : (profileArea.pressed
                      ? root.pal.pressedFill
                      : (profileArea.containsMouse ? root.pal.hoverFill : root.profileIdleBg))
            border.color: profileCard.activeFocus
                          ? root.acc.focus_ring
                          : (profileCard.isSelected ? root.quietActiveBorder : root.softFieldBorder)
            border.width: profileCard.activeFocus ? 2 : 1

            Behavior on color {
                ColorAnimation { duration: 110; easing.type: Easing.OutCubic }
            }

            Keys.onUpPressed: (event) => { searchInput.forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
            Keys.onDownPressed: (event) => { root.focusNavRow(0); event.accepted = true }
            Keys.onReturnPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(9); event.accepted = true }
            Keys.onEnterPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(9); event.accepted = true }
            Keys.onSpacePressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(9); event.accepted = true }
            Keys.onEscapePressed: (event) => { root.blurSearch(); event.accepted = true }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 10
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 14
                    color: root.acc.primary

                    Text {
                        anchors.centerIn: parent
                        text: typeof bridge !== "undefined" ? bridge.userInitials : "TX"
                        color: root.acc.btn_text
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true

                    Text {
                        text: typeof bridge !== "undefined"
                              ? ((bridge.currentUserRealName.length > 0 && bridge.currentUserRealName !== bridge.currentUserName)
                                 ? bridge.currentUserRealName
                                 : bridge.currentUserName)
                              : "tinexus"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: qsTr("Local Account")
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Image {
                    Layout.preferredWidth: 11
                    Layout.preferredHeight: 11
                    sourceSize: Qt.size(11, 11)
                    source: "image://tinexus/go-next-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    fillMode: Image.PreserveAspectFit
                    opacity: 0.65
                    Accessible.ignored: true
                }
            }

            MouseArea {
                id: profileArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: if (typeof bridge !== "undefined") bridge.selectPage(9)
            }
        }

        // ── Quiet Minimal Navigation List ────────────────────────────────
        ScrollView {
            id: navScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: navColumn
                width: navScroll.availableWidth
                spacing: 0

                Text {
                    text: qsTr("MATCHING CATEGORIES")
                    color: root.acc.primary
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(10)
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.6
                    visible: root.isSearching && navRepeater.count > 0
                    Layout.leftMargin: 10
                    Layout.topMargin: 2
                    Layout.bottomMargin: 4
                }

                Repeater {
                    id: navRepeater
                    model: root.visibleNavItems

                    delegate: ColumnLayout {
                        id: navEntry
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 0

                        function focusRow() {
                            rowBox.forceActiveFocus(Qt.TabFocusReason)
                            root.ensureVisible(rowBox)
                        }

                        Text {
                            visible: navEntry.modelData.showGroupHeader
                            text: navEntry.modelData.group
                            color: root.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: Theme.sp(10)
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.6
                            opacity: 0.72
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            Layout.topMargin: navEntry.index === 0 ? 2 : 12
                            Layout.bottomMargin: 4
                        }

                        Rectangle {
                            id: rowBox
                            objectName: "sidebarNavBtn_" + navEntry.modelData.page
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.round(30 * Math.max(1.0, Theme.fontScale))
                            Layout.bottomMargin: 2
                            radius: 8
                            activeFocusOnTab: true
                            Accessible.role: Accessible.ListItem
                            Accessible.name: navEntry.modelData.name

                            readonly property bool isSelected: root.curPage === navEntry.modelData.page
                            property bool forceHovered: false

                            color: rowBox.isSelected
                                   ? (itemArea.pressed
                                      ? root.quietActivePressedBg
                                      : ((itemArea.containsMouse || rowBox.forceHovered) ? root.quietActiveHoverBg : root.quietActiveBg))
                                   : (itemArea.pressed
                                      ? root.pal.pressedFill
                                      : ((itemArea.containsMouse || rowBox.forceHovered) ? root.pal.hoverFill : "transparent"))
                            border.color: rowBox.activeFocus
                                          ? root.acc.focus_ring
                                          : (rowBox.isSelected ? root.quietActiveBorder : "transparent")
                            border.width: rowBox.activeFocus ? 2 : (rowBox.isSelected ? 1 : 0)

                            Behavior on color {
                                ColorAnimation { duration: 110; easing.type: Easing.OutCubic }
                            }

                            onActiveFocusChanged: {
                                if (activeFocus) root.ensureVisible(rowBox)
                            }

                            Keys.onUpPressed: (event) => {
                                if (navEntry.index > 0) {
                                    root.focusNavRow(navEntry.index - 1)
                                } else if (!root.isSearching && profileCard.visible) {
                                    profileCard.forceActiveFocus(Qt.TabFocusReason)
                                } else {
                                    searchInput.forceActiveFocus(Qt.TabFocusReason)
                                }
                                event.accepted = true
                            }
                            Keys.onDownPressed: (event) => {
                                if (navEntry.index + 1 < navRepeater.count) {
                                    root.focusNavRow(navEntry.index + 1)
                                } else if (root.isSearching && subRepeater.count > 0) {
                                    root.focusSubRow(0)
                                }
                                event.accepted = true
                            }
                            Keys.onReturnPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(navEntry.modelData.page); event.accepted = true }
                            Keys.onEnterPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(navEntry.modelData.page); event.accepted = true }
                            Keys.onSpacePressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(navEntry.modelData.page); event.accepted = true }
                            Keys.onEscapePressed: (event) => {
                                if (root.isSearching) {
                                    root.clearSearchAndBlur()
                                } else {
                                    root.blurSearch()
                                }
                                event.accepted = true
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                Image {
                                    Layout.preferredWidth: 15
                                    Layout.preferredHeight: 15
                                    sourceSize: Qt.size(15, 15)
                                    source: "image://tinexus/" + navEntry.modelData.icon + "-symbolic?color=" + encodeURIComponent(
                                                rowBox.isSelected ? root.acc.primary : root.pal.textSecondary)
                                    fillMode: Image.PreserveAspectFit
                                    Accessible.ignored: true
                                }

                                Text {
                                    text: navEntry.modelData.name
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: rowBox.isSelected ? Font.DemiBold : Font.Normal
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    Layout.preferredWidth: 17
                                    Layout.preferredHeight: 17
                                    radius: 9
                                    color: root.pal.error
                                    visible: navEntry.modelData.page === 6 && typeof bridge !== "undefined" && bridge.unverifiedAppsCount > 0

                                    Text {
                                        anchors.centerIn: parent
                                        text: typeof bridge !== "undefined" ? String(bridge.unverifiedAppsCount) : ""
                                        color: "#ffffff"
                                        font.family: "Inter"
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }
                            }

                            MouseArea {
                                id: itemArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (typeof bridge !== "undefined") bridge.selectPage(navEntry.modelData.page)
                            }
                        }
                    }
                }

                // Sub-Setting Matches Section when searching
                Text {
                    text: qsTr("MATCHED SETTINGS")
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(10)
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.6
                    visible: root.isSearching && subRepeater.count > 0
                    Layout.leftMargin: 10
                    Layout.topMargin: 12
                    Layout.bottomMargin: 4
                }

                Repeater {
                    id: subRepeater
                    model: root.searchMatches

                    delegate: Rectangle {
                        id: subRow
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        Layout.bottomMargin: 2
                        radius: 8
                        activeFocusOnTab: true
                        Accessible.role: Accessible.ListItem
                        Accessible.name: subRow.modelData.title

                        color: subArea.pressed
                               ? root.pal.pressedFill
                               : (subArea.containsMouse ? root.pal.hoverFill : "transparent")
                        border.color: subRow.activeFocus ? root.acc.focus_ring : "transparent"
                        border.width: subRow.activeFocus ? 2 : 0

                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                        onActiveFocusChanged: {
                            if (activeFocus) root.ensureVisible(subRow)
                        }

                        Keys.onUpPressed: (event) => {
                            if (subRow.index > 0) {
                                root.focusSubRow(subRow.index - 1)
                            } else if (navRepeater.count > 0) {
                                root.focusNavRow(navRepeater.count - 1)
                            } else {
                                searchInput.forceActiveFocus(Qt.TabFocusReason)
                            }
                            event.accepted = true
                        }
                        Keys.onDownPressed: (event) => {
                            if (subRow.index + 1 < subRepeater.count) {
                                root.focusSubRow(subRow.index + 1)
                            }
                            event.accepted = true
                        }
                        Keys.onReturnPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(subRow.modelData.page); event.accepted = true }
                        Keys.onEnterPressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(subRow.modelData.page); event.accepted = true }
                        Keys.onSpacePressed: (event) => { if (typeof bridge !== "undefined") bridge.selectPage(subRow.modelData.page); event.accepted = true }
                        Keys.onEscapePressed: (event) => { root.clearSearchAndBlur(); event.accepted = true }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 8
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    text: subRow.modelData.title
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: subRow.modelData.subtitle
                                    color: root.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Text {
                                text: "›"
                                color: root.pal.textSecondary
                                font.pixelSize: 14
                            }
                        }

                        MouseArea {
                            id: subArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.selectPage(subRow.modelData.page)
                        }
                    }
                }

                Text {
                    text: qsTr("No settings matching \"%1\"").arg(root.searchText)
                    color: root.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    visible: root.isSearching && navRepeater.count === 0 && subRepeater.count === 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 9
                    Layout.rightMargin: 9
                    Layout.topMargin: 12
                }
            }
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            text: qsTr("Tinexus Settings v%1").arg(
                      (typeof bridge !== "undefined" && bridge.appVersion && bridge.appVersion.length > 0)
                      ? bridge.appVersion : "0.1.0")
            color: root.pal.textSecondary
            font.family: "Inter"
            font.pixelSize: Theme.sp(10)
            opacity: 0.68
        }
    }
}
