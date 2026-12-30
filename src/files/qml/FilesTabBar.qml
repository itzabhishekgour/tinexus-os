// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesTabBar.qml — Multi-Tab Bar & Single Unified Notification Banners
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ColumnLayout {
    id: tabBannerRoot
    required property var appWin

    Layout.fillWidth: true
    Layout.fillHeight: false
    Layout.preferredHeight: (tabBarContainer.showTabs ? 32 : 0)
        + (searchBanner.active ? 32 : 0)
        + (searchFilterBar.active ? 32 : 0)
        + (addressErrorBanner.active ? 30 : 0)
        + (opErrorBanner.active ? 32 : 0)
        + (trashBanner.active ? 34 : 0)
    Layout.maximumHeight: Layout.preferredHeight
    visible: Layout.preferredHeight > 0
    spacing: 0

    // ── 1A. Multi-Tab Bar (collapsed cleanly when only 1 tab is open) ────────
    Rectangle {
        id: tabBarContainer
        readonly property bool showTabs: typeof bridge !== "undefined" && bridge.tabCount > 1
        Layout.fillWidth: true
        Layout.preferredHeight: showTabs ? 32 : 0
        visible: showTabs
        clip: true
        color: appWin.sidebarBg

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: appWin.borderSubtle
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 6

            ListView {
                id: tabsListView
                Layout.fillWidth: true
                Layout.preferredHeight: 26
                Layout.alignment: Qt.AlignVCenter
                orientation: ListView.Horizontal
                spacing: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: typeof bridge !== "undefined" ? bridge.tabs : []

                add: appWin.motion.reduced ? null : tabAddTrans
                remove: appWin.motion.reduced ? null : tabRemoveTrans

                Transition {
                    id: tabAddTrans
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: appWin.motion.tabMs; easing.type: appWin.motion.ease }
                }
                Transition {
                    id: tabRemoveTrans
                    NumberAnimation { property: "opacity"; to: 0.0; duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease }
                }

                delegate: Rectangle {
                    id: tabDelegate
                    height: 26
                    width: Math.max(120, Math.min(220, (tabBarContainer.width - 56) / Math.max(1, (typeof bridge !== "undefined" ? bridge.tabCount : 1))))
                    radius: 6

                    readonly property bool isTabActive: modelData.isActive === true

                    color: isTabActive ? appWin.modalBg : (tabMouse.containsMouse ? appWin.hoverBg : "transparent")
                    Behavior on color { ColorAnimation { duration: appWin.motion.tabMs; easing.type: appWin.motion.ease } }
                    border.color: isTabActive ? appWin.borderSubtle : "transparent"
                    border.width: isTabActive ? 1 : 0

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        height: 2
                        radius: 1
                        color: appWin.accentColor
                        visible: tabDelegate.isTabActive
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 6
                        spacing: 6

                        TinexusVectorIcon {
                            name: "folder"
                            size: 13
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Text {
                            text: modelData.title
                            color: tabDelegate.isTabActive ? appWin.textPrimary : appWin.textSecondary
                            font.pixelSize: 11
                            font.bold: tabDelegate.isTabActive
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            visible: typeof bridge !== "undefined" && bridge.tabCount > 1
                            color: closeTabMouse.containsMouse ? appWin.pressBg : "transparent"
                            Layout.alignment: Qt.AlignVCenter

                            TinexusVectorIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 9
                                color: closeTabMouse.containsMouse ? appWin.textPrimary : appWin.textMuted
                            }

                            MouseArea {
                                id: closeTabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    mouse.accepted = true;
                                    if (typeof bridge !== "undefined") {
                                        bridge.closeTab(index);
                                    }
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: tabMouse
                        anchors.fill: parent
                        z: -1
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (typeof bridge === "undefined") return;
                            if (mouse.button === Qt.MiddleButton && bridge.tabCount > 1) {
                                bridge.closeTab(index);
                            } else {
                                bridge.switchTab(index);
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: newTabBtn
                width: 26
                height: 26
                radius: 6
                color: newTabMouse.pressed ? appWin.pressBg : (newTabMouse.containsMouse ? appWin.hoverBg : "transparent")
                border.color: newTabMouse.containsMouse ? appWin.borderSubtle : "transparent"
                border.width: 1
                Layout.alignment: Qt.AlignVCenter
                TinexusToolTip {
                    darkMode: appWin.isDark
                    visible: newTabMouse.containsMouse
                    text: "New Tab (Ctrl+T)"
                    delay: 400
                }

                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "plus"
                    size: 12
                    color: newTabMouse.containsMouse ? appWin.textPrimary : appWin.textSecondary
                }

                MouseArea {
                    id: newTabMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.createTab();
                        }
                    }
                }
            }
        }
    }

    // ── 1B. Unified Search Status Banner (Single, Non-Overlapping) ─────────
    Rectangle {
        id: searchBanner
        readonly property bool active: typeof bridge !== "undefined" && bridge.isSearching
        Layout.fillWidth: true
        Layout.preferredHeight: active ? 32 : 0
        visible: active
        clip: true
        color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.12)

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.28)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8

            TinexusVectorIcon {
                name: "search"
                size: 13
                color: appWin.accentColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: {
                    if (typeof bridge === "undefined") return "";
                    const scopeName = bridge.isThisComputer ? "Home" : bridge.currentDirName;
                    if (!bridge.isSearchFinished) {
                        return "Searching \"" + bridge.searchQuery + "\" in " + scopeName + " (" + bridge.searchResultCount + " found)...";
                    }
                    const suffix = bridge.searchTruncated ? " (showing first 400)" : "";
                    return "Searching \"" + bridge.searchQuery + "\" in " + scopeName + " — " +
                           (bridge.searchResultCount === 0 ? "No items found"
                                                           : (bridge.searchResultCount + (bridge.searchResultCount === 1 ? " item found" : " items found") + suffix));
                }
                textFormat: Text.PlainText
                color: appWin.textPrimary
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            Rectangle {
                width: 82
                height: 22
                radius: 5
                color: clearBannerMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                border.color: appWin.borderSubtle
                border.width: 1
                Layout.alignment: Qt.AlignVCenter

                Text {
                    anchors.centerIn: parent
                    text: "Clear Search"
                    color: appWin.textPrimary
                    font.pixelSize: 11
                }

                MouseArea {
                    id: clearBannerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.toolbarSearchDebounceTimer.stop();
                        appWin.toolbarSearchInput.text = "";
                        appWin.compactSearchOpen = false;
                        if (typeof bridge !== "undefined") {
                            bridge.clearSearch();
                        }
                        if (typeof appWin.focusViewport === "function") {
                            appWin.focusViewport();
                        }
                    }
                }
            }
        }
    }

    // ── 1B2. Search Filter Bar (Type / Size / Modified Date) ──────
    Rectangle {
        id: searchFilterBar
        readonly property bool active: typeof bridge !== "undefined" && bridge.isSearching
        Layout.fillWidth: true
        Layout.preferredHeight: active ? 32 : 0
        visible: active
        clip: true
        color: appWin.toolbarBg

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: appWin.borderSubtle
        }

        ScrollView {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AlwaysOff
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            Row {
                spacing: 6
                height: 32

                Repeater {
                    model: [
                        { key: "all", label: "All" },
                        { key: "folders", label: "Folders" },
                        { key: "images", label: "Images" },
                        { key: "documents", label: "Docs" },
                        { key: "media", label: "Media" },
                        { key: "archives", label: "Archives" }
                    ]
                    delegate: Rectangle {
                        readonly property bool chosen: typeof bridge !== "undefined" && bridge.searchTypeFilter === modelData.key
                        width: typeChipTxt.implicitWidth + 14
                        height: 22
                        radius: 6
                        anchors.verticalCenter: parent.verticalCenter
                        color: chosen ? appWin.accentColor : (tcMouse.containsMouse ? appWin.hoverBg : "transparent")
                        border.color: chosen ? appWin.accentColor : appWin.borderSubtle
                        border.width: 1
                        Text {
                            id: typeChipTxt
                            anchors.centerIn: parent
                            text: modelData.label
                            color: chosen ? appWin.accentBtnText : appWin.textSecondary
                            font.pixelSize: 10
                            font.weight: chosen ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            id: tcMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.setSearchFilters(modelData.key, bridge.searchSizeFilter, bridge.searchDateFilter)
                        }
                    }
                }

                Rectangle { width: 1; height: 16; anchors.verticalCenter: parent.verticalCenter; color: appWin.borderSubtle }

                Repeater {
                    model: [
                        { key: "any", label: "Any Size" },
                        { key: "small", label: "< 1 MB" },
                        { key: "medium", label: "1-50 MB" },
                        { key: "large", label: "> 50 MB" }
                    ]
                    delegate: Rectangle {
                        readonly property bool chosen: typeof bridge !== "undefined" && bridge.searchSizeFilter === modelData.key
                        width: sizeChipTxt.implicitWidth + 12
                        height: 22
                        radius: 6
                        anchors.verticalCenter: parent.verticalCenter
                        color: chosen ? appWin.accentColor : (scMouse.containsMouse ? appWin.hoverBg : "transparent")
                        border.color: chosen ? appWin.accentColor : appWin.borderSubtle
                        border.width: 1
                        Text {
                            id: sizeChipTxt
                            anchors.centerIn: parent
                            text: modelData.label
                            color: chosen ? appWin.accentBtnText : appWin.textSecondary
                            font.pixelSize: 10
                            font.weight: chosen ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            id: scMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.setSearchFilters(bridge.searchTypeFilter, modelData.key, bridge.searchDateFilter)
                        }
                    }
                }

                Rectangle { width: 1; height: 16; anchors.verticalCenter: parent.verticalCenter; color: appWin.borderSubtle }

                Repeater {
                    model: [
                        { key: "any", label: "Any Date" },
                        { key: "today", label: "Today" },
                        { key: "week", label: "7 Days" },
                        { key: "month", label: "30 Days" }
                    ]
                    delegate: Rectangle {
                        readonly property bool chosen: typeof bridge !== "undefined" && bridge.searchDateFilter === modelData.key
                        width: dateChipTxt.implicitWidth + 12
                        height: 22
                        radius: 6
                        anchors.verticalCenter: parent.verticalCenter
                        color: chosen ? appWin.accentColor : (dcMouse.containsMouse ? appWin.hoverBg : "transparent")
                        border.color: chosen ? appWin.accentColor : appWin.borderSubtle
                        border.width: 1
                        Text {
                            id: dateChipTxt
                            anchors.centerIn: parent
                            text: modelData.label
                            color: chosen ? appWin.accentBtnText : appWin.textSecondary
                            font.pixelSize: 10
                            font.weight: chosen ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            id: dcMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.setSearchFilters(bridge.searchTypeFilter, bridge.searchSizeFilter, modelData.key)
                        }
                    }
                }
            }
        }
    }

    // ── 1C. Address Error Banner (Visible on invalid path in Ctrl+L) ───────
    Rectangle {
        id: addressErrorBanner
        readonly property bool active: typeof bridge !== "undefined" && bridge.addressError !== ""
        Layout.fillWidth: true
        Layout.preferredHeight: active ? 30 : 0
        visible: active
        clip: true
        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.14)

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.35)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8

            Text {
                text: typeof bridge !== "undefined" ? bridge.addressError : ""
                color: appWin.errorColor
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }

            Text {
                text: "Dismiss"
                color: appWin.textSecondary
                font.pixelSize: 11
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { if (typeof bridge !== "undefined") bridge.clearAddressError(); }
                }
            }
        }
    }

    // ── 1C2. Operation Error Banner (Permission denied, disk full, etc.) ───
    Rectangle {
        id: opErrorBanner
        readonly property bool active: typeof bridge !== "undefined" && bridge.operationError !== ""
        Layout.fillWidth: true
        Layout.preferredHeight: active ? 32 : 0
        visible: active
        clip: true
        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.14)

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.35)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8

            TinexusVectorIcon {
                name: "actions/info"
                size: 14
                color: appWin.errorColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: typeof bridge !== "undefined" ? bridge.operationError : ""
                color: appWin.errorColor
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: "Dismiss"
                color: appWin.textSecondary
                font.pixelSize: 11
                Layout.alignment: Qt.AlignVCenter
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { if (typeof bridge !== "undefined") bridge.clearOperationError(); }
                }
            }
        }
    }

    // ── 1D. Trash Banner (Visible when browsing Trash) ─────────────────────
    Rectangle {
        id: trashBanner
        readonly property bool active: typeof bridge !== "undefined" && bridge.isInTrash
        Layout.fillWidth: true
        Layout.preferredHeight: active ? 34 : 0
        visible: active
        clip: true
        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.12)

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.30)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 10

            FileVectorIcon {
                iconKind: "folder"
                iconName: (typeof bridge !== "undefined" && bridge.itemCount > 0)
                          ? "folders/folder-trash-full"
                          : "folders/folder-trash"
                isDir: true
                iconSize: 16
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: "Trash — Right-click an item to restore or delete permanently"
                color: appWin.textPrimary
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            Rectangle {
                width: 88
                height: 24
                radius: 5
                visible: typeof bridge !== "undefined" && bridge.itemCount > 0
                color: emptyTrashMouse.containsMouse ? appWin.errorColor : Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.18)
                border.color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.45)
                border.width: 1
                Layout.alignment: Qt.AlignVCenter

                Text {
                    anchors.centerIn: parent
                    text: "Empty Trash"
                    color: emptyTrashMouse.containsMouse ? "#FFFFFF" : appWin.errorColor
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: emptyTrashMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.requestEmptyTrash();
                    }
                }
            }
        }
    }
}
