// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesContextMenu.qml — Files App Context Menu built on shared TinexusContextMenu
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: ctxRoot
    required property var appWin
    anchors.fill: parent
    z: 219

    readonly property bool inTrash: typeof bridge !== "undefined" && bridge.isInTrash
    readonly property int selCount: typeof bridge !== "undefined" ? bridge.selectedCount : 0
    readonly property bool isMulti: !appWin.contextMenuIsBg && selCount > 1

    TinexusContextMenu {
        id: sharedMenu
        menuOpen: appWin.contextMenuVisible
        anchorX: appWin.contextMenuX
        anchorY: appWin.contextMenuY
        darkMode: appWin.isDark
        accentColor: appWin.accentColor
        accentBtnText: appWin.accentBtnText
        compositorBlurActive: false
        showFooter: !appWin.contextMenuIsBg && !ctxRoot.inTrash
        onCloseRequested: appWin.contextMenuVisible = false

        iconDelegate: Component {
            TinexusVectorIcon {
                property string iconName: ""
                property color iconColor: appWin.textSecondary
                property real iconSize: 14
                name: iconName
                size: iconSize
                color: iconColor
            }
        }

        items: {
            if (!appWin.contextMenuVisible) return [];
            var list = [];
            const hasBridge = (typeof bridge !== "undefined");
            const viewMode = hasBridge ? bridge.currentViewMode : 0;
            const sortCol = hasBridge ? bridge.sortColumn : "name";
            const sortAsc = hasBridge ? bridge.sortAscending : true;
            const inTrash = ctxRoot.inTrash;
            const selCount = ctxRoot.selCount;
            const isMulti = ctxRoot.isMulti;

            if (appWin.contextMenuIsBg) {
                if (!inTrash) {
                    list.push({ id: "newFolder", label: "New Folder", icon: "actions/new-folder", shortcut: "Ctrl+Shift+N" });
                    list.push({ id: "newFile", label: "New File", icon: "actions/new-file" });
                    list.push({ separator: true });
                    list.push({ id: "paste", label: "Paste", icon: "actions/paste", shortcut: "Ctrl+V", enabled: hasBridge && bridge.hasClipboard });
                    list.push({ id: "undo", label: (hasBridge && bridge.canUndo && bridge.undoLabel !== "") ? ("Undo " + bridge.undoLabel) : "Undo", icon: "actions/undo", shortcut: "Ctrl+Z", enabled: hasBridge && bridge.canUndo });
                } else {
                    list.push({ id: "emptyTrash", label: "Empty Trash", icon: "actions/empty-trash", danger: true, bold: true, enabled: hasBridge && bridge.itemCount > 0 });
                }
                list.push({ separator: true });
                list.push({
                    id: "view",
                    label: "View",
                    icon: "view-grid",
                    submenu: [
                        { id: "view:0", label: "Grid", icon: "view-grid", shortcut: "Ctrl+1", checked: viewMode === 0, bold: viewMode === 0 },
                        { id: "view:1", label: "List", icon: "view-list", shortcut: "Ctrl+2", checked: viewMode === 1, bold: viewMode === 1 },
                        { id: "view:2", label: "Columns", icon: "view-columns", shortcut: "Ctrl+3", checked: viewMode === 2, bold: viewMode === 2 },
                        { id: "view:3", label: "Gallery", icon: "view-gallery", shortcut: "Ctrl+4", checked: viewMode === 3, bold: viewMode === 3 }
                    ]
                });
                list.push({
                    id: "sort",
                    label: "Sort By",
                    icon: "sort",
                    submenu: [
                        { id: "sort:name", label: "Name" + (sortCol === "name" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "name", bold: sortCol === "name" },
                        { id: "sort:modified", label: "Date Modified" + (sortCol === "modified" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "modified", bold: sortCol === "modified" },
                        { id: "sort:size", label: "Size" + (sortCol === "size" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "size", bold: sortCol === "size" },
                        { id: "sort:kind", label: "Kind" + (sortCol === "kind" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "kind", bold: sortCol === "kind" }
                    ]
                });
                list.push({ id: "refresh", label: "Refresh", icon: "refresh", shortcut: "F5" });
                list.push({ separator: true });
                if (!inTrash) {
                    list.push({ id: "newWindow", label: "Open in New Window", icon: "actions/new-window", shortcut: "Ctrl+N" });
                    list.push({ id: "terminal", label: "Open in Terminal", icon: "actions/terminal" });
                }
                list.push({ id: "properties", label: "Properties", icon: "actions/info", shortcut: "Alt+Enter" });
            } else {
                if (inTrash) {
                    list.push({ id: "restore", label: isMulti ? ("Restore " + selCount + " Items") : "Restore from Trash", icon: "actions/restore", positive: true, bold: true });
                }
                if (!inTrash && !isMulti) {
                    list.push({ id: "open", label: "Open", icon: "actions/open", shortcut: "Enter", bold: true });
                    if (!appWin.contextMenuIsDir) {
                        list.push({ id: "openWith", label: "Open With...", icon: "actions/open-with" });
                    } else {
                        list.push({ id: "newWindowTarget", label: "Open in New Window", icon: "actions/new-window" });
                        const isFav = hasBridge && bridge.isFavorite(appWin.contextMenuTarget);
                        list.push({ id: "toggleFav", label: isFav ? "Remove from Favorites" : "Add to Favorites", icon: isFav ? "actions/favorite-remove" : "actions/favorite-add" });
                        list.push({ id: "terminalTarget", label: "Open in Terminal", icon: "actions/terminal" });
                    }
                }
                if (!inTrash && isMulti) {
                    const allDirs = hasBridge && bridge.areAllSelectedDirs();
                    const allArchives = hasBridge && bridge.areAllSelectedArchives();
                    const allFavs = allDirs && bridge.areAllSelectedFavorites();
                    list.push({ id: "openSelected", label: "Open (" + selCount + " items)", icon: "actions/open", bold: true });
                    if (allDirs) {
                        list.push({ id: "openInTabs", label: "Open in New Tabs", icon: "actions/new-window" });
                        list.push({ id: "toggleFavSelected", label: allFavs ? "Remove from Favorites" : "Add to Favorites", icon: allFavs ? "actions/favorite-remove" : "actions/favorite-add" });
                    }
                    if (allArchives) {
                        list.push({ id: "extractSelected", label: "Extract (" + selCount + " archives)", icon: "actions/extract" });
                    }
                    list.push({ separator: true });
                }
                if (!isMulti) {
                    list.push({ id: "quickLook", label: "Quick Look", icon: "actions/preview", shortcut: "Space" });
                    if (!inTrash && !appWin.contextMenuIsDir && hasBridge && bridge.isInstallablePackage(appWin.contextMenuTarget)) {
                        list.push({ id: "install", label: "Install", icon: "actions/open", bold: false });
                    }
                    if (!inTrash && !appWin.contextMenuIsDir && hasBridge && bridge.isArchiveFile(appWin.contextMenuTarget)) {
                        list.push({ id: "extract", label: "Extract Here", icon: "actions/extract" });
                    }
                    list.push({ separator: true });
                }
                if (!inTrash) {
                    list.push({ id: "cut", label: isMulti ? ("Cut (" + selCount + " items)") : "Cut", icon: "actions/cut", shortcut: "Ctrl+X" });
                    list.push({ id: "copy", label: isMulti ? ("Copy (" + selCount + " items)") : "Copy", icon: "actions/copy", shortcut: "Ctrl+C" });
                    list.push({ id: "duplicate", label: isMulti ? ("Duplicate (" + selCount + " items)") : "Duplicate", icon: "actions/duplicate", shortcut: "Ctrl+D" });
                }
                list.push({ id: "copyPath", label: isMulti ? "Copy Paths" : "Copy Path", icon: "actions/copy-path" });
                if (!inTrash && !isMulti && appWin.contextMenuIsDir) {
                    list.push({ id: "pasteInto", label: "Paste Into Folder", icon: "actions/paste", enabled: hasBridge && bridge.hasClipboard });
                }
                if (!inTrash) {
                    list.push({ separator: true });
                    if (!isMulti) {
                        list.push({ id: "rename", label: "Rename", icon: "actions/rename", shortcut: "F2" });
                    }
                    list.push({ id: "compress", label: isMulti ? ("Compress (" + selCount + " items)") : "Compress", icon: "actions/compress" });
                    list.push({ separator: true });
                }
                list.push({
                    id: "delete",
                    label: inTrash
                           ? (isMulti ? ("Delete " + selCount + " Items Permanently") : "Delete Permanently")
                           : (isMulti ? ("Move " + selCount + " Items to Trash") : "Move to Trash"),
                    icon: inTrash ? "actions/empty-trash" : "actions/delete",
                    shortcut: "Del",
                    danger: true
                });
                if (!inTrash && isMulti) {
                    list.push({
                        id: "deletePermanent",
                        label: "Delete " + selCount + " Items Permanently...",
                        icon: "actions/empty-trash",
                        shortcut: "Shift+Del",
                        danger: true
                    });
                }
                list.push({ separator: true });
                list.push({ id: "properties", label: isMulti ? ("Properties (" + selCount + " items)") : "Properties", icon: "actions/info", shortcut: "Alt+Enter" });
            }
            return list;
        }

        onItemTriggered: function(itemId) {
            if (typeof bridge === "undefined") return;
            if (itemId.indexOf("view:") === 0) {
                bridge.currentViewMode = parseInt(itemId.slice(5), 10);
                return;
            }
            if (itemId.indexOf("sort:") === 0) {
                const col = itemId.slice(5);
                const asc = bridge.sortColumn !== col ? true : !bridge.sortAscending;
                bridge.sortBy(col, asc);
                return;
            }
            const tgt = appWin.contextMenuTarget;
            switch (itemId) {
            case "newFolder":
                appWin.newFolderTargetDir = tgt;
                appWin.newFolderDialogVisible = true;
                break;
            case "newFile":
                if (bridge.createNewFileIn(tgt, "Untitled.txt")) bridge.beginInlineRename(bridge.selectedPath);
                break;
            case "paste": bridge.pasteItem(tgt); break;
            case "pasteInto": bridge.pasteItem(tgt); break;
            case "undo": bridge.undoLastAction(); break;
            case "emptyTrash": appWin.requestEmptyTrash(); break;
            case "refresh": bridge.refresh(); break;
            case "newWindow": bridge.openNewWindow(tgt); break;
            case "newWindowTarget": bridge.openNewWindow(tgt); break;
            case "terminal": bridge.openInTerminal(tgt); break;
            case "terminalTarget": bridge.openInTerminal(tgt); break;
            case "restore":
                if (ctxRoot.isMulti) bridge.restoreSelected();
                else bridge.restoreItem(tgt);
                break;
            case "open": bridge.openItem(tgt, appWin.contextMenuIsDir); break;
            case "openSelected": bridge.openSelected(); break;
            case "openInTabs": bridge.openSelectedInNewTabs(); break;
            case "extractSelected": bridge.extractSelectedArchives(); break;
            case "toggleFavSelected":
                if (bridge.areAllSelectedFavorites()) bridge.removeSelectedFromFavorites();
                else bridge.addSelectedToFavorites();
                break;
            case "openWith": appWin.openOpenWithDialog(tgt); break;
            case "toggleFav":
                if (bridge.isFavorite(tgt)) bridge.removeFavorite(tgt);
                else bridge.addFavorite(tgt);
                break;
            case "quickLook":
                bridge.selectItem(tgt);
                appWin.openQuickLook(tgt);
                break;
            case "install": bridge.openAppInstaller(tgt); break;
            case "extract": bridge.extractArchive(tgt); break;
            case "cut":
                if (ctxRoot.isMulti) bridge.cutSelected();
                else bridge.cutItem(tgt);
                break;
            case "copy":
                if (ctxRoot.isMulti) bridge.copySelected();
                else bridge.copyItem(tgt);
                break;
            case "duplicate":
                if (ctxRoot.isMulti) bridge.duplicateSelected();
                else bridge.duplicateItem(tgt);
                break;
            case "copyPath": bridge.copyPath(tgt); break;
            case "rename": bridge.beginInlineRename(tgt); break;
            case "compress":
                if (ctxRoot.isMulti) bridge.compressToZip(bridge.selectedPaths);
                else bridge.compressItem(tgt);
                break;
            case "delete":
                if (ctxRoot.inTrash) {
                    if (ctxRoot.isMulti) appWin.requestPermanentDeleteSelected();
                    else appWin.requestPermanentDeleteSingle(tgt);
                } else {
                    if (ctxRoot.isMulti) bridge.deleteSelected();
                    else bridge.deleteItem(tgt);
                }
                break;
            case "deletePermanent":
                appWin.requestPermanentDeleteSelected();
                break;
            case "properties":
                if (!appWin.contextMenuIsBg && ctxRoot.isMulti) {
                    appWin.openGetInfoMulti(bridge.selectedPaths);
                } else {
                    if (!appWin.contextMenuIsBg) bridge.selectItem(tgt);
                    appWin.openGetInfo(tgt);
                }
                break;
            }
        }

        footerComponent: Component {
            Row {
                anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                spacing: 6
                height: 30

                Repeater {
                    model: ["#FF453A", "#FF9F0A", "#FFD60A", "#30D158", "#0A84FF", "#BF5AF2", "#8E8E93"]
                    delegate: Rectangle {
                        required property string modelData
                        required property int index
                        width: 16; height: 16; radius: 8
                        color: modelData
                        anchors.verticalCenter: parent.verticalCenter

                        readonly property bool isApplied: {
                            if (typeof bridge === "undefined" || appWin.contextMenuTarget === "") return false;
                            if (bridge.selectedCount > 1) return false;
                            const _rev = bridge.tagRevision;
                            const tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"];
                            return bridge.getTagForItem(appWin.contextMenuTarget) === tagNames[index];
                        }

                        border.color: isApplied ? appWin.textPrimary : (tagMouse.containsMouse ? appWin.textSecondary : "transparent")
                        border.width: isApplied ? 2 : 1.5

                        TinexusVectorIcon {
                            visible: parent.isApplied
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
                                    const tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"];
                                    const tagName = tagNames[index];
                                    if (bridge.selectedCount > 1) {
                                        bridge.setTagOnSelected(tagName);
                                    } else if (appWin.contextMenuTarget !== "") {
                                        const current = bridge.getTagForItem(appWin.contextMenuTarget);
                                        if (current === tagName) bridge.setTagOnItem(appWin.contextMenuTarget, "");
                                        else bridge.setTagOnItem(appWin.contextMenuTarget, tagName);
                                    }
                                }
                                appWin.contextMenuVisible = false;
                            }
                        }
                    }
                }

                Rectangle {
                    id: clearTagBtn
                    objectName: "contextMenuClearTagBtn"
                    anchors.verticalCenter: parent.verticalCenter
                    width: clearTagLbl.implicitWidth + 10
                    height: 18
                    radius: 9
                    readonly property bool hasAnyTag: {
                        if (typeof bridge === "undefined") return false;
                        const _rev = bridge.tagRevision;
                        if (bridge.selectedCount > 1) {
                            const paths = bridge.selectedPaths;
                            for (let i = 0; i < paths.length; ++i) {
                                if (bridge.getTagForItem(paths[i]) !== "") return true;
                            }
                            return false;
                        }
                        return appWin.contextMenuTarget !== "" && bridge.getTagForItem(appWin.contextMenuTarget) !== "";
                    }
                    visible: hasAnyTag
                    color: clearTagMouse.pressed ? appWin.pressBg : (clearTagMouse.containsMouse ? appWin.hoverBg : "transparent")
                    border.color: clearTagMouse.containsMouse ? appWin.textSecondary : appWin.borderSubtle
                    border.width: 1

                    Text {
                        id: clearTagLbl
                        anchors.centerIn: parent
                        text: "Clear"
                        color: clearTagMouse.containsMouse ? appWin.textPrimary : appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: clearTagMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                if (bridge.selectedCount > 1) {
                                    bridge.setTagOnSelected("");
                                } else if (appWin.contextMenuTarget !== "") {
                                    bridge.setTagOnItem(appWin.contextMenuTarget, "");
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
