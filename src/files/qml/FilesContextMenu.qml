// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesContextMenu.qml — Mockup-Matched Context Menu, Submenus & Color Tags
// ============================================================================
import QtQuick
import QtQuick.Layouts

Item {
    id: ctxRoot
    required property var appWin
    anchors.fill: parent
    z: 219

    property string openSubmenu: "" // "" | "view" | "sort"
    property real submenuAnchorY: 0

    Connections {
        target: appWin
        function onContextMenuVisibleChanged() {
            if (!appWin.contextMenuVisible) {
                ctxRoot.openSubmenu = "";
            }
        }
    }

    // Inline reusable MenuRow component for consistent icons + shortcut alignment
    component MenuRowItem: Rectangle {
        id: rowItem
        property string iconName: ""
        property string label: ""
        property string shortcutText: ""
        property bool destructive: false
        property bool positive: false
        property bool itemEnabled: true
        property bool hasSubmenu: false
        property bool boldLabel: false
        property bool isActiveCheck: false
        signal triggered()
        signal hovered()

        width: parent ? parent.width : 212
        height: 28
        radius: 6
        color: {
            if (!itemEnabled) return "transparent";
            if (rowMouse.containsMouse || (hasSubmenu && ((ctxRoot.openSubmenu === "view" && label === "View") || (ctxRoot.openSubmenu === "sort" && label === "Sort By")))) {
                if (destructive) return appWin.errorColor;
                if (positive) return appWin.successColor;
                return appWin.selectedBg;
            }
            return "transparent";
        }
        opacity: itemEnabled ? 1.0 : 0.42

        readonly property color fgColor: {
            if (rowMouse.containsMouse && itemEnabled && (destructive || positive)) return "#FFFFFF";
            if (destructive) return appWin.errorColor;
            if (positive) return appWin.successColor;
            return appWin.textPrimary;
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            TinexusVectorIcon {
                visible: rowItem.iconName.length > 0
                name: rowItem.iconName
                size: 14
                color: rowItem.destructive || rowItem.positive
                       ? rowItem.fgColor
                       : (rowItem.isActiveCheck ? appWin.accentColor : appWin.textSecondary)
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: rowItem.label
                color: rowItem.fgColor
                font.pixelSize: 12
                font.weight: rowItem.boldLabel ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                visible: rowItem.shortcutText.length > 0 && !rowItem.hasSubmenu
                text: rowItem.shortcutText
                color: (rowMouse.containsMouse && (rowItem.destructive || rowItem.positive)) ? "#FFFFFF" : appWin.textMuted
                font.pixelSize: 11
                Layout.alignment: Qt.AlignVCenter
            }

            TinexusVectorIcon {
                visible: rowItem.hasSubmenu
                name: "chevron-right-small"
                size: 11
                color: appWin.textMuted
                Layout.alignment: Qt.AlignVCenter
            }
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: rowItem.itemEnabled
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onEntered: rowItem.hovered()
            onClicked: rowItem.triggered()
        }
    }

    component MenuDivider: Rectangle {
        width: parent ? (parent.width - 12) : 200
        height: 1
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        color: appWin.borderSubtle
    }

    // Backdrop click catcher
    MouseArea {
        id: contextMenuBackdrop
        anchors.fill: parent
        visible: appWin.contextMenuVisible
        enabled: appWin.contextMenuVisible
        acceptedButtons: Qt.AllButtons
        z: 219
        onPressed: appWin.contextMenuVisible = false
    }

    Rectangle {
        id: contextMenu
        opacity: appWin.contextMenuVisible ? 1.0 : 0.0
        scale: appWin.contextMenuVisible ? 1.0 : 0.96
        transformOrigin: Item.TopLeft
        visible: opacity > 0.01 || appWin.contextMenuVisible
        width: 228
        height: Math.min(appWin.height - 16, ctxCol.implicitHeight + 10)
        // Flip near right and bottom window edges so menu always stays inside screen
        x: (appWin.contextMenuX + width + 8 > appWin.width)
           ? Math.max(8, appWin.contextMenuX - width)
           : Math.max(8, appWin.contextMenuX)
        y: (appWin.contextMenuY + height + 8 > appWin.height)
           ? Math.max(8, appWin.contextMenuY - height)
           : Math.max(8, appWin.contextMenuY)
        radius: 9
        color: appWin.menuBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 220
        Behavior on opacity { NumberAnimation { duration: appWin.contextMenuVisible ? 130 : 95; easing.type: appWin.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }
        Behavior on scale { NumberAnimation { duration: appWin.contextMenuVisible ? 140 : 95; easing.type: appWin.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property bool inTrash: typeof bridge !== "undefined" && bridge.isInTrash
        readonly property int selCount: typeof bridge !== "undefined" ? bridge.selectedCount : 0
        readonly property bool isMulti: !appWin.contextMenuIsBg && selCount > 1

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
        }

        Column {
            id: ctxCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 5
            spacing: 2

            // ── EMPTY AREA MENU (Mockup 4 + Trash empty area) ──────────────
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/new-folder"
                label: "New Folder"
                shortcutText: "Ctrl+Shift+N"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; appWin.newFolderDialogVisible = true; }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/new-file"
                label: "New File"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined" && bridge.createNewFile("Untitled.txt")) {
                        bridge.beginInlineRename(bridge.selectedPath);
                    }
                }
            }
            MenuDivider { visible: appWin.contextMenuIsBg && !contextMenu.inTrash }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/paste"
                label: "Paste"
                shortcutText: "Ctrl+V"
                itemEnabled: typeof bridge !== "undefined" && bridge.hasClipboard
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.pasteItem(); }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/undo"
                label: (typeof bridge !== "undefined" && bridge.canUndo && bridge.undoLabel !== "")
                       ? ("Undo " + bridge.undoLabel) : "Undo"
                shortcutText: "Ctrl+Z"
                itemEnabled: typeof bridge !== "undefined" && bridge.canUndo
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.undoLastAction(); }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && contextMenu.inTrash
                iconName: "actions/empty-trash"
                label: "Empty Trash"
                destructive: true
                boldLabel: true
                itemEnabled: typeof bridge !== "undefined" && bridge.itemCount > 0
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; appWin.requestEmptyTrash(); }
            }
            MenuDivider { visible: appWin.contextMenuIsBg }
            MenuRowItem {
                id: viewMenuTrigger
                visible: appWin.contextMenuIsBg
                iconName: "view-grid"
                label: "View"
                hasSubmenu: true
                onHovered: { ctxRoot.openSubmenu = "view"; ctxRoot.submenuAnchorY = y; }
                onTriggered: { ctxRoot.openSubmenu = "view"; ctxRoot.submenuAnchorY = y; }
            }
            MenuRowItem {
                id: sortMenuTrigger
                visible: appWin.contextMenuIsBg
                iconName: "sort"
                label: "Sort By"
                hasSubmenu: true
                onHovered: { ctxRoot.openSubmenu = "sort"; ctxRoot.submenuAnchorY = y; }
                onTriggered: { ctxRoot.openSubmenu = "sort"; ctxRoot.submenuAnchorY = y; }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg
                iconName: "refresh"
                label: "Refresh"
                shortcutText: "F5"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.refresh(); }
            }
            MenuDivider { visible: appWin.contextMenuIsBg }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/new-window"
                label: "Open in New Window"
                shortcutText: "Ctrl+N"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openNewWindow(appWin.contextMenuTarget); }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/terminal"
                label: "Open in Terminal"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openInTerminal(appWin.contextMenuTarget); }
            }
            MenuRowItem {
                visible: appWin.contextMenuIsBg
                iconName: "actions/info"
                label: "Properties"
                shortcutText: "Alt+Enter"
                onHovered: ctxRoot.openSubmenu = ""
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    appWin.openGetInfo(appWin.contextMenuTarget);
                }
            }

            // ── TRASH ITEM / MULTI-TRASH ACTIONS ───────────────────────────
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && contextMenu.inTrash
                iconName: "actions/restore"
                label: contextMenu.isMulti ? ("Restore " + contextMenu.selCount + " Items") : "Restore from Trash"
                positive: true
                boldLabel: true
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.isMulti) bridge.restoreSelected();
                        else bridge.restoreItem(appWin.contextMenuTarget);
                    }
                }
            }

            // ── SINGLE FILE / FOLDER ACTIONS (Mockups 5 & 6) ───────────────
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti
                iconName: "actions/open"
                label: "Open"
                shortcutText: "Enter"
                boldLabel: true
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openItem(appWin.contextMenuTarget, appWin.contextMenuIsDir); }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && !appWin.contextMenuIsDir
                iconName: "actions/open-with"
                label: "Open With..."
                onTriggered: {
                    var t = appWin.contextMenuTarget;
                    appWin.contextMenuVisible = false;
                    appWin.openOpenWithDialog(t);
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && appWin.contextMenuIsDir
                iconName: "actions/new-window"
                label: "Open in New Window"
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openNewWindow(appWin.contextMenuTarget); }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && appWin.contextMenuIsDir
                iconName: (typeof bridge !== "undefined" && bridge.isFavorite(appWin.contextMenuTarget)) ? "actions/favorite-remove" : "actions/favorite-add"
                label: (typeof bridge !== "undefined" && bridge.isFavorite(appWin.contextMenuTarget)) ? "Remove from Favorites" : "Add to Favorites"
                onTriggered: {
                    var tgt = appWin.contextMenuTarget;
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (bridge.isFavorite(tgt)) bridge.removeFavorite(tgt);
                        else bridge.addFavorite(tgt);
                    }
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && appWin.contextMenuIsDir
                iconName: "actions/terminal"
                label: "Open in Terminal"
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openInTerminal(appWin.contextMenuTarget); }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.isMulti
                iconName: "actions/preview"
                label: "Quick Look"
                shortcutText: "Space"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") bridge.selectItem(appWin.contextMenuTarget);
                    appWin.openQuickLook(appWin.contextMenuTarget);
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && !appWin.contextMenuIsDir && typeof bridge !== "undefined" && bridge.isArchiveFile(appWin.contextMenuTarget)
                iconName: "actions/extract"
                label: "Extract Here"
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.extractArchive(appWin.contextMenuTarget); }
            }
            MenuDivider { visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/cut"
                label: contextMenu.isMulti ? ("Cut (" + contextMenu.selCount + " items)") : "Cut"
                shortcutText: "Ctrl+X"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.isMulti) bridge.cutSelected();
                        else bridge.cutItem(appWin.contextMenuTarget);
                    }
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/copy"
                label: contextMenu.isMulti ? ("Copy (" + contextMenu.selCount + " items)") : "Copy"
                shortcutText: "Ctrl+C"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.isMulti) bridge.copySelected();
                        else bridge.copyItem(appWin.contextMenuTarget);
                    }
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/duplicate"
                label: contextMenu.isMulti ? ("Duplicate (" + contextMenu.selCount + " items)") : "Duplicate"
                shortcutText: "Ctrl+D"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.isMulti) bridge.duplicateSelected();
                        else bridge.duplicateItem(appWin.contextMenuTarget);
                    }
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg
                iconName: "actions/copy-path"
                label: contextMenu.isMulti ? "Copy Paths" : "Copy Path"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") bridge.copyPath(appWin.contextMenuTarget);
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti && appWin.contextMenuIsDir
                iconName: "actions/paste"
                label: "Paste Into Folder"
                itemEnabled: typeof bridge !== "undefined" && bridge.hasClipboard
                onTriggered: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.pasteItem(appWin.contextMenuTarget); }
            }
            MenuDivider { visible: !appWin.contextMenuIsBg && !contextMenu.inTrash }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !contextMenu.isMulti
                iconName: "actions/rename"
                label: "Rename"
                shortcutText: "F2"
                onTriggered: {
                    var target = appWin.contextMenuTarget;
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        bridge.beginInlineRename(target);
                    }
                }
            }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                iconName: "actions/compress"
                label: contextMenu.isMulti ? ("Compress (" + contextMenu.selCount + " items)") : "Compress"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.isMulti) bridge.compressToZip(bridge.selectedPaths);
                        else bridge.compressItem(appWin.contextMenuTarget);
                    }
                }
            }
            MenuDivider { visible: !appWin.contextMenuIsBg && !contextMenu.inTrash }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg
                iconName: contextMenu.inTrash ? "actions/empty-trash" : "actions/delete"
                label: contextMenu.inTrash
                       ? (contextMenu.isMulti ? ("Delete " + contextMenu.selCount + " Items Permanently") : "Delete Permanently")
                       : (contextMenu.isMulti ? ("Move " + contextMenu.selCount + " Items to Trash") : "Move to Trash")
                shortcutText: "Del"
                destructive: true
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") {
                        if (contextMenu.inTrash) {
                            if (contextMenu.isMulti) appWin.requestPermanentDeleteSelected();
                            else appWin.requestPermanentDeleteSingle(appWin.contextMenuTarget);
                        } else {
                            if (contextMenu.isMulti) bridge.deleteSelected();
                            else bridge.deleteItem(appWin.contextMenuTarget);
                        }
                    }
                }
            }
            MenuDivider { visible: !appWin.contextMenuIsBg && !contextMenu.isMulti }
            MenuRowItem {
                visible: !appWin.contextMenuIsBg && !contextMenu.isMulti
                iconName: "actions/info"
                label: "Properties"
                shortcutText: "Alt+Enter"
                onTriggered: {
                    appWin.contextMenuVisible = false;
                    if (typeof bridge !== "undefined") bridge.selectItem(appWin.contextMenuTarget);
                    appWin.openGetInfo(appWin.contextMenuTarget);
                }
            }

            // Color Tags Divider & Row
            MenuDivider { visible: !appWin.contextMenuIsBg && !contextMenu.inTrash }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                height: 28

                Repeater {
                    model: ["#FF453A", "#FF9F0A", "#FFD60A", "#30D158", "#0A84FF", "#BF5AF2", "#8E8E93"]
                    delegate: Rectangle {
                        width: 16; height: 16; radius: 8
                        color: modelData
                        anchors.verticalCenter: parent.verticalCenter

                        readonly property bool isApplied: {
                            if (typeof bridge === "undefined" || appWin.contextMenuTarget === "") return false;
                            void(bridge.tagRevision);
                            var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"];
                            return bridge.getTagForItem(appWin.contextMenuTarget) === tagNames[index];
                        }

                        border.color: isApplied ? appWin.textPrimary : (tagMouse.containsMouse ? appWin.textSecondary : "transparent")
                        border.width: isApplied ? 2 : 1.5

                        TinexusVectorIcon {
                            visible: isApplied
                            anchors.centerIn: parent
                            name: "check"
                            size: 9
                            color: "#FFFFFF"
                        }

                        MouseArea {
                            id: tagMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"];
                                    var tagName = tagNames[index];
                                    if (bridge.selectedCount > 1) {
                                        bridge.setTagOnSelected(tagName);
                                    } else if (appWin.contextMenuTarget !== "") {
                                        var current = bridge.getTagForItem(appWin.contextMenuTarget);
                                        if (current === tagName) bridge.setTagOnItem(appWin.contextMenuTarget, "");
                                        else bridge.setTagOnItem(appWin.contextMenuTarget, tagName);
                                    }
                                }
                                appWin.contextMenuVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── View / Sort Submenu (Flips Left or Up near Window Edges) ───────────
    Rectangle {
        id: subMenu
        visible: appWin.contextMenuVisible && ctxRoot.openSubmenu !== ""
        width: 176
        height: subCol.implicitHeight + 10
        x: (contextMenu.x + contextMenu.width + width + 8 > appWin.width)
           ? Math.max(8, contextMenu.x - width - 4)
           : Math.min(appWin.width - width - 8, contextMenu.x + contextMenu.width + 4)
        y: Math.max(8, Math.min(appWin.height - height - 8, contextMenu.y + ctxRoot.submenuAnchorY))
        radius: 9
        color: appWin.menuBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 221

        Column {
            id: subCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 5
            spacing: 2

            // View Mode choices
            Repeater {
                model: ctxRoot.openSubmenu === "view" ? [
                    { mode: 0, label: "Grid", icon: "view-grid", sc: "Ctrl+1" },
                    { mode: 1, label: "List", icon: "view-list", sc: "Ctrl+2" },
                    { mode: 2, label: "Columns", icon: "view-columns", sc: "Ctrl+3" },
                    { mode: 3, label: "Gallery", icon: "view-gallery", sc: "Ctrl+4" }
                ] : []

                delegate: MenuRowItem {
                    iconName: modelData.icon
                    label: modelData.label
                    shortcutText: modelData.sc
                    isActiveCheck: typeof bridge !== "undefined" && bridge.currentViewMode === modelData.mode
                    boldLabel: isActiveCheck
                    onTriggered: {
                        if (typeof bridge !== "undefined") bridge.currentViewMode = modelData.mode;
                        appWin.contextMenuVisible = false;
                    }
                }
            }

            // Sort By choices
            Repeater {
                model: ctxRoot.openSubmenu === "sort" ? [
                    { col: "name", label: "Name" },
                    { col: "modified", label: "Date Modified" },
                    { col: "size", label: "Size" },
                    { col: "kind", label: "Kind" }
                ] : []

                delegate: MenuRowItem {
                    iconName: (typeof bridge !== "undefined" && bridge.sortColumn === modelData.col) ? "check" : ""
                    label: modelData.label
                    isActiveCheck: typeof bridge !== "undefined" && bridge.sortColumn === modelData.col
                    boldLabel: isActiveCheck
                    onTriggered: {
                        if (typeof bridge !== "undefined") {
                            var asc = bridge.sortColumn !== modelData.col ? true : !bridge.sortAscending;
                            bridge.sortBy(modelData.col, asc);
                        }
                        appWin.contextMenuVisible = false;
                    }
                }
            }
        }
    }
}
