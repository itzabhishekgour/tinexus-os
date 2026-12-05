// ============================================================================
// FilesTabBar.qml — Multi-Tab Bar & Notification Banners (Search/Address/Trash)
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: tabBannerRoot
    required property var appWin

    Layout.fillWidth: true
    spacing: 0

    // ── 1A. Multi-Tab Bar (Phase 4: Multi-Tab Navigation) ───────
    Rectangle {
        id: tabBarContainer
        Layout.fillWidth: true
        height: 36
        color: appWin.sidebarBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 21

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 6

            // Scrollable Tabs ListView
            ListView {
                id: tabsListView
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                Layout.alignment: Qt.AlignVCenter
                orientation: ListView.Horizontal
                spacing: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: typeof bridge !== "undefined" ? bridge.tabs : []

                delegate: Rectangle {
                    id: tabDelegate
                    height: 28
                    width: Math.max(130, Math.min(220, (tabBarContainer.width - 60) / Math.max(1, (typeof bridge !== "undefined" ? bridge.tabCount : 1))))
                    radius: 6

                    readonly property bool isTabActive: modelData.isActive === true

                    color: isTabActive ? appWin.modalBg : (tabMouse.containsMouse ? appWin.hoverBg : "transparent")
                    border.color: isTabActive ? Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.5) : (tabMouse.containsMouse ? appWin.borderSubtle : "transparent")
                    border.width: 1

                    // Active indicator accent bar at the bottom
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
                            color: tabDelegate.isTabActive ? appWin.accentColor : appWin.textMuted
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

                        // Close Tab Button
                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            color: closeTabMouse.containsMouse ? appWin.pressBg : "transparent"
                            visible: tabDelegate.isTabActive || tabMouse.containsMouse
                            Layout.alignment: Qt.AlignVCenter
                            z: 2

                            TinexusVectorIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 8
                                color: closeTabMouse.containsMouse ? appWin.errorColor : appWin.textMuted
                            }

                            MouseArea {
                                id: closeTabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.closeTab(modelData.index);
                                    }
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: tabMouse
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (typeof bridge === "undefined") return;
                            if (mouse.button === Qt.MiddleButton) {
                                bridge.closeTab(modelData.index);
                            } else {
                                bridge.switchTab(modelData.index);
                            }
                        }
                    }
                }
            }

            // New Tab Button (+)
            Rectangle {
                width: 26
                height: 26
                radius: 6
                color: newTabMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                border.color: appWin.borderSubtle
                border.width: 1
                Layout.alignment: Qt.AlignVCenter

                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "plus"
                    size: 11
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

    // ── 1B. Search Status Banner (Visible when searching) ────────
    Rectangle {
        Layout.fillWidth: true
        height: (typeof bridge !== "undefined" && bridge.isSearching) ? 32 : 0
        visible: height > 0
        clip: true
        color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.12)
        border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.30)
        border.width: 1
        z: 19

        Behavior on height {
            NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 10

            TinexusVectorIcon {
                name: "search"
                size: 13
                color: appWin.accentColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: typeof bridge !== "undefined"
                      ? ("Searching in \"" + bridge.currentDirName + "\" — " + (bridge.searchResultCount === 0 ? "No items found" : (bridge.searchResultCount + " item" + (bridge.searchResultCount === 1 ? "" : "s") + " found")))
                      : ""
                color: appWin.textPrimary
                font.pixelSize: 12
                font.bold: true
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            Rectangle {
                width: 82
                height: 22
                radius: 4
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
                        appWin.toolbarSearchInput.text = "";
                        if (typeof bridge !== "undefined") {
                            bridge.clearSearch();
                        }
                    }
                }
            }
        }
    }

    // ── 1B. Address Error Banner (Visible on invalid path in Ctrl+L) ─
    Rectangle {
        Layout.fillWidth: true
        height: (typeof bridge !== "undefined" && bridge.addressError !== "") ? 30 : 0
        visible: height > 0
        clip: true
        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.14)
        border.color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.35)
        border.width: 1
        z: 20

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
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

    // ── 1C. Trash Banner (Visible when browsing Trash) ───────────
    Rectangle {
        Layout.fillWidth: true
        height: (typeof bridge !== "undefined" && bridge.isInTrash) ? 34 : 0
        visible: height > 0
        clip: true
        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.12)
        border.color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.30)
        border.width: 1
        z: 19

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 10

            FileVectorIcon {
                iconKind: "file"
                iconName: "user-trash"
                isDir: true
                iconSize: 16
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: "Trash — Right-click an item to restore or delete permanently"
                color: appWin.textPrimary
                font.pixelSize: 12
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
