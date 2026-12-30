// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesSidebar.qml — Scrollable Left Favorites, Locations & Storage Sidebar
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: sidebarRoot
    objectName: "filesSidebar"
    required property var appWin

    readonly property int targetWidth: (typeof bridge !== "undefined") ? bridge.sidebarWidth : 204
    readonly property bool isCollapsed: (typeof bridge !== "undefined") && bridge.sidebarCollapsed === true
    readonly property real effectiveWidth: isCollapsed ? 0 : targetWidth
    Layout.preferredWidth: effectiveWidth
    Layout.minimumWidth: effectiveWidth
    Layout.maximumWidth: effectiveWidth
    Layout.fillHeight: true
    visible: width > 0.5 || !isCollapsed
    clip: true
    color: appWin.sidebarBg
    z: 10
    Behavior on Layout.preferredWidth { NumberAnimation { duration: resizeMouse.pressed ? 0 : appWin.motion.navMs; easing.type: appWin.motion.ease } }
    Behavior on Layout.minimumWidth { NumberAnimation { duration: resizeMouse.pressed ? 0 : appWin.motion.navMs; easing.type: appWin.motion.ease } }
    Behavior on Layout.maximumWidth { NumberAnimation { duration: resizeMouse.pressed ? 0 : appWin.motion.navMs; easing.type: appWin.motion.ease } }

    Rectangle {
        id: sidebarDivider
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: resizeMouse.pressed ? 2 : 1
        color: (resizeMouse.containsMouse || resizeMouse.pressed) ? appWin.accentColor : appWin.borderSubtle
        z: 5
        Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }
    }

    MouseArea {
        id: resizeMouse
        objectName: "sidebarResizeHandle"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -3
        width: 7
        z: 20
        enabled: !sidebarRoot.isCollapsed
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.SplitHCursor
        property real dragStartGlobalX: 0
        property int dragStartWidth: 204

        onPressed: function(mouse) {
            dragStartGlobalX = resizeMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y).x;
            dragStartWidth = sidebarRoot.targetWidth;
        }
        onPositionChanged: function(mouse) {
            if (!pressed || typeof bridge === "undefined") return;
            var curX = resizeMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y).x;
            var nextW = Math.round(dragStartWidth + (curX - dragStartGlobalX));
            bridge.setSidebarWidth(nextW);
        }
        onDoubleClicked: {
            if (typeof bridge !== "undefined") {
                bridge.resetSidebarWidth();
            }
        }
    }

    ScrollView {
        id: sidebarScroll
        anchors.fill: parent
        anchors.rightMargin: 1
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

                    // Collapsible Section Header
                    Rectangle {
                        id: sectionHeaderBtn
                        objectName: modelData.isHeader ? ("sidebarSection_" + String(modelData.sectionKey || modelData.label || "")) : ""
                        visible: modelData.isHeader
                        anchors.fill: parent
                        radius: 5
                        color: hdrMouse.containsMouse ? appWin.hoverBg : "transparent"
                        activeFocusOnTab: modelData.isHeader
                        border.color: activeFocus ? appWin.accentColor : "transparent"
                        border.width: activeFocus ? 1.5 : 0
                        Keys.onReturnPressed: if (typeof bridge !== "undefined" && modelData.sectionKey) bridge.toggleSidebarSection(modelData.sectionKey)
                        Keys.onEnterPressed: if (typeof bridge !== "undefined" && modelData.sectionKey) bridge.toggleSidebarSection(modelData.sectionKey)
                        Keys.onSpacePressed: if (typeof bridge !== "undefined" && modelData.sectionKey) bridge.toggleSidebarSection(modelData.sectionKey)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            TinexusVectorIcon {
                                name: modelData.isCollapsed === true ? "chevron-right-small" : "chevron-down"
                                size: 10
                                color: appWin.textMuted
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: appWin.textMuted
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }

                        MouseArea {
                            id: hdrMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined" && modelData.sectionKey) {
                                    bridge.toggleSidebarSection(modelData.sectionKey);
                                }
                            }
                        }
                    }

                    // Interactive Sidebar Item
                    Rectangle {
                        id: sidebarItemRect
                        visible: !modelData.isHeader
                        anchors.fill: parent
                        radius: 7
                        readonly property bool isCurrent: typeof bridge !== "undefined" && bridge.currentPath === modelData.path
                        readonly property bool isApplicationsItem: modelData.path === "tinexus://applications"
                        readonly property bool anyDragHover: sidebarDropTarget.activeDragHover || appDropTarget.activeAppDragHover
                        readonly property bool anyDropAllowed: appDropTarget.activeAppDragHover ? appDropTarget.appDropAllowed : sidebarDropTarget.dropAllowed
                        color: sidebarItemRect.anyDragHover
                               ? (sidebarItemRect.anyDropAllowed ? appWin.selectedBg : Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.16))
                               : (sidebarItemRect.isCurrent
                                  ? appWin.selectedBg
                                  : (sbMouse.pressed ? appWin.pressBg : (sbMouse.containsMouse ? appWin.hoverBg : "transparent")))
                        border.color: sidebarItemRect.anyDragHover
                                      ? (sidebarItemRect.anyDropAllowed ? appWin.accentColor : appWin.errorColor)
                                      : "transparent"
                        border.width: sidebarItemRect.anyDragHover ? 2 : 0
                        Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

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

                        // Dedicated drop target ONLY for the Applications sidebar item.
                        // Dropping an installable package here opens the confirmation window only;
                        // it never moves, copies, or deletes the original file.
                        DropArea {
                            id: appDropTarget
                            anchors.fill: parent
                            z: 3
                            enabled: !modelData.isHeader && sidebarItemRect.isApplicationsItem
                            property bool activeAppDragHover: false
                            property bool appDropAllowed: false

                            function firstInstallablePath(dragObj) {
                                if (typeof bridge === "undefined" || !sidebarRoot.appWin) return "";
                                var paths = sidebarRoot.appWin.extractDropPaths(dragObj);
                                if (!paths || paths.length !== 1) return "";
                                return bridge.isInstallablePackage(paths[0]) ? paths[0] : "";
                            }

                            onEntered: function(drag) {
                                var pkg = firstInstallablePath(drag);
                                activeAppDragHover = true;
                                appDropAllowed = pkg.length > 0;
                                if (pkg.length > 0) {
                                    drag.accept(Qt.CopyAction);
                                } else {
                                    drag.accepted = false;
                                }
                            }
                            onPositionChanged: function(drag) {
                                var pkg = firstInstallablePath(drag);
                                activeAppDragHover = true;
                                appDropAllowed = pkg.length > 0;
                                if (pkg.length > 0) {
                                    drag.accept(Qt.CopyAction);
                                } else {
                                    drag.accepted = false;
                                }
                            }
                            onExited: {
                                activeAppDragHover = false;
                                appDropAllowed = false;
                            }
                            onDropped: function(drop) {
                                var pkg = firstInstallablePath(drop);
                                activeAppDragHover = false;
                                appDropAllowed = false;
                                if (pkg.length > 0 && typeof bridge !== "undefined") {
                                    drop.accept(Qt.CopyAction);
                                    bridge.openAppInstaller(pkg);
                                } else {
                                    drop.accepted = false;
                                }
                            }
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
                                    if (sidebarItemRect.isApplicationsItem) {
                                        bridge.openApplicationsPage();
                                    } else if (modelData.canMount === true && modelData.deviceNode) {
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
                                TinexusToolTip {
                                    darkMode: appWin.isDark
                                    visible: mountMouse.containsMouse
                                    text: modelData.sizeStr && modelData.sizeStr.length > 0
                                          ? ("Mount " + modelData.label + " (" + modelData.sizeStr + ")")
                                          : ("Mount " + modelData.label)
                                    delay: 350
                                }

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
                                TinexusToolTip {
                                    darkMode: appWin.isDark
                                    visible: ejectMouse.containsMouse
                                    text: modelData.sizeStr && modelData.sizeStr.length > 0
                                          ? ("Eject " + modelData.label + " (" + modelData.sizeStr + ")")
                                          : ("Eject " + modelData.label)
                                    delay: 350
                                }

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
}
