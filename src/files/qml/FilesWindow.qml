// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesWindow.qml — High-fidelity Qt6 / QML File Manager for Tinexus Platform
// 4 View Modes: Icons, List, Columns (with Inspector Pane), Gallery
// Context Menu: Open, Copy, Cut, Paste, Rename, Delete
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: rootWindow
    width: 860
    height: 540
    minimumWidth: 680
    minimumHeight: 450
    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
    readonly property bool reducedMotion: (typeof bridge !== "undefined" && bridge.reducedMotion === true)
    readonly property QtObject motion: QtObject {
        readonly property bool reduced: rootWindow.reducedMotion
        readonly property int ease: Easing.OutCubic
        readonly property int hoverMs: reduced ? 0 : 120
        readonly property int viewMs: reduced ? 0 : 170
        readonly property int navMs: reduced ? 0 : 180
        readonly property int itemMs: reduced ? 0 : 160
        readonly property int menuMs: reduced ? 0 : 140
        readonly property int tabMs: reduced ? 0 : 150
        readonly property int dialogMs: reduced ? 0 : 190
        readonly property bool animateItems: !reduced && (typeof bridge === "undefined" || bridge.itemCount <= 300)
    }
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color windowBg: pal.bgCanvas
    readonly property color toolbarBg: isDark ? "#22211E" : "#EAE8E2"
    readonly property color sidebarBg: pal.bgSidebar
    readonly property color inspectorBg: pal.bgSidebar
    readonly property color inputBg: isDark ? Qt.rgba(0, 0, 0, 0.32) : Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.055)
    readonly property color textPrimary: pal.textPrimary
    readonly property color textSecondary: pal.textSecondary
    readonly property color textMuted: pal.textDisabled
    readonly property color borderSubtle: pal.borderHairline
    readonly property color hoverBg: pal.hoverFill
    readonly property color pressBg: pal.pressedFill
    readonly property color selectedBg: acc.selected_tint
    readonly property color selectedBorder: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, isDark ? 0.55 : 0.45)
    readonly property color menuBg: pal.bgCard
    readonly property color modalBg: pal.bgCard
    readonly property color errorColor: pal.error
    readonly property color successColor: pal.success
    readonly property color warningColor: pal.warning
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: typeof bridge !== "undefined" ? ("Files — " + bridge.currentDirName) : "Files"

    readonly property alias toolbarSearchInput: toolbarBar.searchInput
    readonly property alias toolbarSearchDebounceTimer: toolbarBar.searchDebounceTimer
    property bool compactSearchOpen: false
    onCompactSearchOpenChanged: {
        if (toolbarBar.compactSearchOpen !== compactSearchOpen) {
            toolbarBar.compactSearchOpen = compactSearchOpen;
        }
    }

    // Context menu states
    property bool contextMenuVisible: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property string contextMenuTarget: ""
    property bool contextMenuIsDir: false
    property bool contextMenuIsBg: false

    // Toolbar dropdown popup states (Sort, Overflow, Collapsed Breadcrumb)
    property bool toolbarSortMenuVisible: false
    property real toolbarSortMenuX: 0
    property real toolbarSortMenuY: 0
    property bool toolbarOverflowVisible: false
    property real toolbarOverflowX: 0
    property real toolbarOverflowY: 0
    property bool breadcrumbPopupVisible: false
    property var breadcrumbHiddenItems: []
    property real breadcrumbPopupX: 0
    property real breadcrumbPopupY: 0

    function closeAllToolbarPopups() {
        toolbarSortMenuVisible = false;
        toolbarOverflowVisible = false;
        breadcrumbPopupVisible = false;
    }

    function focusViewport() {
        viewportArea.forceActiveFocus();
    }

    // Modal dialog states
    property bool newFolderDialogVisible: false
    property string newFolderTargetDir: ""
    property bool renameDialogVisible: false
    property string renameTarget: ""
    property bool quickLookVisible: false
    property string quickLookTarget: ""
    property bool getInfoVisible: false
    property string getInfoTarget: ""
    property var getInfoPaths: []
    property bool openWithDialogVisible: false
    property string openWithTarget: ""
    property string openWithMime: ""
    property var openWithRecommended: []
    property var openWithAllApps: []
    property bool openWithShowAll: false
    property bool openWithSetDefault: false
    property string openWithSelectedExec: ""
    property string openWithSelectedDesktop: ""
    property bool confirmDestroyVisible: false
    property bool closeWhileOperatingVisible: false
    property bool allowWindowClose: false
    readonly property bool isModalOpen: confirmDestroyVisible || closeWhileOperatingVisible || quickLookVisible || getInfoVisible ||
                                        openWithDialogVisible || newFolderDialogVisible || renameDialogVisible ||
                                        (thisComputerView && thisComputerView.driveInfoVisible) ||
                                        (typeof bridge !== "undefined" && bridge.conflictDialogVisible)

    onClosing: function(close) {
        if (!allowWindowClose && typeof bridge !== "undefined" && bridge.hasActiveOperations) {
            close.accepted = false;
            closeWhileOperatingVisible = true;
            rootWindow.raise();
            rootWindow.requestActivate();
        }
    }
    property string confirmDestroyMode: "" // "empty_trash" | "perm_single" | "perm_selected"
    property string confirmDestroyTarget: ""
    property var confirmDestroyPaths: []
    property string confirmDestroyTitle: ""
    property string confirmDestroyBody: ""
    property string confirmDestroyButtonLabel: "Delete Permanently"

    function requestEmptyTrash() {
        var count = (typeof bridge !== "undefined") ? bridge.itemCount : 0;
        rootWindow.confirmDestroyMode = "empty_trash";
        rootWindow.confirmDestroyTarget = "";
        rootWindow.confirmDestroyPaths = [];
        rootWindow.confirmDestroyTitle = "Empty Trash?";
        rootWindow.confirmDestroyBody = count > 0
            ? ("All " + count + " item" + (count === 1 ? "" : "s") + " in the Trash will be permanently deleted. This action cannot be undone.")
            : "All items in the Trash will be permanently deleted. This action cannot be undone.";
        rootWindow.confirmDestroyButtonLabel = "Empty Trash";
        rootWindow.confirmDestroyVisible = true;
    }

    function requestPermanentDeleteSingle(path) {
        if (!path || path === "") return;
        var baseName = path.split("/").pop();
        rootWindow.confirmDestroyMode = "perm_single";
        rootWindow.confirmDestroyTarget = path;
        rootWindow.confirmDestroyPaths = [path];
        rootWindow.confirmDestroyTitle = "Delete \"" + baseName + "\" Permanently?";
        rootWindow.confirmDestroyBody = "This item will be permanently removed from disk. This action cannot be undone.";
        rootWindow.confirmDestroyButtonLabel = "Delete Permanently";
        rootWindow.confirmDestroyVisible = true;
    }

    function requestPermanentDeleteSelected() {
        if (typeof bridge === "undefined") return;
        var snapshot = bridge.selectedPaths ? bridge.selectedPaths.slice() : [];
        var count = snapshot.length;
        if (count <= 0) return;
        if (count === 1 && snapshot[0] !== "") {
            requestPermanentDeleteSingle(snapshot[0]);
            return;
        }
        rootWindow.confirmDestroyMode = "perm_selected";
        rootWindow.confirmDestroyTarget = "";
        rootWindow.confirmDestroyPaths = snapshot;
        rootWindow.confirmDestroyTitle = "Delete " + count + " Items Permanently?";
        rootWindow.confirmDestroyBody = "All " + count + " selected items will be permanently removed from disk. This action cannot be undone.";
        rootWindow.confirmDestroyButtonLabel = "Delete Permanently";
        rootWindow.confirmDestroyVisible = true;
    }

    function openAboutWindow() {
        aboutFilesWin.present();
    }

    FilesAboutWindow {
        id: aboutFilesWin
        appWin: rootWindow
    }

    FilesProgressWindow {
        id: progressWin
        appWin: rootWindow
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onConflictDialogVisibleChanged() {
            if (bridge && bridge.conflictDialogVisible) {
                if (!rootWindow.visible) rootWindow.show();
                rootWindow.raise();
                rootWindow.requestActivate();
            }
        }
    }

    function fileUrl(path) {
        if (!path || path === "") return "";
        return "file://" + String(path).split("/").map(function(seg) { return encodeURIComponent(seg); }).join("/");
    }

    function escapeHtml(str) {
        if (!str) return "";
        return String(str).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/\"/g, "&quot;");
    }

    function highlightMatch(rawText, query) {
        var escaped = escapeHtml(rawText);
        if (typeof bridge === "undefined" || !bridge.isSearching || !query || query.trim() === "") {
            return escaped;
        }
        var q = query.trim();
        var lowerRaw = String(rawText).toLowerCase();
        var lowerQ = q.toLowerCase();
        var idx = lowerRaw.indexOf(lowerQ);
        if (idx < 0) return escaped;
        var before = escapeHtml(String(rawText).substring(0, idx));
        var match = escapeHtml(String(rawText).substring(idx, idx + q.length));
        var after = escapeHtml(String(rawText).substring(idx + q.length));
        return before + "<font color='" + rootWindow.accentColor.toString() + "'><b>" + match + "</b></font>" + after;
    }

    function openOpenWithDialog(targetPath) {
        var p = targetPath || (typeof bridge !== "undefined" ? bridge.selectedPath : "");
        if (!p || p === "" || typeof bridge === "undefined") return;
        var data = bridge.getOpenWithApps(p);
        rootWindow.openWithTarget = p;
        rootWindow.openWithMime = data.mimeType || "";
        rootWindow.openWithRecommended = data.recommended || [];
        rootWindow.openWithAllApps = data.otherApps || [];
        rootWindow.openWithShowAll = (rootWindow.openWithRecommended.length === 0);
        rootWindow.openWithSetDefault = false;
        if (rootWindow.openWithRecommended.length > 0) {
            rootWindow.openWithSelectedExec = rootWindow.openWithRecommended[0].exec || "";
            rootWindow.openWithSelectedDesktop = rootWindow.openWithRecommended[0].desktopFile || "";
        } else if (rootWindow.openWithAllApps.length > 0) {
            rootWindow.openWithSelectedExec = rootWindow.openWithAllApps[0].exec || "";
            rootWindow.openWithSelectedDesktop = rootWindow.openWithAllApps[0].desktopFile || "";
        } else {
            rootWindow.openWithSelectedExec = "";
            rootWindow.openWithSelectedDesktop = "";
        }
        rootWindow.openWithDialogVisible = true;
    }

    function moveKeyboardSelection(dx, dy, extend) {
        if (typeof bridge === "undefined") return;
        var mode = bridge.currentViewMode;
        if (mode === 2) {
            bridge.navigateColumnKeyboard(dx, dy);
            return;
        }
        var count = bridge.fileModel ? bridge.fileModel.count : 0;
        if (count <= 0) return;

        var step = 0;
        if (mode === 0) {
            var cols = Math.max(1, Math.floor(gridViewComp.grid.width / 112));
            step = dx + dy * cols;
        } else if (mode === 3) {
            step = (dx !== 0) ? dx : dy;
        } else {
            step = (dy !== 0) ? dy : dx;
        }
        if (step === 0) return;

        var sel = bridge.selectedPaths;
        var curPath = (bridge.selectionLeadPath && bridge.selectionLeadPath !== "")
            ? bridge.selectionLeadPath
            : ((sel && sel.length > 0) ? sel[sel.length - 1] : "");
        var curIdx = (curPath !== "") ? bridge.entryIndexOfPath(curPath) : -1;
        var nextIdx = curIdx < 0 ? 0 : Math.max(0, Math.min(count - 1, curIdx + step));
        var targetPath = bridge.entryPathAt(nextIdx);
        if (targetPath === "") return;
        if (extend) {
            bridge.selectRange(targetPath);
        } else {
            bridge.selectItem(targetPath);
        }
        if (mode === 0) gridViewComp.grid.positionViewAtIndex(nextIdx, GridView.Contain);
        else if (mode === 1) listViewComp.listView.positionViewAtIndex(nextIdx, ListView.Contain);
        else if (mode === 3) galleryViewComp.galleryStripList.positionViewAtIndex(nextIdx, ListView.Contain);
    }

    function jumpToBoundary(toEnd, extend) {
        if (typeof bridge === "undefined") return;
        var mode = bridge.currentViewMode;
        if (mode === 2) return;
        var count = bridge.fileModel ? bridge.fileModel.count : 0;
        if (count <= 0) return;
        var idx = toEnd ? (count - 1) : 0;
        var targetPath = bridge.entryPathAt(idx);
        if (targetPath === "") return;
        if (extend) bridge.selectRange(targetPath);
        else bridge.selectItem(targetPath);
        if (mode === 0) gridViewComp.grid.positionViewAtIndex(idx, GridView.Contain);
        else if (mode === 1) listViewComp.listView.positionViewAtIndex(idx, ListView.Contain);
        else if (mode === 3) galleryViewComp.galleryStripList.positionViewAtIndex(idx, ListView.Contain);
    }

    property string typeJumpBuffer: ""
    property string dndHoverTarget: ""
    property string dndActionHint: ""
    property bool dndDropAllowed: false
    property int dndAutoScrollDir: 0

    function extractDropPaths(dragObj) {
        if (!dragObj || typeof bridge === "undefined") return [];
        if (dragObj.hasUrls && dragObj.urls && dragObj.urls.length > 0) {
            var uList = [];
            for (var i = 0; i < dragObj.urls.length; ++i) uList.push(dragObj.urls[i]);
            var resolved = bridge.urlsToLocalPaths(uList);
            if (resolved && resolved.length > 0) return resolved;
        }
        var raw = "";
        if (typeof dragObj.getDataAsString === "function") {
            raw = dragObj.getDataAsString("application/x-tinexus-paths");
            if (!raw || raw.length === 0) raw = dragObj.getDataAsString("text/uri-list");
            if (!raw || raw.length === 0) raw = dragObj.getDataAsString("text/plain");
        }
        if ((!raw || raw.length === 0) && dragObj.text) raw = dragObj.text;
        if (raw && raw.length > 0) {
            var lines = raw.split(/\r?\n/);
            var out = [];
            for (var j = 0; j < lines.length; ++j) {
                var ln = lines[j].trim();
                if (!ln || ln.indexOf("#") === 0) continue;
                if (ln.indexOf("file://") === 0) ln = decodeURIComponent(ln.slice(7));
                out.push(ln);
            }
            if (out.length > 0) return out;
        }
        if (dragObj.source && dragObj.source.draggedPaths && dragObj.source.draggedPaths.length > 0) {
            return dragObj.source.draggedPaths;
        }
        if (dragObj.source && dragObj.source.draggedPath && dragObj.source.draggedPath !== "") {
            return [dragObj.source.draggedPath];
        }
        return [];
    }

    function clearDndHover() {
        dndHoverTarget = "";
        dndActionHint = "";
        dndDropAllowed = false;
        dndAutoScrollDir = 0;
    }

    function startItemDrag(pressedPath, modifiers, sourceObj) {
        if (typeof bridge === "undefined" || !pressedPath || pressedPath === "") return;
        var dragPaths;
        if (bridge.isSelected(pressedPath)) {
            dragPaths = bridge.selectedPaths.slice();
        } else {
            bridge.selectItem(pressedPath);
            dragPaths = [pressedPath];
        }
        if (!dragPaths || dragPaths.length === 0) dragPaths = [pressedPath];
        bridge.scheduleExternalDrag(dragPaths, modifiers, rootWindow);
    }

    Connections {
        target: (typeof bridge !== "undefined") ? bridge : null
        function onExternalDragFinished() {
            rootWindow.clearDndHover();
        }
    }

    // Immediate press selection preserving multi-selection during drag
    function handleItemPress(path, button, modifiers) {
        if (typeof bridge === "undefined" || !path || path === "") return false;
        closeAllToolbarPopups();
        if (button === Qt.LeftButton) {
            contextMenuVisible = false;
            if (modifiers & Qt.ControlModifier) {
                return false; // defer Ctrl toggle to onClicked so Ctrl+drag doesn't toggle first
            }
            if (modifiers & Qt.ShiftModifier) {
                bridge.selectRange(path);
                return false;
            }
            if (bridge.isSelected(path) && bridge.selectedCount > 1) {
                return true; // keep multi-selection intact until clean release without drag
            }
            bridge.selectItem(path);
        } else if (button === Qt.RightButton) {
            if (!bridge.isSelected(path)) {
                bridge.selectItem(path);
            }
        }
        return false;
    }

    function handleItemClick(path, button, modifiers, wasMultiSelectedOnPress) {
        if (typeof bridge === "undefined" || !path || path === "") return;
        if (button === Qt.LeftButton) {
            if (modifiers & Qt.ControlModifier) {
                bridge.toggleSelectItem(path);
            } else if (modifiers & Qt.ShiftModifier) {
                bridge.selectRange(path);
            } else if (wasMultiSelectedOnPress || !bridge.isSelected(path)) {
                bridge.selectItem(path);
            }
            contextMenuVisible = false;
        }
    }

    function updateDragAutoScroll(localYInViewport) {
        if (localYInViewport >= 0 && localYInViewport < 34) {
            dndAutoScrollDir = -1;
        } else if (localYInViewport > viewportArea.height - 34 && localYInViewport <= viewportArea.height) {
            dndAutoScrollDir = 1;
        } else {
            dndAutoScrollDir = 0;
        }
    }

    Timer {
        id: dndScrollTimer
        interval: 40
        repeat: true
        running: rootWindow.dndAutoScrollDir !== 0
        onTriggered: {
            if (typeof bridge === "undefined") {
                rootWindow.dndAutoScrollDir = 0;
                return;
            }
            var m = bridge.currentViewMode;
            var flick = null;
            if (m === 0) flick = gridViewComp.grid;
            else if (m === 1) flick = listViewComp.listView;
            if (!flick) return;
            var maxY = Math.max(0, flick.contentHeight - flick.height);
            flick.contentY = Math.max(0, Math.min(maxY, flick.contentY + (rootWindow.dndAutoScrollDir * 18)));
        }
    }
    Timer {
        id: typeJumpResetTimer
        interval: 900
        repeat: false
        onTriggered: rootWindow.typeJumpBuffer = ""
    }

    function openQuickLook(targetPath) {
        var p = targetPath || (typeof bridge !== "undefined" ? bridge.selectedPath : "");
        if (!p || p === "") return;
        rootWindow.quickLookTarget = p;
        rootWindow.quickLookVisible = true;
    }

    function openGetInfo(targetPath) {
        var p = targetPath || (typeof bridge !== "undefined" ? bridge.selectedPath : "");
        if (!p || p === "") return;
        rootWindow.getInfoPaths = [];
        rootWindow.getInfoTarget = p;
        if (typeof bridge !== "undefined") {
            var details = bridge.getFileDetails(p);
            if (details && details.isDir === true) {
                bridge.computeFolderSizeAsync(p);
            }
        }
        rootWindow.getInfoVisible = true;
    }

    function openGetInfoMulti(paths) {
        if (!paths || paths.length === 0) return;
        if (paths.length === 1) {
            openGetInfo(paths[0]);
            return;
        }
        rootWindow.getInfoTarget = "";
        rootWindow.getInfoPaths = paths.slice();
        rootWindow.getInfoVisible = true;
    }

    // Search & D-Bus: Interactive Address Bar & Search states
    property bool addressBarEditMode: false

    // Search & Address Shortcuts: Ctrl+F (Search), Ctrl+L (Address bar), Escape (Cancel search/edit)
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            rootWindow.closeAllToolbarPopups();
            if (toolbarBar.compactSearchMode) {
                toolbarBar.compactSearchOpen = true;
            }
            toolbarBar.searchInput.forceActiveFocus();
            toolbarBar.searchInput.selectAll();
        }
    }

    Shortcut {
        sequence: "Ctrl+L"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            rootWindow.addressBarEditMode = true;
            toolbarBar.addressInput.text = typeof bridge !== "undefined" ? bridge.currentPath : "/";
            toolbarBar.addressInput.forceActiveFocus();
            toolbarBar.addressInput.selectAll();
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: !rootWindow.isModalOpen && (
                 rootWindow.contextMenuVisible || rootWindow.toolbarSortMenuVisible || rootWindow.toolbarOverflowVisible ||
                 rootWindow.breadcrumbPopupVisible || toolbarBar.compactSearchOpen || rootWindow.typeJumpBuffer !== "" ||
                 (typeof bridge !== "undefined" && (bridge.isSearching || bridge.inlineRenamePath !== "")) || rootWindow.addressBarEditMode)
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "") {
                bridge.cancelInlineRename();
                viewportArea.forceActiveFocus();
                return;
            }
            if (rootWindow.typeJumpBuffer !== "") {
                rootWindow.typeJumpBuffer = "";
                typeJumpResetTimer.stop();
                return;
            }
            if (rootWindow.toolbarSortMenuVisible || rootWindow.toolbarOverflowVisible || rootWindow.breadcrumbPopupVisible) {
                rootWindow.closeAllToolbarPopups();
                return;
            }
            if (rootWindow.contextMenuVisible) {
                rootWindow.contextMenuVisible = false;
                return;
            }
            rootWindow.addressBarEditMode = false;
            toolbarBar.compactSearchOpen = false;
            toolbarBar.searchDebounceTimer.stop();
            toolbarBar.searchInput.text = "";
            if (typeof bridge !== "undefined") {
                bridge.clearAddressError();
                bridge.clearSearch();
            }
            rootWindow.focusViewport();
        }
    }

    Shortcut { sequence: "Ctrl+1"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.currentViewMode = 0 }
    Shortcut { sequence: "Ctrl+B"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.toggleSidebar() }
    Shortcut { sequence: "Ctrl+2"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.currentViewMode = 1 }
    Shortcut { sequence: "Ctrl+3"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.currentViewMode = 2 }
    Shortcut { sequence: "Ctrl+4"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.currentViewMode = 3 }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: { rootWindow.newFolderTargetDir = ""; rootWindow.newFolderDialogVisible = true; } }
    Shortcut { sequence: "F5"; enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined") bridge.refresh() }
    Shortcut {
        sequence: "Alt+Return"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount >= 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedCount > 1) {
                rootWindow.openGetInfoMulti(bridge.selectedPaths);
            } else {
                rootWindow.openGetInfo("");
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+I"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.togglePreview();
            }
        }
    }

    Shortcut {
        sequence: "Space"
        enabled: !rootWindow.isInputFocused && (!rootWindow.isModalOpen || rootWindow.quickLookVisible) && rootWindow.typeJumpBuffer === ""
        onActivated: {
            if (rootWindow.quickLookVisible) {
                rootWindow.quickLookVisible = false;
            } else {
                rootWindow.openQuickLook("");
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+H"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.toggleHiddenFiles();
            }
        }
    }

    // Multi-Tab Shortcuts: Multi-Tab Navigation + New Window
    Shortcut {
        sequence: "Ctrl+N"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.openNewWindow(bridge.currentPath);
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+T"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.createTab();
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+W"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.closeTab(bridge.activeTabIndex);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Tab"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex + 1) % bridge.tabCount);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Shift+Tab"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex - 1 + bridge.tabCount) % bridge.tabCount);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Backtab"
        enabled: !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex - 1 + bridge.tabCount) % bridge.tabCount);
            }
        }
    }

    Shortcut { sequence: "Alt+1"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 0) bridge.switchTab(0); }
    Shortcut { sequence: "Alt+2"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 1) bridge.switchTab(1); }
    Shortcut { sequence: "Alt+3"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 2) bridge.switchTab(2); }
    Shortcut { sequence: "Alt+4"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 3) bridge.switchTab(3); }
    Shortcut { sequence: "Alt+5"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 4) bridge.switchTab(4); }
    Shortcut { sequence: "Alt+6"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 5) bridge.switchTab(5); }
    Shortcut { sequence: "Alt+7"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 6) bridge.switchTab(6); }
    Shortcut { sequence: "Alt+8"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 7) bridge.switchTab(7); }
    Shortcut { sequence: "Alt+9"; enabled: !rootWindow.isModalOpen; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 8) bridge.switchTab(8); }

    // Files Keyboard Shortcuts: Direct execution via existing bridge methods
    readonly property bool isInputFocused: toolbarBar.addressInput.activeFocus ||
                                           toolbarBar.searchInput.activeFocus ||
                                           modalsLayer.renameInput.activeFocus ||
                                           modalsLayer.newFolderInput.activeFocus ||
                                           (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "")

    Shortcut {
        sequence: "Ctrl+A"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.selectAll();
        }
    }

    Shortcut {
        sequence: "Ctrl+C"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.copySelected();
        }
    }

    Shortcut {
        sequence: "Ctrl+X"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.cutSelected();
        }
    }

    Shortcut {
        sequence: "Ctrl+V"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.pasteItem();
        }
    }

    Shortcut {
        sequence: "Ctrl+Z"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.canUndo
        onActivated: {
            if (typeof bridge !== "undefined") bridge.undoLastAction();
        }
    }

    Shortcut {
        sequence: "Ctrl+D"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount > 0 && !bridge.isInTrash
        onActivated: {
            if (typeof bridge !== "undefined") bridge.duplicateSelected();
        }
    }

    Shortcut {
        sequence: "Delete"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") {
                if (bridge.isInTrash) {
                    rootWindow.requestPermanentDeleteSelected();
                } else {
                    bridge.deleteSelected();
                }
            }
        }
    }

    Shortcut {
        sequence: "Shift+Delete"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount > 0
        onActivated: {
            rootWindow.requestPermanentDeleteSelected();
        }
    }

    Shortcut {
        sequence: "F2"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount === 1 && !bridge.isInTrash
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                bridge.beginInlineRename(bridge.selectedPath);
            }
        }
    }

    Shortcut {
        sequence: "Return"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                var details = bridge.selectedItemDetails;
                bridge.openItem(bridge.selectedPath, details.isDir === true);
            }
        }
    }

    Shortcut {
        sequence: "Enter"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                var details = bridge.selectedItemDetails;
                bridge.openItem(bridge.selectedPath, details.isDir === true);
            }
        }
    }

    Shortcut {
        sequence: "Backspace"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goUp();
        }
    }

    Shortcut {
        sequence: "Alt+Up"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goUp();
        }
    }

    Shortcut {
        sequence: "Alt+Left"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goBack();
        }
    }

    Shortcut {
        sequence: "Alt+Right"
        enabled: !rootWindow.isInputFocused && !rootWindow.isModalOpen
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goForward();
        }
    }

    readonly property bool allowNavArrows: !rootWindow.isInputFocused && !rootWindow.contextMenuVisible && !rootWindow.isModalOpen
    Shortcut { sequence: "Up"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, -1, false) }
    Shortcut { sequence: "Down"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, 1, false) }
    Shortcut { sequence: "Left"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(-1, 0, false) }
    Shortcut { sequence: "Right"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(1, 0, false) }
    Shortcut { sequence: "Shift+Up"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, -1, true) }
    Shortcut { sequence: "Shift+Down"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, 1, true) }
    Shortcut { sequence: "Shift+Left"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(-1, 0, true) }
    Shortcut { sequence: "Shift+Right"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(1, 0, true) }
    Shortcut { sequence: "Home"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.jumpToBoundary(false, false) }
    Shortcut { sequence: "End"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.jumpToBoundary(true, false) }
    Shortcut { sequence: "Shift+Home"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.jumpToBoundary(false, true) }
    Shortcut { sequence: "Shift+End"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.jumpToBoundary(true, true) }
    Shortcut { sequence: "PageUp"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, -8, false) }
    Shortcut { sequence: "PageDown"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, 8, false) }

    RoundedWindowFrame {
        id: mainWindowFrame
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.windowBg
        borderColor: rootWindow.borderSubtle
        borderWidth: isSharp ? 0 : 1

        // Passive outside-click observer: closes the editable path field and
        // unfocuses the search bar without blocking or stealing clicks underneath.
        Item {
            id: addressBarOutsideDismissLayer
            anchors.fill: parent
            z: 900
            enabled: rootWindow.addressBarEditMode || toolbarBar.searchInput.activeFocus || toolbarBar.compactSearchOpen

            PointHandler {
                id: addressBarOutsideDismiss
                acceptedButtons: Qt.AllButtons
                grabPermissions: PointerHandler.TakeOverForbidden
                onActiveChanged: {
                    if (!active) return;
                    if (rootWindow.addressBarEditMode) {
                        var addrPt = toolbarBar.addressBarContainer.mapFromItem(
                            addressBarOutsideDismissLayer, point.position.x, point.position.y
                        );
                        var insideAddr = addrPt.x >= 0 && addrPt.y >= 0
                                      && addrPt.x <= toolbarBar.addressBarContainer.width
                                      && addrPt.y <= toolbarBar.addressBarContainer.height;
                        if (!insideAddr) {
                            Qt.callLater(function() {
                                if (rootWindow.addressBarEditMode) {
                                    rootWindow.addressBarEditMode = false;
                                    if (typeof bridge !== "undefined") bridge.clearAddressError();
                                    viewportArea.forceActiveFocus();
                                }
                            });
                        }
                    }
                    if (toolbarBar.searchInput.activeFocus || toolbarBar.compactSearchOpen) {
                        var sPt = toolbarBar.searchBarBox.mapFromItem(
                            addressBarOutsideDismissLayer, point.position.x, point.position.y
                        );
                        var insideSearch = toolbarBar.searchBarBox.visible
                                        && sPt.x >= 0 && sPt.y >= 0
                                        && sPt.x <= toolbarBar.searchBarBox.width
                                        && sPt.y <= toolbarBar.searchBarBox.height;
                        if (!insideSearch) {
                            Qt.callLater(function() {
                                if (toolbarBar.searchInput.activeFocus) {
                                    viewportArea.forceActiveFocus();
                                }
                                if (toolbarBar.compactSearchOpen && toolbarBar.searchInput.text.trim() === "") {
                                    toolbarBar.compactSearchOpen = false;
                                }
                            });
                        }
                    }
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            FilesToolbar {
                id: toolbarBar
                appWin: rootWindow
            }

            FilesTabBar {
                id: tabBannerBar
                appWin: rootWindow
            }

            // ── 2. Main Body: Sidebar + Dynamic Viewports ───────────────
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                FilesSidebar {
                    id: sidebarPane
                    appWin: rootWindow
                }

                // Central File Viewport Area
                Item {
                    id: viewportArea
                    objectName: "viewportArea"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    focus: true

                    Keys.onPressed: function(event) {
                        if (rootWindow.isInputFocused || !rootWindow.allowNavArrows) return;
                        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return;
                        if (!event.text || event.text.length === 0) return;
                        var ch = event.text.charCodeAt(0);
                        if (ch < 32 || ch === 127) return;
                        if (event.key === Qt.Key_Space && rootWindow.typeJumpBuffer === "") return;

                        rootWindow.typeJumpBuffer += event.text;
                        typeJumpResetTimer.restart();
                        if (typeof bridge !== "undefined") {
                            var idx = bridge.jumpToPrefix(rootWindow.typeJumpBuffer, rootWindow.typeJumpBuffer.length === 1);
                            if (idx < 0 && rootWindow.typeJumpBuffer.length > 1) {
                                // Restart prefix on unmatched second char so fast single-char switching always works
                                rootWindow.typeJumpBuffer = event.text;
                                idx = bridge.jumpToPrefix(rootWindow.typeJumpBuffer, true);
                            }
                            if (idx >= 0) {
                                const m = bridge.currentViewMode;
                                if (m === 0) gridViewComp.grid.positionViewAtIndex(idx, GridView.Contain);
                                else if (m === 1) listViewComp.listView.positionViewAtIndex(idx, ListView.Contain);
                                else if (m === 3) galleryViewComp.galleryStripList.positionViewAtIndex(idx, ListView.Contain);
                            }
                        }
                        event.accepted = true;
                    }

                    property var baseDragSelection: []
                    property int dragSelectionMode: 0 // 0=replace, 1=add(Shift), 2=toggle(Ctrl)
                    property bool rubberDragActive: false
                    property var activeRubberFlick: null
                    property var activeRubberItems: null
                    property bool activeRubberIsColumn: false
                    property real rubberAnchorContentX: 0
                    property real rubberAnchorContentY: 0
                    property real lastRubberViewportX: 0
                    property real lastRubberViewportY: 0
                    property real rubberScrollSpeedX: 0
                    property real rubberScrollSpeedY: 0

                    function currentRubberFlick() {
                        if (activeRubberIsColumn && activeRubberFlick) return activeRubberFlick;
                        if (typeof bridge === "undefined") return null;
                        if (bridge.currentViewMode === 0) return gridViewComp.grid;
                        if (bridge.currentViewMode === 1) return listViewComp.listView;
                        if (bridge.currentViewMode === 3) return galleryViewComp.galleryStripList;
                        return null;
                    }

                    function clampViewportX(x) {
                        return Math.max(0, Math.min(viewportArea.width, x));
                    }

                    function clampViewportY(y) {
                        return Math.max(0, Math.min(viewportArea.height, y));
                    }

                    function updateRubberBandRect() {
                        var flick = currentRubberFlick();
                        var curX = clampViewportX(lastRubberViewportX);
                        var curY = clampViewportY(lastRubberViewportY);
                        var startX = rubberBand.startX;
                        var startY = rubberBand.startY;
                        if (flick && flick.contentItem) {
                            var anchorPt = flick.contentItem.mapToItem(viewportArea, rubberAnchorContentX, rubberAnchorContentY);
                            startX = anchorPt.x;
                            startY = anchorPt.y;
                        }
                        rubberBand.startX = startX;
                        rubberBand.startY = startY;
                        var visStartX = clampViewportX(startX);
                        var visStartY = clampViewportY(startY);
                        rubberBand.x = Math.min(visStartX, curX);
                        rubberBand.y = Math.min(visStartY, curY);
                        rubberBand.width = Math.abs(curX - visStartX);
                        rubberBand.height = Math.abs(curY - visStartY);
                    }

                    function beginRubberBandInternal(flick, isCol, colItems, srcItem, localX, localY, modifiers) {
                        viewportArea.forceActiveFocus();
                        activeRubberFlick = flick;
                        activeRubberIsColumn = isCol;
                        activeRubberItems = colItems;
                        var pt = srcItem.mapToItem(viewportArea, localX, localY);
                        lastRubberViewportX = pt.x;
                        lastRubberViewportY = pt.y;
                        if (flick && flick.contentItem) {
                            var cpt = viewportArea.mapToItem(flick.contentItem, pt.x, pt.y);
                            rubberAnchorContentX = cpt.x;
                            rubberAnchorContentY = cpt.y;
                        } else {
                            rubberAnchorContentX = pt.x;
                            rubberAnchorContentY = pt.y;
                        }
                        rubberBand.startX = pt.x;
                        rubberBand.startY = pt.y;
                        rubberBand.x = pt.x;
                        rubberBand.y = pt.y;
                        rubberBand.width = 0;
                        rubberBand.height = 0;
                        rubberBand.visible = true;
                        rubberDragActive = false;
                        rubberScrollSpeedX = 0;
                        rubberScrollSpeedY = 0;
                        if (modifiers & Qt.ControlModifier) {
                            dragSelectionMode = 2; // toggle
                            viewportArea.baseDragSelection = (typeof bridge !== "undefined") ? bridge.selectedPaths.slice() : [];
                        } else if (modifiers & Qt.ShiftModifier) {
                            dragSelectionMode = 1; // add
                            viewportArea.baseDragSelection = (typeof bridge !== "undefined") ? bridge.selectedPaths.slice() : [];
                        } else {
                            dragSelectionMode = 0; // replace
                            viewportArea.baseDragSelection = [];
                        }
                    }

                    function beginRubberBand(srcItem, localX, localY, modifiers) {
                        var flick = null;
                        if (typeof bridge !== "undefined") {
                            if (bridge.currentViewMode === 0) flick = gridViewComp.grid;
                            else if (bridge.currentViewMode === 1) flick = listViewComp.listView;
                            else if (bridge.currentViewMode === 2) {
                                var lastCol = columnViewComp.lastColumnTarget();
                                if (lastCol && lastCol.list) {
                                    beginRubberBandInternal(lastCol.list, true, lastCol.items, srcItem, localX, localY, modifiers);
                                    return;
                                }
                            } else if (bridge.currentViewMode === 3) flick = galleryViewComp.galleryStripList;
                        }
                        beginRubberBandInternal(flick, false, null, srcItem, localX, localY, modifiers);
                    }

                    function beginRubberBandColumn(colList, colItems, srcItem, localX, localY, modifiers) {
                        beginRubberBandInternal(colList, true, colItems, srcItem, localX, localY, modifiers);
                    }

                    function computeRubberBandSelection() {
                        if (typeof bridge === "undefined") return;
                        var flick = currentRubberFlick();
                        if (!flick || !flick.contentItem) return;

                        // Compute selection in flick.contentItem coordinates using anchor and clamped cursor
                        // so dragging over the sidebar never expands selection outside the view,
                        // while scrolled-past items between anchor and cursor stay selected.
                        var curVpX = clampViewportX(lastRubberViewportX);
                        var curVpY = clampViewportY(lastRubberViewportY);
                        var anchorInContentX = rubberAnchorContentX;
                        var anchorInContentY = rubberAnchorContentY;
                        var curInContent = viewportArea.mapToItem(flick.contentItem, curVpX, curVpY);
                        var rbLeft = Math.min(anchorInContentX, curInContent.x);
                        var rbTop = Math.min(anchorInContentY, curInContent.y);
                        var rbRight = Math.max(anchorInContentX, curInContent.x);
                        var rbBottom = Math.max(anchorInContentY, curInContent.y);
                        if (rbRight < 0 || rbBottom < 0 || rbLeft > Math.max(flick.width, flick.contentWidth)) {
                            rbLeft = -2; rbRight = -1; rbTop = -2; rbBottom = -1;
                        }
                        var hits = [];

                        if (activeRubberIsColumn && activeRubberItems) {
                            var colStride = 30; // height 28 + spacing 2
                            for (var ci = 0; ci < activeRubberItems.length; ++ci) {
                                var cy = ci * colStride;
                                if (cy + 28 >= rbTop && cy <= rbBottom && rbRight >= 0 && rbLeft <= flick.width) {
                                    var cPath = activeRubberItems[ci] ? activeRubberItems[ci].path : "";
                                    if (cPath) hits.push(cPath);
                                }
                            }
                        } else if (bridge.fileModel) {
                            var count = bridge.fileModel.count;
                            if (bridge.currentViewMode === 0) {
                                var cols = Math.max(1, Math.floor(flick.width / 112));
                                for (var i = 0; i < count; ++i) {
                                    var c = i % cols;
                                    var r = Math.floor(i / cols);
                                    var itemX = c * 112;
                                    var itemY = r * 110;
                                    if (!(rbLeft > itemX + 100 || rbRight < itemX ||
                                          rbTop > itemY + 98 || rbBottom < itemY)) {
                                        hits.push(bridge.entryPathAt(i));
                                    }
                                }
                            } else if (bridge.currentViewMode === 1) {
                                for (var j = 0; j < count; ++j) {
                                    var lineY = j * 34;
                                    if (lineY + 34 >= rbTop && lineY <= rbBottom &&
                                        rbRight >= 0 && rbLeft <= flick.width) {
                                        hits.push(bridge.entryPathAt(j));
                                    }
                                }
                            } else if (bridge.currentViewMode === 3) {
                                var stride = 80; // width 70 + spacing 10
                                for (var k = 0; k < count; ++k) {
                                    var gx = k * stride;
                                    if (!(rbLeft > gx + 70 || rbRight < gx ||
                                          rbTop > 70 || rbBottom < 0)) {
                                        hits.push(bridge.entryPathAt(k));
                                    }
                                }
                            }
                        }

                        var nextSel = [];
                        if (dragSelectionMode === 2) {
                            // Ctrl toggles items inside the marquee relative to initial selection
                            for (var b = 0; b < baseDragSelection.length; ++b) {
                                var bp = baseDragSelection[b];
                                if (hits.indexOf(bp) === -1) nextSel.push(bp);
                            }
                            for (var h = 0; h < hits.length; ++h) {
                                var hp = hits[h];
                                if (baseDragSelection.indexOf(hp) === -1 && nextSel.indexOf(hp) === -1) nextSel.push(hp);
                            }
                        } else if (dragSelectionMode === 1) {
                            // Shift adds items inside the marquee to initial selection
                            nextSel = baseDragSelection.slice();
                            for (var m = 0; m < hits.length; ++m) {
                                if (nextSel.indexOf(hits[m]) === -1) nextSel.push(hits[m]);
                            }
                        } else {
                            nextSel = hits;
                        }
                        bridge.setSelectedPaths(nextSel);
                    }

                    function updateRubberBand(srcItem, localX, localY) {
                        if (!rubberBand.visible) return;
                        var pt = srcItem.mapToItem(viewportArea, localX, localY);
                        lastRubberViewportX = clampViewportX(pt.x);
                        lastRubberViewportY = clampViewportY(pt.y);
                        updateRubberBandRect();

                        // Proportional edge auto-scroll across all 4 views (uses unclamped raw pt for speed)
                        var flick = currentRubberFlick();
                        rubberScrollSpeedX = 0;
                        rubberScrollSpeedY = 0;
                        if (flick) {
                            var fpt = viewportArea.mapToItem(flick, pt.x, pt.y);
                            var edge = 32;
                            if (fpt.y < edge) {
                                rubberScrollSpeedY = -Math.min(36, Math.max(4, Math.round((edge - fpt.y) * 0.9)));
                            } else if (fpt.y > flick.height - edge) {
                                rubberScrollSpeedY = Math.min(36, Math.max(4, Math.round((fpt.y - (flick.height - edge)) * 0.9)));
                            }
                            if (typeof bridge !== "undefined" && bridge.currentViewMode === 3 && !activeRubberIsColumn) {
                                if (fpt.x < edge) {
                                    rubberScrollSpeedX = -Math.min(36, Math.max(4, Math.round((edge - fpt.x) * 0.9)));
                                } else if (fpt.x > flick.width - edge) {
                                    rubberScrollSpeedX = Math.min(36, Math.max(4, Math.round((fpt.x - (flick.width - edge)) * 0.9)));
                                }
                            }
                        }

                        if (rubberDragActive || rubberBand.width > 4 || rubberBand.height > 4) {
                            rubberDragActive = true;
                            computeRubberBandSelection();
                        }
                    }

                    function scrollFlickableByWheel(flick, wheel, mode) {
                        if (!flick) return false;
                        var dy = (wheel.pixelDelta && wheel.pixelDelta.y !== 0)
                                 ? wheel.pixelDelta.y
                                 : (wheel.angleDelta ? wheel.angleDelta.y * 0.5 : 0);
                        var dx = (wheel.pixelDelta && wheel.pixelDelta.x !== 0)
                                 ? wheel.pixelDelta.x
                                 : (wheel.angleDelta ? wheel.angleDelta.x * 0.5 : 0);
                        var originX = (flick.originX !== undefined) ? flick.originX : 0;
                        var originY = (flick.originY !== undefined) ? flick.originY : 0;

                        if (mode === "horizontal" || mode === "horizontal-only") {
                            var d = (mode === "horizontal-only")
                                    ? dx
                                    : (Math.abs(dx) >= Math.abs(dy) ? dx : dy);
                            if (d === 0) return false;
                            var maxX = originX + Math.max(0, flick.contentWidth - flick.width);
                            if (maxX <= originX) return false;
                            var nextX = Math.max(originX, Math.min(maxX, flick.contentX - d));
                            if (nextX !== flick.contentX) {
                                flick.contentX = nextX;
                            }
                            return true;
                        }

                        if (dy === 0) return false;
                        var maxY = originY + Math.max(0, flick.contentHeight - flick.height);
                        if (maxY <= originY) return false;
                        var nextY = Math.max(originY, Math.min(maxY, flick.contentY - dy));
                        if (nextY !== flick.contentY) {
                            flick.contentY = nextY;
                        }
                        return true;
                    }

                    function handleRubberWheel(srcItem, localX, localY, wheel) {
                        if (!rubberBand.visible) return false;
                        var flick = currentRubberFlick();
                        if (!flick) return false;
                        var dy = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y * 0.5;
                        var dx = wheel.pixelDelta.x !== 0 ? wheel.pixelDelta.x : wheel.angleDelta.x * 0.5;
                        var changed = false;
                        if (typeof bridge !== "undefined" && bridge.currentViewMode === 3 && !activeRubberIsColumn) {
                            var d = Math.abs(dx) > Math.abs(dy) ? dx : dy;
                            if (d !== 0) {
                                var maxGX = Math.max(0, flick.contentWidth - flick.width);
                                var nextGX = Math.max(0, Math.min(maxGX, flick.contentX - d));
                                if (nextGX !== flick.contentX) {
                                    flick.contentX = nextGX;
                                    changed = true;
                                }
                            }
                        } else {
                            if (dy !== 0) {
                                var maxY = Math.max(0, flick.contentHeight - flick.height);
                                var nextY = Math.max(0, Math.min(maxY, flick.contentY - dy));
                                if (nextY !== flick.contentY) {
                                    flick.contentY = nextY;
                                    changed = true;
                                }
                            }
                        }
                        var pt = srcItem.mapToItem(viewportArea, localX, localY);
                        lastRubberViewportX = clampViewportX(pt.x);
                        lastRubberViewportY = clampViewportY(pt.y);
                        updateRubberBandRect();
                        if (changed || rubberDragActive || rubberBand.width > 4 || rubberBand.height > 4) {
                            rubberDragActive = true;
                            computeRubberBandSelection();
                        }
                        wheel.accepted = true;
                        return true;
                    }

                    function cancelRubberBand() {
                        rubberScrollSpeedX = 0;
                        rubberScrollSpeedY = 0;
                        rubberDragActive = false;
                        rubberBand.visible = false;
                        activeRubberFlick = null;
                        activeRubberItems = null;
                        activeRubberIsColumn = false;
                    }

                    Timer {
                        id: rubberBandScrollTimer
                        interval: 20
                        repeat: true
                        running: rubberBand.visible && (viewportArea.rubberScrollSpeedX !== 0 || viewportArea.rubberScrollSpeedY !== 0)
                        onTriggered: {
                            var flick = viewportArea.currentRubberFlick();
                            if (!flick) return;
                            var changed = false;
                            if (viewportArea.rubberScrollSpeedY !== 0) {
                                var maxY = Math.max(0, flick.contentHeight - flick.height);
                                var nextY = Math.max(0, Math.min(maxY, flick.contentY + viewportArea.rubberScrollSpeedY));
                                if (nextY !== flick.contentY) {
                                    flick.contentY = nextY;
                                    changed = true;
                                }
                            }
                            if (viewportArea.rubberScrollSpeedX !== 0) {
                                var maxX = Math.max(0, flick.contentWidth - flick.width);
                                var nextX = Math.max(0, Math.min(maxX, flick.contentX + viewportArea.rubberScrollSpeedX));
                                if (nextX !== flick.contentX) {
                                    flick.contentX = nextX;
                                    changed = true;
                                }
                            }
                            if (changed) {
                                viewportArea.rubberDragActive = true;
                                viewportArea.updateRubberBandRect();
                                viewportArea.computeRubberBandSelection();
                            }
                        }
                    }

                    function endRubberBand(srcItem, localX, localY, button, modifiers) {
                        var wasDragged = rubberBand.visible && (rubberDragActive || rubberBand.width > 5 || rubberBand.height > 5);
                        if (rubberBand.visible) {
                            if (wasDragged) {
                                computeRubberBandSelection();
                            }
                            cancelRubberBand();
                            if (wasDragged) return true;
                        }
                        if (button === Qt.RightButton) {
                            rootWindow.contextMenuTarget = typeof bridge !== "undefined" ? bridge.currentPath : "";
                            rootWindow.contextMenuIsDir = true;
                            rootWindow.contextMenuIsBg = true;
                            var pt = srcItem.mapToItem(rootWindow.contentItem, localX, localY);
                            rootWindow.contextMenuX = pt.x;
                            rootWindow.contextMenuY = pt.y;
                            rootWindow.contextMenuVisible = true;
                        } else if (button === Qt.LeftButton) {
                            rootWindow.closeAllToolbarPopups();
                            rootWindow.contextMenuVisible = false;
                            if (typeof bridge !== "undefined" && !(modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                                bridge.clearSelection();
                            }
                        }
                        return false;
                    }

                    // Background click & marquee rubberband selection catcher
                    Rectangle {
                        id: rubberBand
                        objectName: "rubberBandRect"
                        visible: false
                        color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.12)
                        border.color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.65)
                        border.width: 1
                        radius: 2
                        z: 999
                        property real startX: 0
                        property real startY: 0
                    }

                    MouseArea {
                        id: bgMouse
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton | Qt.LeftButton
                        preventStealing: false

                        onPressed: function(mouse) {
                            if (mouse.source !== Qt.MouseEventNotSynthesized) {
                                mouse.accepted = false;
                                return;
                            }
                            if (mouse.button === Qt.LeftButton) {
                                viewportArea.beginRubberBand(bgMouse, mouse.x, mouse.y, mouse.modifiers);
                            }
                        }

                        onPositionChanged: function(mouse) {
                            if (mouse.source === Qt.MouseEventNotSynthesized) {
                                viewportArea.updateRubberBand(bgMouse, mouse.x, mouse.y);
                            }
                        }

                        onReleased: function(mouse) {
                            if (mouse.source === Qt.MouseEventNotSynthesized) {
                                viewportArea.endRubberBand(bgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                            }
                        }

                        onCanceled: viewportArea.cancelRubberBand()
                        onWheel: function(wheel) {
                            if (!viewportArea.handleRubberWheel(bgMouse, wheel.x, wheel.y, wheel)) {
                                wheel.accepted = false;
                            }
                        }
                    }

                    DropArea {
                        id: viewportBgDropArea
                        anchors.fill: parent
                        z: -1
                        function evaluateHover(drag) {
                            if (typeof bridge === "undefined") {
                                drag.accepted = false;
                                return false;
                            }
                            rootWindow.updateDragAutoScroll(drag.y);
                            var paths = rootWindow.extractDropPaths(drag);
                            if (!paths || paths.length === 0) {
                                drag.accepted = false;
                                rootWindow.clearDndHover();
                                return false;
                            }
                            var allowed = bridge.canDropPaths(paths, bridge.currentPath, -1);
                            rootWindow.dndHoverTarget = bridge.currentPath;
                            rootWindow.dndDropAllowed = allowed;
                            rootWindow.dndActionHint = allowed ? bridge.dropActionLabel(paths, bridge.currentPath, -1) : "Cannot drop here";
                            drag.accepted = allowed;
                            return allowed;
                        }
                        onEntered: function(drag) { evaluateHover(drag); }
                        onPositionChanged: function(drag) { evaluateHover(drag); }
                        onExited: {
                            if (rootWindow.dndHoverTarget === (typeof bridge !== "undefined" ? bridge.currentPath : "")) {
                                rootWindow.clearDndHover();
                            } else {
                                rootWindow.dndAutoScrollDir = 0;
                            }
                        }
                        onDropped: function(drop) {
                            var paths = rootWindow.extractDropPaths(drop);
                            rootWindow.clearDndHover();
                            if (typeof bridge !== "undefined" && paths && paths.length > 0 && bridge.performDropPaths(paths, bridge.currentPath, -1)) {
                                drop.acceptProposedAction();
                            }
                        }
                    }

                    // Active Drag & Drop feedback pill
                    Rectangle {
                        visible: rootWindow.dndActionHint !== ""
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 12
                        z: 997
                        radius: 8
                        height: 26
                        width: dndPillLbl.implicitWidth + 24
                        color: rootWindow.dndDropAllowed ? rootWindow.menuBg : "#3D181C"
                        border.color: rootWindow.dndDropAllowed ? rootWindow.accentColor : "#FF453A"
                        border.width: 1

                        Text {
                            id: dndPillLbl
                            anchors.centerIn: parent
                            text: rootWindow.dndActionHint
                            color: rootWindow.dndDropAllowed ? rootWindow.textPrimary : "#FF8A80"
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }

                    // ── STANDARD 4 FILE VIEWS (hidden on special pages unless searching from This Computer) ─
                    Item {
                        id: viewsContainer
                        anchors.fill: parent
                        visible: typeof bridge === "undefined" || !bridge.isSpecialPage || (bridge.isThisComputer && bridge.isSearching)

                        property real navOffsetY: 0
                        transform: Translate { y: viewsContainer.navOffsetY }

                        ParallelAnimation {
                            id: folderNavAnim
                            NumberAnimation {
                                target: viewsContainer
                                property: "opacity"
                                from: 0.72
                                to: 1.0
                                duration: rootWindow.motion.navMs
                                easing.type: rootWindow.motion.ease
                            }
                            NumberAnimation {
                                target: viewsContainer
                                property: "navOffsetY"
                                from: 6
                                to: 0
                                duration: rootWindow.motion.navMs
                                easing.type: rootWindow.motion.ease
                            }
                        }

                        Connections {
                            target: typeof bridge !== "undefined" ? bridge : null
                            function onCurrentPathChanged() {
                                if (!rootWindow.motion.reduced) {
                                    folderNavAnim.restart();
                                } else {
                                    folderNavAnim.stop();
                                    viewsContainer.opacity = 1.0;
                                    viewsContainer.navOffsetY = 0;
                                }
                            }
                        }

                        // ── VIEW 0: ICONS / GRID VIEW ───────────────────
                        FilesGridView {
                            id: gridViewComp
                            appWin: rootWindow
                            viewportArea: viewportArea
                            rubberBandVisible: rubberBand.visible
                            anchors.fill: parent
                        }

                        // ── VIEW 1: LIST / TABLE VIEW ───────────────────
                        FilesListView {
                            id: listViewComp
                            appWin: rootWindow
                            viewportArea: viewportArea
                            rubberBandVisible: rubberBand.visible
                            anchors.fill: parent
                        }

                        // ── VIEW 2: MULTI-COLUMN BROWSER ────────────────
                        FilesColumnView {
                            id: columnViewComp
                            appWin: rootWindow
                            viewportArea: viewportArea
                            rubberBandVisible: rubberBand.visible
                            anchors.fill: parent
                        }

                        // ── VIEW 3: GALLERY VIEW ────────────────────────
                        FilesGalleryView {
                            id: galleryViewComp
                            appWin: rootWindow
                            viewportArea: viewportArea
                            rubberBandVisible: rubberBand.visible
                            anchors.fill: parent
                        }
                    }

                    // ── SPECIAL PAGE: THIS COMPUTER ─────────────────────
                    FilesThisComputerView {
                        id: thisComputerView
                        appWin: rootWindow
                        anchors.fill: parent
                        z: 20
                        visible: typeof bridge !== "undefined" && bridge.isThisComputer && !bridge.isSearching
                    }

                    // Type-to-jump transient pill
                    Rectangle {
                        visible: rootWindow.typeJumpBuffer !== ""
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 12
                        z: 998
                        radius: 6
                        height: 24
                        width: Math.min(220, tjText.implicitWidth + 18)
                        color: rootWindow.menuBg
                        border.color: rootWindow.accentColor
                        border.width: 1

                        Text {
                            id: tjText
                            anchors.centerIn: parent
                            text: rootWindow.typeJumpBuffer
                            color: rootWindow.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            elide: Text.ElideLeft
                            width: Math.min(200, implicitWidth)
                        }
                    }
                }

                // ── Universal Toggleable Preview Inspector Pane (Ctrl+I, all 4 views) ──
                FilesInspectorPane {
                    id: universalInspector
                    appWin: rootWindow
                }
            }

            // ── Bottom Status Bar ───────────────────────────────────────
            FilesStatusBar {
                id: statusBarPane
                appWin: rootWindow
            }
        }

        FilesContextMenu {
            id: contextMenuLayer
            appWin: rootWindow
        }

        // ── Toolbar Dropdown Popups (Sort, Overflow, Collapsed Breadcrumb) ──
        MouseArea {
            anchors.fill: parent
            z: 214
            visible: rootWindow.toolbarSortMenuVisible || rootWindow.toolbarOverflowVisible || rootWindow.breadcrumbPopupVisible
            acceptedButtons: Qt.AllButtons
            onPressed: rootWindow.closeAllToolbarPopups()
        }

        // Sort By Menu
        Rectangle {
            visible: rootWindow.toolbarSortMenuVisible || opacity > 0.01
            enabled: rootWindow.toolbarSortMenuVisible
            opacity: rootWindow.toolbarSortMenuVisible ? 1.0 : 0.0
            scale: rootWindow.toolbarSortMenuVisible ? 1.0 : 0.96
            transformOrigin: Item.TopLeft
            Behavior on opacity { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            Behavior on scale { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            z: 215
            width: 170
            height: sortMenuCol.implicitHeight + 10
            x: Math.max(8, Math.min(rootWindow.width - width - 8, rootWindow.toolbarSortMenuX))
            y: Math.max(8, Math.min(rootWindow.height - height - 8, rootWindow.toolbarSortMenuY))
            radius: 9
            color: rootWindow.menuBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            Column {
                id: sortMenuCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 5
                spacing: 2

                Repeater {
                    model: [
                        { col: "name", label: "Name" },
                        { col: "modified", label: "Date Modified" },
                        { col: "size", label: "Size" },
                        { col: "kind", label: "Kind" }
                    ]

                    delegate: Rectangle {
                        width: sortMenuCol.width
                        height: 28
                        radius: 6
                        readonly property bool isActive: typeof bridge !== "undefined" && bridge.sortColumn === modelData.col
                        color: sortRowMouse.containsMouse ? rootWindow.selectedBg : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            TinexusVectorIcon {
                                visible: isActive
                                name: "check"
                                size: 12
                                color: rootWindow.accentColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Item { visible: !isActive; width: 12; height: 12 }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: rootWindow.textPrimary
                                font.pixelSize: 12
                                font.weight: isActive ? Font.DemiBold : Font.Normal
                            }

                            TinexusVectorIcon {
                                visible: isActive
                                name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                                size: 10
                                color: rootWindow.accentColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }

                        MouseArea {
                            id: sortRowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    var asc = bridge.sortColumn !== modelData.col ? true : !bridge.sortAscending;
                                    bridge.sortBy(modelData.col, asc);
                                }
                                rootWindow.closeAllToolbarPopups();
                            }
                        }
                    }
                }
            }
        }

        // Toolbar Overflow Menu (< 820px)
        Rectangle {
            visible: rootWindow.toolbarOverflowVisible || opacity > 0.01
            enabled: rootWindow.toolbarOverflowVisible
            opacity: rootWindow.toolbarOverflowVisible ? 1.0 : 0.0
            scale: rootWindow.toolbarOverflowVisible ? 1.0 : 0.96
            transformOrigin: Item.TopRight
            Behavior on opacity { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            Behavior on scale { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            z: 215
            width: 210
            height: overflowCol.implicitHeight + 10
            x: Math.max(8, Math.min(rootWindow.width - width - 8, rootWindow.toolbarOverflowX - width + 28))
            y: Math.max(8, Math.min(rootWindow.height - height - 8, rootWindow.toolbarOverflowY))
            radius: 9
            color: rootWindow.menuBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            Column {
                id: overflowCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 5
                spacing: 2

                Repeater {
                    model: [
                        { id: "newfolder", label: "New Folder", icon: "actions/new-folder", sc: "Ctrl+Shift+N" },
                        { id: "newtab", label: "New Tab", icon: "plus", sc: "Ctrl+T" },
                        { id: "up", label: "Go Up", icon: "up", sc: "Alt+Up" },
                        { id: "hidden", label: (typeof bridge !== "undefined" && bridge.showHiddenFiles) ? "Hide Hidden Files" : "Show Hidden Files",
                          icon: (typeof bridge !== "undefined" && bridge.showHiddenFiles) ? "eye" : "eye-off", sc: "Ctrl+H" },
                        { id: "inspector", label: (typeof bridge !== "undefined" && bridge.previewVisible) ? "Hide Inspector" : "Show Inspector",
                          icon: "inspector", sc: "Ctrl+I" },
                        { id: "refresh", label: "Refresh", icon: "refresh", sc: "F5" },
                        { id: "computer", label: "This Computer", icon: "sidebar/drive", sc: "" },
                        { id: "about", label: "About Files", icon: "actions/info", sc: "" }
                    ]

                    delegate: Rectangle {
                        width: overflowCol.width
                        height: 28
                        radius: 6
                        color: ovMouse.containsMouse ? rootWindow.selectedBg : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            TinexusVectorIcon {
                                name: modelData.icon
                                size: 14
                                color: rootWindow.textSecondary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: rootWindow.textPrimary
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }

                            Text {
                                text: modelData.sc
                                color: rootWindow.textMuted
                                font.pixelSize: 11
                            }
                        }

                        MouseArea {
                            id: ovMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.closeAllToolbarPopups();
                                if (modelData.id === "newfolder") {
                                    rootWindow.newFolderTargetDir = "";
                                    rootWindow.newFolderDialogVisible = true;
                                }
                                else if (modelData.id === "newtab" && typeof bridge !== "undefined") bridge.createTab();
                                else if (modelData.id === "up" && typeof bridge !== "undefined") bridge.goUp();
                                else if (modelData.id === "hidden" && typeof bridge !== "undefined") bridge.toggleHiddenFiles();
                                else if (modelData.id === "inspector" && typeof bridge !== "undefined") bridge.togglePreview();
                                else if (modelData.id === "refresh" && typeof bridge !== "undefined") bridge.refresh();
                                else if (modelData.id === "computer" && typeof bridge !== "undefined") bridge.cd("tinexus://computer");
                                else if (modelData.id === "about") rootWindow.openAboutWindow();
                            }
                        }
                    }
                }
            }
        }

        // Collapsed Breadcrumb Ancestor Menu
        Rectangle {
            visible: rootWindow.breadcrumbPopupVisible || opacity > 0.01
            enabled: rootWindow.breadcrumbPopupVisible
            opacity: rootWindow.breadcrumbPopupVisible ? 1.0 : 0.0
            scale: rootWindow.breadcrumbPopupVisible ? 1.0 : 0.96
            transformOrigin: Item.TopLeft
            Behavior on opacity { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            Behavior on scale { NumberAnimation { duration: rootWindow.motion.menuMs; easing.type: rootWindow.motion.ease } }
            z: 215
            width: 190
            height: crumbPopCol.implicitHeight + 10
            x: Math.max(8, Math.min(rootWindow.width - width - 8, rootWindow.breadcrumbPopupX))
            y: Math.max(8, Math.min(rootWindow.height - height - 8, rootWindow.breadcrumbPopupY))
            radius: 9
            color: rootWindow.menuBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            Column {
                id: crumbPopCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 5
                spacing: 2

                Repeater {
                    model: rootWindow.breadcrumbHiddenItems
                    delegate: Rectangle {
                        width: crumbPopCol.width
                        height: 28
                        radius: 6
                        color: cpMouse.containsMouse ? rootWindow.selectedBg : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            TinexusVectorIcon {
                                name: "folder"
                                size: 14
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.label || ""
                                color: rootWindow.textPrimary
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }
                        }

                        MouseArea {
                            id: cpMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.closeAllToolbarPopups();
                                if (typeof bridge !== "undefined" && modelData.path) {
                                    bridge.cd(modelData.path);
                                }
                            }
                        }
                    }
                }
            }
        }

        FilesModals {
            id: modalsLayer
            appWin: rootWindow
        }
    }
}
