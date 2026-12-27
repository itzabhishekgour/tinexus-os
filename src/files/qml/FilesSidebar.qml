// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesSidebar.qml — Scrollable Left Favorites, Locations & Storage Sidebar
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: sidebarRoot
    required property var appWin

    Layout.preferredWidth: 204
    Layout.minimumWidth: 204
    Layout.maximumWidth: 204
    Layout.fillHeight: true
    color: appWin.sidebarBg

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: appWin.borderSubtle
    }

    ScrollView {
        id: sidebarScroll
        anchors.fill: parent
        anchors.rightMargin: 1
        anchors.bottomMargin: 36
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        contentWidth: availableWidth
        contentHeight: sidebarCol.implicitHeight + 16

        Column {
            id: sidebarCol
            x: 8
            y: 8
            width: Math.max(100, sidebarScroll.availableWidth - 16)
            spacing: 1

            Repeater {
                model: typeof bridge !== "undefined" ? bridge.sidebarLocations : []

                delegate: Item {
                    width: sidebarCol.width
                    height: modelData.isHeader ? 22 : 28

                    // Section Header
                    Text {
                        visible: modelData.isHeader
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        color: appWin.textMuted
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    // Interactive Sidebar Item
                    Rectangle {
                        id: sidebarItemRect
                        visible: !modelData.isHeader
                        anchors.fill: parent
                        radius: 7
                        readonly property bool isCurrent: typeof bridge !== "undefined" && bridge.currentPath === modelData.path
                        color: sidebarDropTarget.activeDragHover
                               ? (sidebarDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.16))
                               : (sidebarItemRect.isCurrent
                                  ? appWin.selectedBg
                                  : (sbMouse.pressed ? appWin.pressBg : (sbMouse.containsMouse ? appWin.hoverBg : "transparent")))
                        border.color: sidebarDropTarget.activeDragHover
                                      ? (sidebarDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                                      : "transparent"
                        border.width: sidebarDropTarget.activeDragHover ? 2 : 0
                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                        FolderDropTarget {
                            id: sidebarDropTarget
                            anchors.fill: parent
                            z: 2
                            enabled: !modelData.isHeader && Boolean(modelData.path && modelData.path.length > 0 && !String(modelData.path).startsWith("tinexus://"))
                            appWin: sidebarRoot.appWin
                            targetPath: modelData.path || ""
                            enableSpringLoad: modelData.iconName !== "sidebar/trash"
                            useSpringOpenItem: false
                        }

                        MouseArea {
                            id: sbMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                appWin.closeAllToolbarPopups();
                                appWin.contextMenuVisible = false;
                                if (typeof bridge !== "undefined") {
                                    if (modelData.canMount === true && modelData.deviceNode) {
                                        bridge.mountDevice(modelData.deviceNode);
                                    } else if (modelData.path) {
                                        bridge.cd(modelData.path);
                                    }
                                }
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 6
                            spacing: 8

                            FileVectorIcon {
                                iconKind: modelData.iconKind || "sidebar"
                                iconName: modelData.iconName ? modelData.iconName : "sidebar/home"
                                isDir: false
                                iconSize: 16
                                tintColor: sidebarItemRect.isCurrent ? appWin.accentColor : appWin.textSecondary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                text: modelData.label
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: sidebarItemRect.isCurrent ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                            }

                            // Compact hover controls to reorder/remove Favorites
                            Row {
                                visible: modelData.isFavoriteItem === true &&
                                         (sbMouse.containsMouse || favUpMouse.containsMouse || favDownMouse.containsMouse || favRmMouse.containsMouse)
                                spacing: 2
                                Layout.alignment: Qt.AlignVCenter

                                Rectangle {
                                    visible: modelData.canMoveUp === true
                                    width: 16; height: 16; radius: 4
                                    color: favUpMouse.containsMouse ? appWin.hoverBg : "transparent"
                                    Text { anchors.centerIn: parent; text: "↑"; font.pixelSize: 10; color: appWin.textSecondary }
                                    MouseArea {
                                        id: favUpMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) { mouse.accepted = true; if (typeof bridge !== "undefined") bridge.moveFavoritePath(modelData.path, -1); }
                                    }
                                }
                                Rectangle {
                                    visible: modelData.canMoveDown === true
                                    width: 16; height: 16; radius: 4
                                    color: favDownMouse.containsMouse ? appWin.hoverBg : "transparent"
                                    Text { anchors.centerIn: parent; text: "↓"; font.pixelSize: 10; color: appWin.textSecondary }
                                    MouseArea {
                                        id: favDownMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) { mouse.accepted = true; if (typeof bridge !== "undefined") bridge.moveFavoritePath(modelData.path, 1); }
                                    }
                                }
                                Rectangle {
                                    visible: modelData.canRemove === true
                                    width: 16; height: 16; radius: 4
                                    color: favRmMouse.containsMouse ? appWin.hoverBg : "transparent"
                                    TinexusVectorIcon { anchors.centerIn: parent; name: "close"; size: 9; color: favRmMouse.containsMouse ? appWin.errorColor : appWin.textMuted }
                                    MouseArea {
                                        id: favRmMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) { mouse.accepted = true; if (typeof bridge !== "undefined") bridge.removeFavorite(modelData.path); }
                                    }
                                }
                            }

                            // 1-click Mount button for unmounted removable drives
                            Rectangle {
                                visible: modelData.canMount === true
                                width: 20
                                height: 20
                                radius: 5
                                Layout.alignment: Qt.AlignVCenter
                                color: mountMouse.pressed ? appWin.pressBg : (mountMouse.containsMouse ? appWin.hoverBg : "transparent")
                                ToolTip.visible: mountMouse.containsMouse
                                ToolTip.text: modelData.sizeStr && modelData.sizeStr.length > 0
                                              ? ("Mount " + modelData.label + " (" + modelData.sizeStr + ")")
                                              : ("Mount " + modelData.label)
                                ToolTip.delay: 350

                                TinexusVectorIcon {
                                    anchors.centerIn: parent
                                    name: "actions/mount"
                                    size: 13
                                    color: mountMouse.containsMouse ? appWin.accentColor : appWin.textSecondary
                                }

                                MouseArea {
                                    id: mountMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        mouse.accepted = true;
                                        if (typeof bridge !== "undefined" && modelData.deviceNode) {
                                            bridge.mountDevice(modelData.deviceNode);
                                        }
                                    }
                                }
                            }

                            // 1-click safe Eject button for removable external drives
                            Rectangle {
                                visible: modelData.canEject === true
                                width: 20
                                height: 20
                                radius: 5
                                Layout.alignment: Qt.AlignVCenter
                                color: ejectMouse.pressed
                                       ? appWin.pressBg
                                       : (ejectMouse.containsMouse ? appWin.hoverBg : "transparent")
                                ToolTip.visible: ejectMouse.containsMouse
                                ToolTip.text: modelData.sizeStr && modelData.sizeStr.length > 0
                                              ? ("Eject " + modelData.label + " (" + modelData.sizeStr + ")")
                                              : ("Eject " + modelData.label)
                                ToolTip.delay: 350

                                TinexusVectorIcon {
                                    anchors.centerIn: parent
                                    name: "eject"
                                    size: 13
                                    color: ejectMouse.containsMouse ? appWin.textPrimary : appWin.textSecondary
                                }

                                MouseArea {
                                    id: ejectMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        mouse.accepted = true;
                                        if (typeof bridge !== "undefined") {
                                            bridge.ejectDevice(modelData.path, modelData.deviceNode ? modelData.deviceNode : "");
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

    // Compact bottom entry for About Files (always reachable at every window width)
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: 1
        anchors.bottom: parent.bottom
        height: 36
        color: "transparent"

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: appWin.borderSubtle
        }

        Rectangle {
            id: aboutBtnRect
            readonly property bool isActive: typeof bridge !== "undefined" && bridge.isAboutPage
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            anchors.topMargin: 5
            anchors.bottomMargin: 4
            radius: 7
            color: aboutBtnRect.isActive
                   ? appWin.selectedBg
                   : (aboutSbMouse.pressed ? appWin.pressBg : (aboutSbMouse.containsMouse ? appWin.hoverBg : "transparent"))

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8

                TinexusVectorIcon {
                    name: "actions/info"
                    size: 15
                    color: aboutBtnRect.isActive ? appWin.accentColor : appWin.textSecondary
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: "About Files"
                    color: aboutBtnRect.isActive ? appWin.textPrimary : appWin.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: aboutBtnRect.isActive ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                }
            }

            MouseArea {
                id: aboutSbMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    appWin.closeAllToolbarPopups();
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") bridge.cd("tinexus://about");
                }
            }
        }
    }
}
