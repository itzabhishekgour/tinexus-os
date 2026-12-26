// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: root
    width: 236
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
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

    property var navItems: [
        { name: "Network",            papirusIcon: "network-wireless",            fallbackIcon: "network-wireless-signal-excellent", page: 3 },
        { name: "Bluetooth",          papirusIcon: "bluetooth",                   fallbackIcon: "bluetooth", page: 8 },
        { name: "Sound",              papirusIcon: "preferences-desktop-sound",   fallbackIcon: "audio-volume-high", page: 1 },
        { name: "Appearance",         papirusIcon: "preferences-desktop-theme",   fallbackIcon: "display-brightness", page: 2 },
        { name: "RestInTray",         papirusIcon: "user-desktop",                fallbackIcon: "user-desktop", page: 10 },
        { name: "Displays",           papirusIcon: "preferences-desktop-display", fallbackIcon: "monitor-27in-16x9", page: 0 },
        { name: "Date & Time",        papirusIcon: "preferences-system-time",     fallbackIcon: "clock", page: 11 },
        { name: "Battery & Power",    papirusIcon: "battery-full-charged",        fallbackIcon: "battery-level-100", page: 4 },
        { name: "Users & Accounts",   papirusIcon: "system-users",                fallbackIcon: "system-users", page: 9 },
        { name: "Keyboard",           papirusIcon: "preferences-desktop-keyboard",fallbackIcon: "input-keyboard", page: 5 },
        { name: "Privacy & Security", papirusIcon: "preferences-system-privacy",  fallbackIcon: "polkit-shield-lock", page: 6 },
        { name: "General",            papirusIcon: "preferences-system",          fallbackIcon: "preferences-system", page: 7 }
    ]

    // Flush integrated sidebar layout (matching modern desktop OS sidebar)
    Item {
        id: sidebarContent
        anchors.fill: parent
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: 14
            anchors.bottomMargin: 12
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 10

            // ── Top Header: Drag Area & App Title ────────────────────────
            Item {
                Layout.fillWidth: true
                height: 24
                Layout.leftMargin: 2
                Layout.bottomMargin: 2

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
                        width: 20
                        height: 20
                        source: "image://tinexus/tinexus-settings"
                        sourceSize: Qt.size(20, 20)
                        fillMode: Image.PreserveAspectFit
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: "Settings"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Item { Layout.fillWidth: true }
                }
            }

            // ── Search Bar ───────────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 8
                color: root.pal.inputBg
                border.color: searchInput.activeFocus
                              ? root.acc.focus_ring
                              : root.pal.borderHairline
                border.width: searchInput.activeFocus ? 2 : 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 9
                    anchors.rightMargin: 9
                    spacing: 7

                    Image {
                        Layout.preferredWidth: 13
                        Layout.preferredHeight: 13
                        Layout.alignment: Qt.AlignVCenter
                        sourceSize.width: 13
                        sourceSize.height: 13
                        source: "image://tinexus/edit-find-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                        fillMode: Image.PreserveAspectFit
                        opacity: searchInput.activeFocus ? 1.0 : 0.78
                    }

                    TextInput {
                        id: searchInput
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        font.pixelSize: 12
                        color: root.pal.textPrimary
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            if (typeof bridge !== "undefined") {
                                bridge.setSearchQuery(text)
                            }
                            root.searchText = text
                        }
                        Keys.onEscapePressed: {
                            text = ""
                            if (typeof bridge !== "undefined") bridge.clearSearch()
                            root.searchText = ""
                        }
                        Keys.onReturnPressed: {
                            if (typeof bridge !== "undefined" && bridge.searchResults.length > 0) {
                                bridge.selectPage(bridge.searchResults[0].page)
                            }
                        }

                        Text {
                            anchors.fill: parent
                            text: "Search Settings"
                            color: root.pal.textSecondary
                            font.pixelSize: 12
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            visible: !searchInput.text && !searchInput.activeFocus
                        }
                    }

                    Text {
                        text: "×"
                        color: root.pal.textSecondary
                        font.pixelSize: 13
                        font.bold: true
                        visible: searchInput.text.length > 0

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                searchInput.text = ""
                                root.searchText = ""
                                if (typeof bridge !== "undefined") bridge.clearSearch()
                            }
                        }
                    }
                }
            }

            // ── Real User Profile Card ───────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 48
                radius: 8
                color: profileArea.containsMouse ? root.pal.hoverFill : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    spacing: 9

                    Rectangle {
                        width: 32
                        height: 32
                        radius: 16
                        color: root.acc.primary
                        border.color: root.pal.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: typeof bridge !== "undefined" ? bridge.userInitials : "TX"
                            color: root.acc.btn_text
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }

                    ColumnLayout {
                        spacing: 1
                        Layout.fillWidth: true

                        Text {
                            text: typeof bridge !== "undefined"
                                  ? ((bridge.currentUserRealName.length > 0 && bridge.currentUserRealName !== bridge.currentUserName)
                                     ? bridge.currentUserRealName
                                     : bridge.currentUserName)
                                  : "tinexus"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: "Local Account"
                            color: root.pal.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                MouseArea {
                    id: profileArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (typeof bridge !== "undefined") bridge.selectPage(9) // Users & Accounts
                }
            }

            // Hairline Divider
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: root.pal.borderSubtle
            }

            // ── Navigation Categories List with Papirus Icons ────────────
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    Text {
                        text: root.searchText.trim() ? "MATCHING CATEGORIES" : ""
                        color: root.acc.primary
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        visible: root.searchText.trim().length > 0
                        Layout.leftMargin: 6
                        Layout.topMargin: 2
                        Layout.bottomMargin: 4
                    }

                    Repeater {
                        id: navRepeater
                        model: {
                            if (typeof bridge !== "undefined") {
                                void(bridge.searchResults)
                            }
                            if (!root.searchText.trim()) return root.navItems
                            var filtered = []
                            for (var i = 0; i < root.navItems.length; ++i) {
                                var it = root.navItems[i]
                                if (typeof bridge !== "undefined" && bridge.isPageMatching(it.page)) {
                                    filtered.push(it)
                                } else if (it.name.toLowerCase().indexOf(root.searchText.toLowerCase()) !== -1) {
                                    filtered.push(it)
                                }
                            }
                            return filtered
                        }

                        delegate: Item {
                            id: navRowWrap
                            Layout.fillWidth: true
                            implicitHeight: 31
                            height: 31

                            readonly property bool isSelected: typeof bridge !== "undefined" && bridge.currentPage === modelData.page
                            readonly property int curPage: typeof bridge !== "undefined" ? bridge.currentPage : -1
                            readonly property bool nextIsSelected: (index + 1 < navRepeater.count) && (navRepeater.model[index + 1].page === curPage)

                            Rectangle {
                                id: itemDelegate
                                anchors.fill: parent
                                anchors.bottomMargin: 1
                                radius: 7

                                color: navRowWrap.isSelected
                                       ? root.acc.primary
                                       : (itemArea.pressed ? root.pal.pressedFill : (itemArea.containsMouse ? root.pal.hoverFill : "transparent"))

                                Behavior on color {
                                    ColorAnimation { duration: 120; easing.type: Easing.OutCubic }
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 9

                                    Image {
                                        id: navIcon
                                        width: 19
                                        height: 19
                                        property bool triedFallback: false
                                        source: "image://tinexus/" + modelData.papirusIcon
                                        sourceSize: Qt.size(19, 19)
                                        fillMode: Image.PreserveAspectFit
                                        onStatusChanged: {
                                            if (status === Image.Error && !triedFallback && modelData.fallbackIcon) {
                                                triedFallback = true
                                                source = "image://tinexus/" + modelData.fallbackIcon + "-symbolic?color=" + encodeURIComponent(navRowWrap.isSelected ? root.acc.btn_text : root.pal.textSecondary)
                                            }
                                        }
                                    }

                                    Text {
                                        text: modelData.name
                                        color: navRowWrap.isSelected ? root.acc.btn_text : root.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: navRowWrap.isSelected ? Font.DemiBold : Font.Normal
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        width: 16
                                        height: 16
                                        radius: 8
                                        color: root.pal.error
                                        visible: modelData.page === 6 && typeof bridge !== "undefined" && bridge.unverifiedAppsCount > 0

                                        Text {
                                            anchors.centerIn: parent
                                            text: typeof bridge !== "undefined" ? bridge.unverifiedAppsCount : ""
                                            color: "#ffffff"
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
                                    onClicked: if (typeof bridge !== "undefined") bridge.selectPage(modelData.page)
                                }
                            }

                            // Subtle inset hairline divider separating sidebar tabs
                            Rectangle {
                                visible: (index < navRepeater.count - 1) && !navRowWrap.isSelected && !navRowWrap.nextIsSelected
                                anchors.left: parent.left
                                anchors.leftMargin: 36
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.pal.borderSubtle
                            }
                        }
                    }

                    // Sub-Setting Matches Section when searching
                    Text {
                        text: (root.searchText.trim() && typeof bridge !== "undefined" && bridge.searchResults.length > 0) ? "MATCHED SETTINGS" : ""
                        color: root.pal.textSecondary
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        visible: text.length > 0
                        Layout.leftMargin: 6
                        Layout.topMargin: 8
                        Layout.bottomMargin: 2
                    }

                    Repeater {
                        model: (root.searchText.trim() && typeof bridge !== "undefined") ? bridge.searchResults : []

                        delegate: Rectangle {
                            Layout.fillWidth: true
                            height: 40
                            radius: 8
                            color: subArea.pressed ? root.pal.pressedFill : (subArea.containsMouse ? root.pal.hoverFill : "transparent")
                            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1

                                    Text {
                                        text: modelData.title
                                        color: root.pal.textPrimary
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: modelData.subtitle
                                        color: root.pal.textSecondary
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
                                onClicked: bridge.selectPage(modelData.page)
                            }
                        }
                    }

                    Text {
                        text: "No settings matching \"" + root.searchText + "\""
                        color: root.pal.textSecondary
                        font.pixelSize: 11
                        visible: root.searchText.trim().length > 0 && typeof bridge !== "undefined" && bridge.searchResults.length === 0
                        Layout.leftMargin: 10
                        Layout.topMargin: 12
                    }
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Tinexus Settings v" + ((typeof bridge !== "undefined" && bridge.appVersion && bridge.appVersion.length > 0) ? bridge.appVersion : "0.1.0")
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(11)
            }
        }
    }
}
