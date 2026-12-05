// ============================================================================
// FilesWindow.qml — High-fidelity Qt6 / QML File Manager for Tinexus Platform
// 4 View Modes: Icons, List, Columns (with Inspector Pane), Gallery
// Context Menu: Open, Copy, Cut, Paste, Rename, Delete
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    width: 860
    height: 540
    minimumWidth: 720
    minimumHeight: 450
    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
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
    readonly property color selectedBg: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, isDark ? 0.28 : 0.16)
    readonly property color menuBg: pal.bgCard
    readonly property color modalBg: pal.bgCard
    readonly property color errorColor: pal.error
    readonly property color successColor: pal.success
    readonly property color warningColor: pal.warning
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: typeof bridge !== "undefined" ? ("Files — " + bridge.currentDirName) : "Files"

    // Context menu states
    property bool contextMenuVisible: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property string contextMenuTarget: ""
    property bool contextMenuIsDir: false
    property bool contextMenuIsBg: false

    // Modal dialog states
    property bool newFolderDialogVisible: false
    property bool renameDialogVisible: false
    property string renameTarget: ""
    property bool quickLookVisible: false
    property string quickLookTarget: ""
    property bool getInfoVisible: false
    property string getInfoTarget: ""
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
    property string confirmDestroyMode: "" // "empty_trash" | "perm_single" | "perm_selected"
    property string confirmDestroyTarget: ""
    property string confirmDestroyTitle: ""
    property string confirmDestroyBody: ""
    property string confirmDestroyButtonLabel: "Delete Permanently"

    function requestEmptyTrash() {
        var count = (typeof bridge !== "undefined") ? bridge.itemCount : 0;
        rootWindow.confirmDestroyMode = "empty_trash";
        rootWindow.confirmDestroyTarget = "";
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
        rootWindow.confirmDestroyTitle = "Delete \"" + baseName + "\" Permanently?";
        rootWindow.confirmDestroyBody = "This item will be permanently removed from disk. This action cannot be undone.";
        rootWindow.confirmDestroyButtonLabel = "Delete Permanently";
        rootWindow.confirmDestroyVisible = true;
    }

    function requestPermanentDeleteSelected() {
        if (typeof bridge === "undefined") return;
        var count = bridge.selectedCount;
        if (count <= 0) return;
        if (count === 1 && bridge.selectedPath !== "") {
            requestPermanentDeleteSingle(bridge.selectedPath);
            return;
        }
        rootWindow.confirmDestroyMode = "perm_selected";
        rootWindow.confirmDestroyTarget = "";
        rootWindow.confirmDestroyTitle = "Delete " + count + " Items Permanently?";
        rootWindow.confirmDestroyBody = "All " + count + " selected items in the Trash will be permanently removed from disk. This action cannot be undone.";
        rootWindow.confirmDestroyButtonLabel = "Delete Permanently";
        rootWindow.confirmDestroyVisible = true;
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
        var list = bridge.fileList;
        if (!list || list.length === 0) return;

        var mode = bridge.currentViewMode;
        var step = 0;
        if (mode === 0) {
            var cols = Math.max(1, Math.floor(grid.width / 110));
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
        var curIdx = -1;
        if (curPath !== "") {
            for (var i = 0; i < list.length; ++i) {
                if (list[i].path === curPath) {
                    curIdx = i;
                    break;
                }
            }
        }
        var nextIdx = curIdx < 0 ? 0 : Math.max(0, Math.min(list.length - 1, curIdx + step));
        var targetPath = list[nextIdx].path;
        if (extend) {
            bridge.selectRange(targetPath);
        } else {
            bridge.selectItem(targetPath);
        }
        if (mode === 0) grid.positionViewAtIndex(nextIdx, GridView.Contain);
        else if (mode === 1) listView.positionViewAtIndex(nextIdx, ListView.Contain);
        else if (mode === 3) galleryStripList.positionViewAtIndex(nextIdx, ListView.Contain);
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
        rootWindow.getInfoTarget = p;
        rootWindow.getInfoVisible = true;
    }

    // Phase 3: Interactive Address Bar & Search states
    property bool addressBarEditMode: false

    // Phase 3 Shortcuts: Ctrl+F (Search), Ctrl+L (Address bar), Escape (Cancel search/edit)
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            searchInput.forceActiveFocus();
            searchInput.selectAll();
        }
    }

    Shortcut {
        sequence: "Ctrl+L"
        onActivated: {
            rootWindow.addressBarEditMode = true;
            addressInput.text = typeof bridge !== "undefined" ? bridge.currentPath : "/";
            addressInput.forceActiveFocus();
            addressInput.selectAll();
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: rootWindow.confirmDestroyVisible || rootWindow.quickLookVisible || rootWindow.getInfoVisible || rootWindow.openWithDialogVisible ||
                 rootWindow.contextMenuVisible || (typeof bridge !== "undefined" && bridge.isSearching) || rootWindow.addressBarEditMode
        onActivated: {
            if (rootWindow.confirmDestroyVisible) {
                rootWindow.confirmDestroyVisible = false;
                return;
            }
            if (rootWindow.quickLookVisible) {
                rootWindow.quickLookVisible = false;
                return;
            }
            if (rootWindow.getInfoVisible) {
                rootWindow.getInfoVisible = false;
                return;
            }
            if (rootWindow.openWithDialogVisible) {
                rootWindow.openWithDialogVisible = false;
                return;
            }
            if (rootWindow.contextMenuVisible) {
                rootWindow.contextMenuVisible = false;
                return;
            }
            rootWindow.addressBarEditMode = false;
            searchDebounceTimer.stop();
            searchInput.text = "";
            searchInput.focus = false;
            if (typeof bridge !== "undefined") {
                bridge.clearAddressError();
                bridge.clearSearch();
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+I"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.togglePreview();
            }
        }
    }

    Shortcut {
        sequence: "Space"
        enabled: !rootWindow.isInputFocused && !rootWindow.newFolderDialogVisible && !rootWindow.renameDialogVisible && !rootWindow.getInfoVisible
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
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.toggleHiddenFiles();
            }
        }
    }

    // Phase 4 Shortcuts: Multi-Tab Navigation
    Shortcut {
        sequence: "Ctrl+T"
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.createTab();
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+W"
        onActivated: {
            if (typeof bridge !== "undefined") {
                bridge.closeTab(bridge.activeTabIndex);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Tab"
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex + 1) % bridge.tabCount);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Shift+Tab"
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex - 1 + bridge.tabCount) % bridge.tabCount);
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Backtab"
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.tabCount > 1) {
                bridge.switchTab((bridge.activeTabIndex - 1 + bridge.tabCount) % bridge.tabCount);
            }
        }
    }

    Shortcut { sequence: "Alt+1"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 0) bridge.switchTab(0); }
    Shortcut { sequence: "Alt+2"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 1) bridge.switchTab(1); }
    Shortcut { sequence: "Alt+3"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 2) bridge.switchTab(2); }
    Shortcut { sequence: "Alt+4"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 3) bridge.switchTab(3); }
    Shortcut { sequence: "Alt+5"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 4) bridge.switchTab(4); }
    Shortcut { sequence: "Alt+6"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 5) bridge.switchTab(5); }
    Shortcut { sequence: "Alt+7"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 6) bridge.switchTab(6); }
    Shortcut { sequence: "Alt+8"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 7) bridge.switchTab(7); }
    Shortcut { sequence: "Alt+9"; onActivated: if (typeof bridge !== "undefined" && bridge.tabCount > 8) bridge.switchTab(8); }

    // Phase 7 Keyboard Shortcuts: Direct execution via existing bridge methods
    readonly property bool isInputFocused: (typeof addressInput !== "undefined" && addressInput.activeFocus) ||
                                           (typeof searchInput !== "undefined" && searchInput.activeFocus) ||
                                           (typeof renameInput !== "undefined" && renameInput.activeFocus) ||
                                           (typeof newFolderInput !== "undefined" && newFolderInput.activeFocus)

    Shortcut {
        sequence: "Ctrl+A"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.selectAll();
        }
    }

    Shortcut {
        sequence: "Ctrl+C"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.copySelected();
        }
    }

    Shortcut {
        sequence: "Ctrl+X"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.cutSelected();
        }
    }

    Shortcut {
        sequence: "Ctrl+V"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.pasteItem();
        }
    }

    Shortcut {
        sequence: "Delete"
        enabled: !rootWindow.isInputFocused && !rootWindow.confirmDestroyVisible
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
        sequence: "F2"
        enabled: !rootWindow.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                rootWindow.renameTarget = bridge.selectedPath;
                rootWindow.renameDialogVisible = true;
            }
        }
    }

    Shortcut {
        sequence: "Return"
        enabled: !rootWindow.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                var details = bridge.selectedItemDetails;
                bridge.openItem(bridge.selectedPath, details.isDir === true);
            }
        }
    }

    Shortcut {
        sequence: "Enter"
        enabled: !rootWindow.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.selectedPath !== "") {
                var details = bridge.selectedItemDetails;
                bridge.openItem(bridge.selectedPath, details.isDir === true);
            }
        }
    }

    Shortcut {
        sequence: "Backspace"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goUp();
        }
    }

    Shortcut {
        sequence: "Alt+Up"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goUp();
        }
    }

    Shortcut {
        sequence: "Alt+Left"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goBack();
        }
    }

    Shortcut {
        sequence: "Alt+Right"
        enabled: !rootWindow.isInputFocused
        onActivated: {
            if (typeof bridge !== "undefined") bridge.goForward();
        }
    }

    readonly property bool allowNavArrows: !rootWindow.isInputFocused && !rootWindow.contextMenuVisible &&
                                           !rootWindow.quickLookVisible && !rootWindow.getInfoVisible &&
                                           !rootWindow.newFolderDialogVisible && !rootWindow.renameDialogVisible &&
                                           !rootWindow.openWithDialogVisible
    Shortcut { sequence: "Up"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, -1, false) }
    Shortcut { sequence: "Down"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, 1, false) }
    Shortcut { sequence: "Left"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(-1, 0, false) }
    Shortcut { sequence: "Right"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(1, 0, false) }
    Shortcut { sequence: "Shift+Up"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, -1, true) }
    Shortcut { sequence: "Shift+Down"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(0, 1, true) }
    Shortcut { sequence: "Shift+Left"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(-1, 0, true) }
    Shortcut { sequence: "Shift+Right"; enabled: rootWindow.allowNavArrows; onActivated: rootWindow.moveKeyboardSelection(1, 0, true) }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onSearchQueryChanged() {
            if (typeof bridge !== "undefined" && searchInput.text !== bridge.searchQuery) {
                searchInput.text = bridge.searchQuery;
            }
        }
    }

    Timer {
        id: searchDebounceTimer
        interval: 160
        repeat: false
        onTriggered: {
            if (typeof bridge !== "undefined") {
                if (searchInput.text.trim() === "") {
                    bridge.clearSearch();
                } else {
                    bridge.startSearch(searchInput.text, true);
                }
            }
        }
    }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.windowBg
        borderColor: rootWindow.borderSubtle
        borderWidth: isSharp ? 0 : 1

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── 1. Top Window Bar & Toolbar ─────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            height: 52
            color: rootWindow.toolbarBg
            border.color: rootWindow.borderSubtle
            border.width: 1
            z: 20

            MouseArea {
                anchors.fill: parent
                z: -1
                onPressed: rootWindow.startSystemMove()
                onDoubleClicked: {
                    if (rootWindow.visibility === Window.Maximized) {
                        rootWindow.showNormal();
                    } else {
                        rootWindow.showMaximized();
                    }
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                // Navigation: Back / Forward / Up
                Row {
                    spacing: 4
                    Layout.alignment: Qt.AlignVCenter

                    Rectangle {
                        width: 28; height: 28; radius: 7
                        color: (typeof bridge !== "undefined" && bridge.canGoBack) ? (bMouse.pressed ? rootWindow.pressBg : (bMouse.containsMouse ? rootWindow.hoverBg : "transparent")) : "transparent"
                        opacity: (typeof bridge !== "undefined" && bridge.canGoBack) ? 1.0 : 0.35
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "chevron-left"
                            size: 13
                            color: (typeof bridge !== "undefined" && bridge.canGoBack) ? rootWindow.textPrimary : rootWindow.textMuted
                        }
                        MouseArea {
                            id: bMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            enabled: typeof bridge !== "undefined" && bridge.canGoBack
                            onClicked: bridge.goBack()
                        }
                    }

                    Rectangle {
                        width: 28; height: 28; radius: 7
                        color: (typeof bridge !== "undefined" && bridge.canGoForward) ? (fMouse.pressed ? rootWindow.pressBg : (fMouse.containsMouse ? rootWindow.hoverBg : "transparent")) : "transparent"
                        opacity: (typeof bridge !== "undefined" && bridge.canGoForward) ? 1.0 : 0.35
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "chevron-right"
                            size: 13
                            color: (typeof bridge !== "undefined" && bridge.canGoForward) ? rootWindow.textPrimary : rootWindow.textMuted
                        }
                        MouseArea {
                            id: fMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            enabled: typeof bridge !== "undefined" && bridge.canGoForward
                            onClicked: bridge.goForward()
                        }
                    }

                    Rectangle {
                        width: 28; height: 28; radius: 7
                        color: uMouse.pressed ? rootWindow.pressBg : (uMouse.containsMouse ? rootWindow.hoverBg : "transparent")
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "arrow-up"
                            size: 13
                            color: rootWindow.textPrimary
                        }
                        MouseArea {
                            id: uMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { if (typeof bridge !== "undefined") bridge.goUp() }
                        }
                    }
                }

                // 4-Segment View Mode Switcher [ Icons | List | Columns | Gallery ]
                Rectangle {
                    height: 28
                    width: 144
                    radius: 7
                    color: rootWindow.inputBg
                    border.color: rootWindow.borderSubtle
                    border.width: 1
                    Layout.alignment: Qt.AlignVCenter

                    Row {
                        anchors.fill: parent

                        Repeater {
                            model: [
                                { iconName: "view-icons", mode: 0, tip: "Icons" },
                                { iconName: "view-list", mode: 1, tip: "List" },
                                { iconName: "view-columns", mode: 2, tip: "Columns" },
                                { iconName: "view-gallery", mode: 3, tip: "Gallery" }
                            ]

                            delegate: Rectangle {
                                width: 36
                                height: 28
                                radius: 6
                                readonly property bool isActive: typeof bridge !== "undefined" && bridge.currentViewMode === modelData.mode
                                color: isActive ? rootWindow.accentColor : (segMouse.pressed ? rootWindow.pressBg : (segMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                                Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                TinexusVectorIcon {
                                    anchors.centerIn: parent
                                    name: modelData.iconName
                                    size: 14
                                    color: isActive ? rootWindow.accentBtnText : rootWindow.textSecondary
                                }

                                MouseArea {
                                    id: segMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined") {
                                            bridge.currentViewMode = modelData.mode;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // New Folder Button (+) — clean borderless toolbar pill
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    color: newFMouse.pressed ? rootWindow.pressBg : (newFMouse.containsMouse ? rootWindow.hoverBg : "transparent")
                    Layout.alignment: Qt.AlignVCenter
                    ToolTip.visible: newFMouse.containsMouse
                    ToolTip.text: "New Folder (Ctrl+Shift+N)"
                    ToolTip.delay: 400

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 13
                        color: rootWindow.textPrimary
                    }

                    MouseArea {
                        id: newFMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: rootWindow.newFolderDialogVisible = true
                    }
                }

                // Hidden Files Toggle Button (Ctrl+H)
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    readonly property bool activeHidden: typeof bridge !== "undefined" && bridge.showHiddenFiles
                    color: activeHidden ? Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.22)
                                        : (hidMouse.pressed ? rootWindow.pressBg : (hidMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                    Layout.alignment: Qt.AlignVCenter
                    ToolTip.visible: hidMouse.containsMouse
                    ToolTip.text: "Toggle Hidden Files (Ctrl+H)"
                    ToolTip.delay: 400

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "eye"
                        size: 14
                        color: parent.activeHidden ? rootWindow.accentColor : rootWindow.textPrimary
                    }

                    MouseArea {
                        id: hidMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.toggleHiddenFiles();
                        }
                    }
                }

                // Preview Inspector Toggle Button (Ctrl+I)
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    readonly property bool activePreview: typeof bridge !== "undefined" && bridge.previewVisible
                    color: activePreview ? Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.22)
                                         : (prevToggleMouse.pressed ? rootWindow.pressBg : (prevToggleMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                    Layout.alignment: Qt.AlignVCenter
                    ToolTip.visible: prevToggleMouse.containsMouse
                    ToolTip.text: "Show Preview Inspector (Ctrl+I)"
                    ToolTip.delay: 400

                    Row {
                        anchors.centerIn: parent
                        spacing: 2
                        Rectangle {
                            width: 7; height: 11; radius: 1.5
                            color: "transparent"
                            border.width: 1.3
                            border.color: (typeof bridge !== "undefined" && bridge.previewVisible) ? rootWindow.accentColor : rootWindow.textPrimary
                        }
                        Rectangle {
                            width: 4; height: 11; radius: 1
                            color: (typeof bridge !== "undefined" && bridge.previewVisible) ? rootWindow.accentColor : rootWindow.textSecondary
                        }
                    }

                    MouseArea {
                        id: prevToggleMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.togglePreview();
                        }
                    }
                }

                // Path Breadcrumb & Editable Address Bar (Ctrl+L)
                Rectangle {
                    id: addressBarContainer
                    Layout.fillWidth: true
                    Layout.minimumWidth: 110
                    height: 28
                    radius: 6
                    clip: true
                    color: rootWindow.inputBg
                    border.color: (typeof bridge !== "undefined" && bridge.addressError !== "")
                                  ? rootWindow.pal.error
                                  : (rootWindow.addressBarEditMode ? rootWindow.acc.focus_ring : rootWindow.borderSubtle)
                    border.width: (rootWindow.addressBarEditMode || (typeof bridge !== "undefined" && bridge.addressError !== "")) ? 2 : 1
                    Layout.alignment: Qt.AlignVCenter

                    // Interactive Clickable Breadcrumb Display Mode
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 6
                        visible: !rootWindow.addressBarEditMode

                        FileVectorIcon {
                            iconKind: "folder"
                            iconName: (typeof bridge !== "undefined" && bridge.isInTrash) ? "user-trash" : "inode-directory"
                            isDir: true
                            iconSize: 16
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Item {
                            id: pathFieldWrapper
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            MouseArea {
                                id: emptyPathClickMouse
                                anchors.fill: parent
                                z: 0
                                cursorShape: Qt.IBeamCursor
                                onClicked: {
                                    rootWindow.addressBarEditMode = true;
                                    addressInput.text = typeof bridge !== "undefined" ? bridge.currentPath : "/";
                                    addressInput.forceActiveFocus();
                                    addressInput.selectAll();
                                }
                            }

                            Flickable {
                                id: crumbFlick
                                z: 1
                                width: Math.min(crumbRow.implicitWidth, parent.width)
                                height: parent.height
                                clip: true
                                interactive: contentWidth > width
                                contentWidth: crumbRow.implicitWidth
                                contentHeight: height
                                boundsBehavior: Flickable.StopAtBounds
                                onContentWidthChanged: {
                                    if (contentWidth > width) {
                                        contentX = contentWidth - width
                                    }
                                }

                                Row {
                                    id: crumbRow
                                    height: parent.height
                                    spacing: 2

                                    Repeater {
                                        model: typeof bridge !== "undefined" ? bridge.breadcrumbs : []

                                        delegate: Row {
                                            height: parent.height
                                            spacing: 2

                                            Text {
                                                visible: index > 0
                                                text: "›"
                                                color: rootWindow.textMuted
                                                font.pixelSize: 12
                                                anchors.verticalCenter: parent.verticalCenter
                                            }

                                            Rectangle {
                                                id: crumbItemRect
                                                readonly property bool isLast: index === (typeof bridge !== "undefined" ? bridge.breadcrumbs.length - 1 : 0)
                                                width: crumbLbl.implicitWidth + 10
                                                height: 22
                                                radius: 5
                                                anchors.verticalCenter: parent.verticalCenter
                                                color: crumbMouse.containsMouse ? rootWindow.hoverBg : "transparent"

                                                Text {
                                                    id: crumbLbl
                                                    anchors.centerIn: parent
                                                    text: modelData.label || ""
                                                    color: crumbItemRect.isLast ? rootWindow.textPrimary : rootWindow.textSecondary
                                                    font.pixelSize: 12
                                                    font.weight: crumbItemRect.isLast ? Font.DemiBold : Font.Normal
                                                }

                                                MouseArea {
                                                    id: crumbMouse
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: {
                                                        if (typeof bridge !== "undefined" && modelData.path) {
                                                            bridge.cd(modelData.path);
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Item {
                            width: 16
                            height: 16
                            Layout.alignment: Qt.AlignVCenter
                            TinexusVectorIcon {
                                anchors.centerIn: parent
                                name: "refresh"
                                size: 13
                                color: refMouse.containsMouse ? rootWindow.accentColor : rootWindow.textSecondary
                            }
                            MouseArea {
                                id: refMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { if (typeof bridge !== "undefined") bridge.refresh() }
                            }
                        }
                    }

                    // Editable Address Input Mode
                    TextInput {
                        id: addressInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        visible: rootWindow.addressBarEditMode
                        clip: true
                        color: rootWindow.textPrimary
                        font.pixelSize: 12
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true

                        onVisibleChanged: {
                            if (visible) {
                                forceActiveFocus();
                                selectAll();
                            }
                        }

                        onActiveFocusChanged: {
                            if (!activeFocus && rootWindow.addressBarEditMode) {
                                rootWindow.addressBarEditMode = false;
                                if (typeof bridge !== "undefined") bridge.clearAddressError();
                            }
                        }

                        onTextChanged: {
                            if (typeof bridge !== "undefined" && bridge.addressError !== "") {
                                bridge.clearAddressError();
                            }
                        }

                        Keys.onReturnPressed: commitAddress()
                        Keys.onEnterPressed: commitAddress()
                        Keys.onEscapePressed: {
                            rootWindow.addressBarEditMode = false;
                            if (typeof bridge !== "undefined") bridge.clearAddressError();
                        }

                        function commitAddress() {
                            if (typeof bridge !== "undefined") {
                                var ok = bridge.navigateToPath(text);
                                if (ok) {
                                    rootWindow.addressBarEditMode = false;
                                }
                            }
                        }
                    }
                }

                // Toolbar Search Bar (Ctrl+F)
                Rectangle {
                    id: searchBarBox
                    width: searchInput.activeFocus || (searchInput.text.length > 0) ? 175 : 130
                    height: 28
                    radius: 6
                    clip: true
                    color: rootWindow.inputBg
                    border.color: searchInput.activeFocus ? rootWindow.acc.focus_ring : rootWindow.borderSubtle
                    border.width: searchInput.activeFocus ? 2 : 1
                    Layout.alignment: Qt.AlignVCenter

                    Behavior on width {
                        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        cursorShape: Qt.IBeamCursor
                        onClicked: searchInput.forceActiveFocus()
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 6

                        TinexusVectorIcon {
                            name: "search"
                            size: 12
                            color: rootWindow.textMuted
                            Layout.alignment: Qt.AlignVCenter
                        }

                        TextInput {
                            id: searchInput
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: rootWindow.textPrimary
                            font.pixelSize: 12
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            selectByMouse: true

                            Text {
                                text: typeof bridge !== "undefined" ? ("Search " + bridge.currentDirName) : "Search"
                                color: rootWindow.textMuted
                                font.pixelSize: 12
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                visible: !searchInput.text && !searchInput.activeFocus
                            }

                            onTextChanged: {
                                if (typeof bridge === "undefined") return;
                                if (text.trim() === "") {
                                    searchDebounceTimer.stop();
                                    if (bridge.isSearching || bridge.searchQuery !== "") {
                                        bridge.clearSearch();
                                    }
                                } else if (bridge.searchQuery !== text) {
                                    searchDebounceTimer.restart();
                                }
                            }

                            Keys.onEscapePressed: {
                                searchDebounceTimer.stop();
                                searchInput.text = "";
                                searchInput.focus = false;
                                if (typeof bridge !== "undefined") {
                                    bridge.clearSearch();
                                }
                            }
                        }

                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            color: "transparent"
                            visible: searchInput.text.length > 0
                            Layout.alignment: Qt.AlignVCenter

                            TinexusVectorIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 9
                                color: clearMouse.containsMouse ? rootWindow.textPrimary : rootWindow.textMuted
                            }

                            MouseArea {
                                id: clearMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchDebounceTimer.stop();
                                    searchInput.text = "";
                                    if (typeof bridge !== "undefined") {
                                        bridge.clearSearch();
                                    }
                                }
                            }
                        }
                    }
                }

                // Top-Right Signature Geometric Window Controls
                WindowControls {
                    targetWindow: rootWindow
                    isDark: rootWindow.isDark
                    accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }

        // ── 1A. Multi-Tab Bar (Phase 4: Multi-Tab Navigation) ───────
        Rectangle {
            id: tabBarContainer
            Layout.fillWidth: true
            height: 36
            color: rootWindow.sidebarBg
            border.color: rootWindow.borderSubtle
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

                        color: isTabActive ? rootWindow.modalBg : (tabMouse.containsMouse ? rootWindow.hoverBg : "transparent")
                        border.color: isTabActive ? Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.5) : (tabMouse.containsMouse ? rootWindow.borderSubtle : "transparent")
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
                            color: rootWindow.accentColor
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
                                color: tabDelegate.isTabActive ? rootWindow.accentColor : rootWindow.textMuted
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                text: modelData.title
                                color: tabDelegate.isTabActive ? rootWindow.textPrimary : rootWindow.textSecondary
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
                                color: closeTabMouse.containsMouse ? rootWindow.pressBg : "transparent"
                                visible: tabDelegate.isTabActive || tabMouse.containsMouse
                                Layout.alignment: Qt.AlignVCenter
                                z: 2

                                TinexusVectorIcon {
                                    anchors.centerIn: parent
                                    name: "close"
                                    size: 8
                                    color: closeTabMouse.containsMouse ? rootWindow.errorColor : rootWindow.textMuted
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
                    color: newTabMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                    border.color: rootWindow.borderSubtle
                    border.width: 1
                    Layout.alignment: Qt.AlignVCenter

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 11
                        color: newTabMouse.containsMouse ? rootWindow.textPrimary : rootWindow.textSecondary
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
            color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.12)
            border.color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.30)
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
                    color: rootWindow.accentColor
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    text: typeof bridge !== "undefined"
                          ? ("Searching in \"" + bridge.currentDirName + "\" — " + (bridge.searchResultCount === 0 ? "No items found" : (bridge.searchResultCount + " item" + (bridge.searchResultCount === 1 ? "" : "s") + " found")))
                          : ""
                    color: rootWindow.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                Rectangle {
                    width: 82
                    height: 22
                    radius: 4
                    color: clearBannerMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                    border.color: rootWindow.borderSubtle
                    border.width: 1
                    Layout.alignment: Qt.AlignVCenter

                    Text {
                        anchors.centerIn: parent
                        text: "Clear Search"
                        color: rootWindow.textPrimary
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: clearBannerMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            searchInput.text = "";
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
            color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.14)
            border.color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.35)
            border.width: 1
            z: 20

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 8

                Text {
                    text: typeof bridge !== "undefined" ? bridge.addressError : ""
                    color: rootWindow.errorColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }

                Text {
                    text: "Dismiss"
                    color: rootWindow.textSecondary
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
            color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.12)
            border.color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.30)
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
                    color: rootWindow.textPrimary
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                Rectangle {
                    width: 88
                    height: 24
                    radius: 5
                    visible: typeof bridge !== "undefined" && bridge.itemCount > 0
                    color: emptyTrashMouse.containsMouse ? rootWindow.errorColor : Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.18)
                    border.color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.45)
                    border.width: 1
                    Layout.alignment: Qt.AlignVCenter

                    Text {
                        anchors.centerIn: parent
                        text: "Empty Trash"
                        color: emptyTrashMouse.containsMouse ? "#FFFFFF" : rootWindow.errorColor
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: emptyTrashMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            rootWindow.requestEmptyTrash();
                        }
                    }
                }
            }
        }

        // ── 2. Main Body: Sidebar + Dynamic Viewports ───────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Seamless Continuous Left Sidebar (Finder / Files style — no box-inside-box border)
            Rectangle {
                Layout.preferredWidth: 204
                Layout.fillHeight: true
                color: rootWindow.sidebarBg

                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: rootWindow.borderSubtle
                }

                Item {
                    anchors.fill: parent
                    clip: true

                    ScrollView {
                        id: sidebarScroll
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.topMargin: 10
                        anchors.bottomMargin: 8
                        clip: true
                        contentWidth: availableWidth

                        Column {
                            id: sidebarCol
                            width: sidebarScroll.availableWidth
                            spacing: 2

                            Repeater {
                                model: typeof bridge !== "undefined" ? bridge.sidebarLocations : []

                                delegate: Item {
                                    width: sidebarCol.width
                                    height: modelData.isHeader ? 24 : 32

                                // Section Header
                                Text {
                                    visible: modelData.isHeader
                                    anchors.left: parent.left
                                    anchors.leftMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.label
                                    color: "#86868B"
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                }

                                // Interactive Sidebar Item
                                Rectangle {
                                    id: sidebarItemRect
                                    visible: !modelData.isHeader
                                    anchors.fill: parent
                                    radius: 8
                                    readonly property bool isCurrent: typeof bridge !== "undefined" && bridge.currentPath === modelData.path
                                    color: sidebarItemRect.isCurrent ? rootWindow.accentColor : (sbMouse.pressed ? rootWindow.pressBg : (sbMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                    MouseArea {
                                        id: sbMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (typeof bridge !== "undefined" && modelData.path) {
                                                bridge.cd(modelData.path)
                                            }
                                        }
                                    }

                                    Row {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 6
                                        spacing: 8
                                        anchors.verticalCenter: parent.verticalCenter

                                        FileVectorIcon {
                                            iconKind: modelData.iconKind
                                            iconName: modelData.iconName ? modelData.iconName : ""
                                            isDir: true
                                            iconSize: 16
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Text {
                                            text: modelData.label
                                            color: sidebarItemRect.isCurrent ? rootWindow.accentBtnText : rootWindow.textPrimary
                                            font.family: "Inter"
                                            font.pixelSize: 13
                                            font.weight: sidebarItemRect.isCurrent ? Font.Medium : Font.Normal
                                            elide: Text.ElideRight
                                            width: modelData.canEject ? (parent.width - 52) : (parent.width - 28)
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        // 1-click safe Eject button for removable external drives
                                        Rectangle {
                                            visible: modelData.canEject === true
                                            width: 22
                                            height: 22
                                            radius: 6
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: ejectMouse.pressed
                                                   ? rootWindow.pressBg
                                                   : (ejectMouse.containsMouse ? rootWindow.hoverBg : "transparent")
                                            ToolTip.visible: ejectMouse.containsMouse
                                            ToolTip.text: modelData.sizeStr && modelData.sizeStr.length > 0
                                                          ? ("Eject " + modelData.label + " (" + modelData.sizeStr + ")")
                                                          : ("Eject " + modelData.label)
                                            ToolTip.delay: 350

                                            Text {
                                                anchors.centerIn: parent
                                                text: "\u23CF"
                                                color: ejectMouse.containsMouse ? rootWindow.textPrimary : rootWindow.textSecondary
                                                font.pixelSize: 11
                                            }

                                            MouseArea {
                                                id: ejectMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: function(mouse) {
                                                    mouse.accepted = true
                                                    if (typeof bridge !== "undefined") {
                                                        bridge.ejectDevice(modelData.path, modelData.deviceNode ? modelData.deviceNode : "")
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
            }

            // Central File Viewport Area
            Item {
                id: viewportArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                property var baseDragSelection: []

                function beginRubberBand(srcItem, localX, localY, modifiers) {
                    var pt = srcItem.mapToItem(viewportArea, localX, localY);
                    rubberBand.startX = pt.x;
                    rubberBand.startY = pt.y;
                    rubberBand.x = pt.x;
                    rubberBand.y = pt.y;
                    rubberBand.width = 0;
                    rubberBand.height = 0;
                    rubberBand.visible = true;
                    if (typeof bridge !== "undefined" && (modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                        viewportArea.baseDragSelection = bridge.selectedPaths.slice();
                    } else {
                        viewportArea.baseDragSelection = [];
                    }
                }

                function computeRubberBandSelection() {
                    if (typeof bridge === "undefined") return;
                    var list = bridge.fileList;
                    var hits = [];
                    if (bridge.currentViewMode === 0) {
                        var origin = grid.mapToItem(viewportArea, 0, 0);
                        var cols = Math.max(1, Math.floor(grid.width / 110));
                        for (var i = 0; i < list.length; ++i) {
                            var c = i % cols;
                            var r = Math.floor(i / cols);
                            var itemX = origin.x + c * 110;
                            var itemY = origin.y + r * 115 - grid.contentY;
                            if (!(rubberBand.x > itemX + 100 ||
                                  rubberBand.x + rubberBand.width < itemX ||
                                  rubberBand.y > itemY + 105 ||
                                  rubberBand.y + rubberBand.height < itemY)) {
                                hits.push(list[i].path);
                            }
                        }
                    } else if (bridge.currentViewMode === 1) {
                        var lOrigin = listView.mapToItem(viewportArea, 0, 0);
                        for (var j = 0; j < list.length; ++j) {
                            var lineY = lOrigin.y + j * 32 - listView.contentY;
                            if (lineY + 32 >= rubberBand.y && lineY <= rubberBand.y + rubberBand.height &&
                                rubberBand.x + rubberBand.width >= lOrigin.x && rubberBand.x <= lOrigin.x + listView.width) {
                                hits.push(list[j].path);
                            }
                        }
                    } else if (bridge.currentViewMode === 3) {
                        var gOrigin = galleryStripList.mapToItem(viewportArea, 0, 0);
                        for (var k = 0; k < list.length; ++k) {
                            var gx = gOrigin.x + k * 80 - galleryStripList.contentX;
                            var gy = gOrigin.y;
                            if (!(rubberBand.x > gx + 70 ||
                                  rubberBand.x + rubberBand.width < gx ||
                                  rubberBand.y > gy + 70 ||
                                  rubberBand.y + rubberBand.height < gy)) {
                                hits.push(list[k].path);
                            }
                        }
                    }
                    var merged = viewportArea.baseDragSelection.slice();
                    for (var m = 0; m < hits.length; ++m) {
                        if (merged.indexOf(hits[m]) === -1) merged.push(hits[m]);
                    }
                    bridge.setSelectedPaths(merged);
                }

                function updateRubberBand(srcItem, localX, localY) {
                    if (!rubberBand.visible) return;
                    var pt = srcItem.mapToItem(viewportArea, localX, localY);
                    rubberBand.x = Math.min(rubberBand.startX, pt.x);
                    rubberBand.y = Math.min(rubberBand.startY, pt.y);
                    rubberBand.width = Math.abs(pt.x - rubberBand.startX);
                    rubberBand.height = Math.abs(pt.y - rubberBand.startY);
                    if (rubberBand.width > 4 || rubberBand.height > 4) {
                        computeRubberBandSelection();
                    }
                }

                function endRubberBand(srcItem, localX, localY, button, modifiers) {
                    if (rubberBand.visible) {
                        var wasDragged = rubberBand.width > 5 || rubberBand.height > 5;
                        if (wasDragged) {
                            computeRubberBandSelection();
                        }
                        rubberBand.visible = false;
                        if (wasDragged) return;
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
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined" && !(modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                            bridge.clearSelection();
                        }
                    }
                }

                // Live Search Summary Header
                Rectangle {
                    id: searchStatusBar
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: (typeof bridge !== "undefined" && bridge.isSearching) ? 30 : 0
                    visible: height > 0
                    clip: true
                    color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.12)
                    border.color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.25)
                    border.width: 1
                    z: 30

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 8

                        Text {
                            text: {
                                if (typeof bridge === "undefined") return "";
                                if (!bridge.isSearchFinished) return "Searching for \"" + bridge.searchQuery + "\" (" + bridge.searchResultCount + " found)...";
                                return "Search results for \"" + bridge.searchQuery + "\" — " + bridge.searchResultCount + (bridge.searchResultCount === 1 ? " item" : " items");
                            }
                            color: rootWindow.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Rectangle {
                            width: 50; height: 20; radius: 5
                            color: clrSearchBtnMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                            border.color: rootWindow.borderSubtle
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Clear"
                                color: rootWindow.textPrimary
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: clrSearchBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchDebounceTimer.stop();
                                    searchInput.text = "";
                                    if (typeof bridge !== "undefined") bridge.clearSearch();
                                }
                            }
                        }
                    }
                }

                // Background click & marquee rubberband selection catcher
                Rectangle {
                    id: rubberBand
                    visible: false
                    color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.20)
                    border.color: rootWindow.accentColor
                    border.width: 1.5
                    radius: 3
                    z: 999
                    property real startX: 0
                    property real startY: 0
                }

                MouseArea {
                    id: bgMouse
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton | Qt.LeftButton
                    preventStealing: true

                    onPressed: function(mouse) {
                        if (mouse.button === Qt.LeftButton) {
                            viewportArea.beginRubberBand(bgMouse, mouse.x, mouse.y, mouse.modifiers);
                        }
                    }

                    onPositionChanged: function(mouse) {
                        viewportArea.updateRubberBand(bgMouse, mouse.x, mouse.y);
                    }

                    onReleased: function(mouse) {
                        viewportArea.endRubberBand(bgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                    }
                }

                // ── VIEW 0: ICONS / GRID VIEW ───────────────────────
                ScrollView {
                    anchors.top: searchStatusBar.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 14
                    clip: true
                    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 0) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    GridView {
                        id: grid
                        width: parent.width
                        cellWidth: 112
                        cellHeight: 108
                        keyNavigationEnabled: false
                        interactive: !rubberBand.visible
                        model: typeof bridge !== "undefined" ? bridge.fileList : []

                        MouseArea {
                            id: gridBgMouse
                            x: 0
                            y: 0
                            width: Math.max(grid.width, grid.contentWidth)
                            height: Math.max(grid.height, grid.contentHeight)
                            z: -1
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            preventStealing: true
                            onPressed: function(mouse) {
                                if (mouse.button === Qt.LeftButton) {
                                    viewportArea.beginRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.modifiers);
                                }
                            }
                            onPositionChanged: function(mouse) {
                                viewportArea.updateRubberBand(gridBgMouse, mouse.x, mouse.y);
                            }
                            onReleased: function(mouse) {
                                viewportArea.endRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                            }
                        }

                        delegate: Rectangle {
                            width: 102
                            height: 98
                            radius: 10
                            readonly property bool isSelected: typeof bridge !== "undefined" && bridge.isSelected(modelData.path)
                            color: isSelected ? rootWindow.selectedBg : (itemMouse.pressed ? rootWindow.pressBg : (itemMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                            Column {
                                anchors.centerIn: parent
                                spacing: 7
                                width: 92

                                // Icon / Photo Thumbnail + tag dot overlay
                                Item {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 52
                                    height: 52

                                    FileVectorIcon {
                                        anchors.centerIn: parent
                                        iconKind: modelData.iconKind
                                        iconName: modelData.iconName ? modelData.iconName : ""
                                        filePath: modelData.path ? modelData.path : ""
                                        isDir: modelData.isDir
                                        iconSize: 52
                                    }

                                    // Tag color dot — bottom-right corner
                                    Rectangle {
                                        visible: {
                                            void(bridge.tagRevision)
                                            return modelData.tag !== undefined && modelData.tag !== ""
                                        }
                                        width: 10; height: 10; radius: 5
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        color: {
                                            void(bridge.tagRevision)
                                            var tagColors = {
                                                "Red":    "#FF453A", "Orange": "#FF9F0A",
                                                "Yellow": "#FFD60A", "Green":  "#30D158",
                                                "Blue":   "#0A84FF", "Purple": "#BF5AF2",
                                                "Gray":   "#8E8E93"
                                            }
                                            return tagColors[modelData.tag] || "transparent"
                                        }
                                        border.color: rootWindow.windowBg
                                        border.width: 1.5
                                    }
                                }

                                Text {
                                    width: 92
                                    horizontalAlignment: Text.AlignHCenter
                                    textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                                    text: (typeof bridge !== "undefined" && bridge.isSearching)
                                          ? rootWindow.highlightMatch(modelData.name, bridge.searchQuery)
                                          : modelData.name
                                    color: rootWindow.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: modelData.isDir ? Font.Medium : Font.Normal
                                    elide: Text.ElideMiddle
                                    maximumLineCount: 2
                                    wrapMode: Text.Wrap
                                }
                            }

                            MouseArea {
                                id: itemMouse
                                anchors.fill: parent
                                z: 5
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor

                                onClicked: function(mouse) {
                                    if (typeof bridge !== "undefined") {
                                        if (mouse.modifiers & Qt.ControlModifier) {
                                            bridge.toggleSelectItem(modelData.path);
                                        } else if (mouse.modifiers & Qt.ShiftModifier) {
                                            bridge.selectRange(modelData.path);
                                        } else {
                                            if (mouse.button === Qt.RightButton && bridge.isSelected(modelData.path)) {
                                                // keep multi-selection intact for right-click context menu
                                            } else {
                                                bridge.selectItem(modelData.path);
                                            }
                                        }
                                    }
                                    if (mouse.button === Qt.RightButton) {
                                        var pt = itemMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                        rootWindow.contextMenuTarget = modelData.path;
                                        rootWindow.contextMenuIsDir = modelData.isDir;
                                        rootWindow.contextMenuIsBg = false;
                                        rootWindow.contextMenuX = pt.x;
                                        rootWindow.contextMenuY = pt.y;
                                        rootWindow.contextMenuVisible = true;
                                    } else {
                                        rootWindow.contextMenuVisible = false;
                                    }
                                }

                                onDoubleClicked: function(mouse) {
                                    if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                        bridge.openItem(modelData.path, modelData.isDir);
                                    }
                                }
                            }
                        }
                    }
                }

                // ── VIEW 1: LIST / TABLE VIEW ───────────────────────
                Item {
                    anchors.top: searchStatusBar.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 1) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    // Table Column Headers — Phase 1: clickable sort
                    Rectangle {
                        id: listHeader
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 28
                        color: rootWindow.toolbarBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        // Helper: tag name list must match TagManager::S_TAGS order
                        readonly property var tagNames: ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10

                            // ── Name column header
                            Item {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 160
                                height: parent.height
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    Text {
                                        text: "Name"
                                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "name") ? rootWindow.textPrimary : rootWindow.textMuted
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    TinexusVectorIcon {
                                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "name"
                                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                                        size: 8
                                        color: rootWindow.accentColor
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    onClicked: {
                                        if (typeof bridge !== "undefined")
                                            bridge.sortBy("name", bridge.sortColumn !== "name" ? true : !bridge.sortAscending)
                                    }
                                }
                            }

                            // ── Date Modified column header
                            Item {
                                Layout.preferredWidth: 150
                                height: parent.height
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    Text {
                                        text: "Date Modified"
                                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "modified") ? rootWindow.textPrimary : rootWindow.textMuted
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    TinexusVectorIcon {
                                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "modified"
                                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                                        size: 8
                                        color: rootWindow.accentColor
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    onClicked: {
                                        if (typeof bridge !== "undefined")
                                            bridge.sortBy("modified", bridge.sortColumn !== "modified" ? true : !bridge.sortAscending)
                                    }
                                }
                            }

                            // ── Size column header
                            Item {
                                Layout.preferredWidth: 80
                                height: parent.height
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    Text {
                                        text: "Size"
                                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "size") ? rootWindow.textPrimary : rootWindow.textMuted
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    TinexusVectorIcon {
                                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "size"
                                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                                        size: 8
                                        color: rootWindow.accentColor
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    onClicked: {
                                        if (typeof bridge !== "undefined")
                                            bridge.sortBy("size", bridge.sortColumn !== "size" ? true : !bridge.sortAscending)
                                    }
                                }
                            }

                            // ── Kind column header
                            Item {
                                Layout.preferredWidth: 74
                                height: parent.height
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    Text {
                                        text: "Kind"
                                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "kind") ? rootWindow.textPrimary : rootWindow.textMuted
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    TinexusVectorIcon {
                                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "kind"
                                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                                        size: 8
                                        color: rootWindow.accentColor
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    onClicked: {
                                        if (typeof bridge !== "undefined")
                                            bridge.sortBy("kind", bridge.sortColumn !== "kind" ? true : !bridge.sortAscending)
                                    }
                                }
                            }
                        }
                    }

                    ScrollView {
                        anchors.top: listHeader.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        clip: true

                        ListView {
                            id: listView
                            width: parent.width
                            keyNavigationEnabled: false
                            interactive: !rubberBand.visible
                            model: typeof bridge !== "undefined" ? bridge.fileList : []

                            MouseArea {
                                id: listBgMouse
                                x: 0
                                y: 0
                                width: Math.max(listView.width, listView.contentWidth)
                                height: Math.max(listView.height, listView.contentHeight)
                                z: -1
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                preventStealing: true
                                onPressed: function(mouse) {
                                    if (mouse.button === Qt.LeftButton) {
                                        viewportArea.beginRubberBand(listBgMouse, mouse.x, mouse.y, mouse.modifiers);
                                    }
                                }
                                onPositionChanged: function(mouse) {
                                    viewportArea.updateRubberBand(listBgMouse, mouse.x, mouse.y);
                                }
                                onReleased: function(mouse) {
                                    viewportArea.endRubberBand(listBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                                }
                            }

                            delegate: Rectangle {
                                width: listView.width
                                height: 32
                                readonly property bool isSelected: typeof bridge !== "undefined" && bridge.isSelected(modelData.path)
                                color: isSelected ? rootWindow.selectedBg : (rowMouse.pressed ? rootWindow.pressBg : (rowMouse.containsMouse ? rootWindow.hoverBg : (index % 2 === 0 ? "transparent" : (rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.02) : Qt.rgba(0, 0, 0, 0.02)))))
                                Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 14
                                    spacing: 10

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 160
                                        spacing: 8
                                        Layout.alignment: Qt.AlignVCenter

                                        FileVectorIcon {
                                            iconKind: modelData.iconKind
                                            iconName: modelData.iconName ? modelData.iconName : ""
                                            isDir: modelData.isDir
                                            iconSize: 20
                                            Layout.alignment: Qt.AlignVCenter
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                                            text: (typeof bridge !== "undefined" && bridge.isSearching)
                                                  ? rootWindow.highlightMatch(modelData.relativePath ? modelData.relativePath : modelData.name, bridge.searchQuery)
                                                  : modelData.name
                                            color: rootWindow.textPrimary
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                            Layout.alignment: Qt.AlignVCenter
                                        }
                                    }

                                    Text {
                                        text: modelData.modified
                                        color: rootWindow.textSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        Layout.preferredWidth: 150
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    Text {
                                        text: modelData.sizeStr
                                        color: rootWindow.textSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        Layout.preferredWidth: 80
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    Text {
                                        text: modelData.isDir ? "Folder" : modelData.iconKind.toUpperCase()
                                        color: rootWindow.textMuted
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        Layout.preferredWidth: 74
                                        Layout.alignment: Qt.AlignVCenter
                                    }
                                }

                                MouseArea {
                                    id: rowMouse
                                    anchors.fill: parent
                                    z: 5
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    cursorShape: Qt.PointingHandCursor

                                    onClicked: function(mouse) {
                                        if (typeof bridge !== "undefined") {
                                            if (mouse.modifiers & Qt.ControlModifier) {
                                                bridge.toggleSelectItem(modelData.path);
                                            } else if (mouse.modifiers & Qt.ShiftModifier) {
                                                bridge.selectRange(modelData.path);
                                            } else {
                                                if (mouse.button === Qt.RightButton && bridge.isSelected(modelData.path)) {
                                                    // keep multi-selection intact for right-click context menu
                                                } else {
                                                    bridge.selectItem(modelData.path);
                                                }
                                            }
                                        }
                                        if (mouse.button === Qt.RightButton) {
                                            var pt = rowMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                            rootWindow.contextMenuTarget = modelData.path;
                                            rootWindow.contextMenuIsDir = modelData.isDir;
                                            rootWindow.contextMenuIsBg = false;
                                            rootWindow.contextMenuX = pt.x;
                                            rootWindow.contextMenuY = pt.y;
                                            rootWindow.contextMenuVisible = true;
                                        } else {
                                            rootWindow.contextMenuVisible = false;
                                        }
                                    }

                                    onDoubleClicked: function(mouse) {
                                        if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                            bridge.openItem(modelData.path, modelData.isDir);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── VIEW 2: MULTI-COLUMN BROWSER ────────────────────
                RowLayout {
                    anchors.top: searchStatusBar.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 0
                    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 2) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    // Horizontal Column Browser
                    ScrollView {
                        id: colScrollView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentHeight: availableHeight

                        ScrollBar.horizontal: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }

                        Connections {
                            target: typeof bridge !== "undefined" ? bridge : null
                            function onColumnsDataChanged() {
                                Qt.callLater(function() {
                                    if (colRow.width > colScrollView.width) {
                                        var targetX = colRow.width - colScrollView.width;
                                        colScrollAnim.to = targetX;
                                        colScrollAnim.restart();
                                    }
                                });
                            }
                        }

                        NumberAnimation {
                            id: colScrollAnim
                            target: colScrollView.contentItem
                            property: "contentX"
                            duration: 220
                            easing.type: Easing.OutCubic
                        }

                        Row {
                            id: colRow
                            height: parent.height
                            spacing: 0

                            Repeater {
                                model: typeof bridge !== "undefined" ? bridge.columnsData : []

                                delegate: Rectangle {
                                    id: colRect
                                    readonly property var colData: modelData
                                    readonly property int colIdx: colData.columnIndex
                                    width: 220
                                    height: parent.height
                                    color: rootWindow.windowBg
                                    border.color: rootWindow.borderSubtle
                                    border.width: 1

                                    ListView {
                                        id: colList
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        clip: true
                                        model: colData.items || []
                                        boundsBehavior: Flickable.StopAtBounds

                                        MouseArea {
                                            id: colEmptyMouse
                                            anchors.fill: parent
                                            z: -1
                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                            onClicked: function(mouse) {
                                                if (mouse.button === Qt.RightButton) {
                                                    rootWindow.contextMenuTarget = colData.path ? colData.path : (typeof bridge !== "undefined" ? bridge.currentPath : "");
                                                    rootWindow.contextMenuIsDir = true;
                                                    rootWindow.contextMenuIsBg = true;
                                                    var pt = colEmptyMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                                    rootWindow.contextMenuX = pt.x;
                                                    rootWindow.contextMenuY = pt.y;
                                                    rootWindow.contextMenuVisible = true;
                                                } else {
                                                    rootWindow.contextMenuVisible = false;
                                                    if (typeof bridge !== "undefined") bridge.clearSelection();
                                                }
                                            }
                                        }

                                        ScrollBar.vertical: ScrollBar {
                                            policy: colList.contentHeight > colList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                                        }

                                        delegate: Rectangle {
                                            id: colItemRect
                                            width: colList.width
                                            height: 30
                                            radius: 5
                                            readonly property bool isColCursor: (typeof bridge !== "undefined" && bridge.getColumnSelectedIndex(colIdx) === index)
                                            readonly property bool isItemSelected: (typeof bridge !== "undefined" && bridge.isSelected(modelData.path))
                                            readonly property bool isSelected: isColCursor || isItemSelected
                                            color: isSelected ? rootWindow.accentColor : (cMouse.pressed ? rootWindow.pressBg : (cMouse.containsMouse ? rootWindow.hoverBg : "transparent"))
                                            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                            DropArea {
                                                anchors.fill: parent
                                                enabled: modelData.isDir
                                                onDropped: function(drop) {
                                                    var src = drop.getDataAsString("text/plain");
                                                    if (src && src !== modelData.path && typeof bridge !== "undefined") {
                                                        bridge.moveItem(src, modelData.path);
                                                    }
                                                }
                                            }

                                            Item {
                                                id: dragItem
                                                property string draggedPath: modelData.path
                                                Drag.active: cMouse.drag.active
                                                Drag.source: dragItem
                                                Drag.mimeData: { "text/plain": modelData.path }
                                            }

                                            Row {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 8
                                                spacing: 6
                                                anchors.verticalCenter: parent.verticalCenter

                                                FileVectorIcon {
                                                    iconKind: modelData.iconKind
                                                    iconName: modelData.iconName ? modelData.iconName : ""
                                                    isDir: modelData.isDir
                                                    iconSize: 16
                                                    anchors.verticalCenter: parent.verticalCenter
                                                }

                                                Text {
                                                    textFormat: Text.RichText
                                                    text: rootWindow.highlightMatch(modelData.name, typeof bridge !== "undefined" ? bridge.searchQuery : "")
                                                    color: isSelected ? rootWindow.accentBtnText : rootWindow.textPrimary
                                                    font.pixelSize: 12
                                                    font.bold: isSelected
                                                    elide: Text.ElideRight
                                                    width: parent.width - 44
                                                    anchors.verticalCenter: parent.verticalCenter
                                                }

                                                TinexusVectorIcon {
                                                    visible: modelData.isDir
                                                    name: "chevron-right-small"
                                                    size: 9
                                                    color: isSelected ? rootWindow.accentBtnText : rootWindow.textMuted
                                                    anchors.verticalCenter: parent.verticalCenter
                                                }
                                            }

                                            MouseArea {
                                                id: cMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                cursorShape: Qt.PointingHandCursor
                                                drag.target: (pressedButtons & Qt.LeftButton) ? dragItem : null
                                                drag.axis: Drag.XAndYAxis

                                                onReleased: function() {
                                                    if (dragItem.Drag.active) {
                                                        dragItem.Drag.drop();
                                                    }
                                                }

                                                onClicked: function(mouse) {
                                                    if (mouse.button === Qt.RightButton) {
                                                        var pt = cMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                                        if (typeof bridge !== "undefined" && !bridge.isSelected(modelData.path)) {
                                                            bridge.selectItem(modelData.path);
                                                        }
                                                        rootWindow.contextMenuTarget = modelData.path;
                                                        rootWindow.contextMenuIsDir = modelData.isDir;
                                                        rootWindow.contextMenuIsBg = false;
                                                        rootWindow.contextMenuX = pt.x;
                                                        rootWindow.contextMenuY = pt.y;
                                                        rootWindow.contextMenuVisible = true;
                                                    } else {
                                                        if (typeof bridge !== "undefined") {
                                                            if (mouse.modifiers & Qt.ControlModifier) {
                                                                bridge.toggleSelectItem(modelData.path);
                                                            } else if (mouse.modifiers & Qt.ShiftModifier) {
                                                                bridge.selectRange(modelData.path);
                                                            } else {
                                                                bridge.selectColumnItem(colIdx, index);
                                                            }
                                                        }
                                                        rootWindow.contextMenuVisible = false;
                                                    }
                                                }

                                                onDoubleClicked: function(mouse) {
                                                    if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                                        bridge.openColumnItem(colIdx, index);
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

                // ── VIEW 3: GALLERY VIEW ────────────────────────────
                ColumnLayout {
                    anchors.top: searchStatusBar.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 10
                    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 3) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    // Large Gallery Preview Hero
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.margins: 16
                        radius: 12
                        color: rootWindow.inputBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        readonly property var details: typeof bridge !== "undefined" ? bridge.selectedItemDetails : null

                        Image {
                            id: galleryHeroImg
                            anchors.centerIn: parent
                            width: Math.max(120, parent.width - 48)
                            height: Math.max(120, parent.height - 64)
                            fillMode: Image.PreserveAspectFit
                            source: (parent.details && parent.details.iconKind === "image") ? ("file://" + parent.details.path) : ""
                            visible: parent.details && parent.details.iconKind === "image"
                            asynchronous: true
                            cache: true
                        }

                        Column {
                            anchors.centerIn: parent
                            spacing: 12
                            visible: !galleryHeroImg.visible

                            FileVectorIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                iconKind: parent.parent.details ? parent.parent.details.iconKind : "file"
                                iconName: (parent.parent.details && parent.parent.details.iconName) ? parent.parent.details.iconName : ""
                                isDir: parent.parent.details ? parent.parent.details.isDir : false
                                iconSize: 110
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: parent.parent.details ? parent.parent.details.name : "Select an item"
                                color: rootWindow.textPrimary
                                font.pixelSize: 16
                                font.bold: true
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: parent.parent.details ? (parent.parent.details.kind + " • " + parent.parent.details.sizeStr) : ""
                                color: rootWindow.textSecondary
                                font.pixelSize: 12
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: parent.details && parent.details.path && parent.details.path !== ""
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: rootWindow.openQuickLook(parent.details.path)
                        }
                    }

                    // Bottom Filmstrip Carousel
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 90
                        color: rootWindow.inspectorBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 8
                            clip: true

                            ListView {
                                id: galleryStripList
                                orientation: ListView.Horizontal
                                spacing: 10
                                keyNavigationEnabled: false
                                interactive: !rubberBand.visible
                                model: typeof bridge !== "undefined" ? bridge.fileList : []

                                MouseArea {
                                    id: galleryBgMouse
                                    x: 0
                                    y: 0
                                    width: Math.max(galleryStripList.width, galleryStripList.contentWidth)
                                    height: Math.max(galleryStripList.height, galleryStripList.contentHeight)
                                    z: -1
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    preventStealing: true
                                    onPressed: function(mouse) {
                                        if (mouse.button === Qt.LeftButton) {
                                            viewportArea.beginRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.modifiers);
                                        }
                                    }
                                    onPositionChanged: function(mouse) {
                                        viewportArea.updateRubberBand(galleryBgMouse, mouse.x, mouse.y);
                                    }
                                    onReleased: function(mouse) {
                                        viewportArea.endRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                                    }
                                }

                                delegate: Rectangle {
                                    width: 70
                                    height: 70
                                    radius: 6
                                    readonly property bool isSelected: typeof bridge !== "undefined" && bridge.isSelected(modelData.path)
                                    color: isSelected ? rootWindow.selectedBg : (gMouse.containsMouse ? rootWindow.hoverBg : "transparent")
                                    border.color: isSelected ? rootWindow.accentColor : "transparent"
                                    border.width: 1.5

                                    Column {
                                        anchors.centerIn: parent
                                        spacing: 4

                                        FileVectorIcon {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            iconKind: modelData.iconKind
                                            iconName: modelData.iconName ? modelData.iconName : ""
                                            filePath: modelData.path ? modelData.path : ""
                                            isDir: modelData.isDir
                                            iconSize: 32
                                        }

                                        Text {
                                            text: modelData.name
                                            color: rootWindow.textPrimary
                                            font.pixelSize: 10
                                            elide: Text.ElideMiddle
                                            width: 60
                                            horizontalAlignment: Text.AlignHCenter
                                        }
                                    }

                                    MouseArea {
                                        id: gMouse
                                        anchors.fill: parent
                                        z: 5
                                        hoverEnabled: true
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            if (typeof bridge !== "undefined") {
                                                if (mouse.modifiers & Qt.ControlModifier) {
                                                    bridge.toggleSelectItem(modelData.path);
                                                } else if (mouse.modifiers & Qt.ShiftModifier) {
                                                    bridge.selectRange(modelData.path);
                                                } else {
                                                    if (mouse.button === Qt.RightButton && bridge.isSelected(modelData.path)) {
                                                        // preserve multi-selection on right click
                                                    } else {
                                                        bridge.selectItem(modelData.path);
                                                    }
                                                }
                                            }
                                            if (mouse.button === Qt.RightButton) {
                                                var pt = gMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                                rootWindow.contextMenuTarget = modelData.path;
                                                rootWindow.contextMenuIsDir = modelData.isDir;
                                                rootWindow.contextMenuIsBg = false;
                                                rootWindow.contextMenuX = pt.x;
                                                rootWindow.contextMenuY = pt.y;
                                                rootWindow.contextMenuVisible = true;
                                            } else {
                                                rootWindow.contextMenuVisible = false;
                                            }
                                        }
                                        onDoubleClicked: function(mouse) {
                                            if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                                bridge.openItem(modelData.path, modelData.isDir);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Universal Toggleable Preview Inspector Pane (Ctrl+I, all 4 views) ──
            Rectangle {
                id: universalInspector
                Layout.preferredWidth: (typeof bridge !== "undefined" && bridge.previewVisible) ? 260 : 0
                Layout.fillHeight: true
                visible: Layout.preferredWidth > 0
                clip: true
                color: rootWindow.inspectorBg
                border.color: rootWindow.borderSubtle
                border.width: 1

                readonly property var details: typeof bridge !== "undefined" ? bridge.selectedItemDetails : null
                readonly property int selCount: typeof bridge !== "undefined" ? bridge.selectedCount : 0
                readonly property bool isImage: universalInspector.details && universalInspector.details.iconKind === "image"
                readonly property bool isTextLike: universalInspector.details && !universalInspector.details.isDir && !universalInspector.isImage &&
                                                   (universalInspector.details.iconKind === "code" || universalInspector.details.iconKind === "file")
                readonly property string textSnippet: (universalInspector.isTextLike && universalInspector.details.path && typeof bridge !== "undefined")
                                                      ? bridge.readTextPreview(universalInspector.details.path, 2048)
                                                      : ""
                readonly property bool hasTextSnippet: universalInspector.isTextLike && universalInspector.textSnippet.length > 0 &&
                                                       !universalInspector.textSnippet.startsWith("[Binary file")

                Column {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    RowLayout {
                        width: parent.width
                        Text {
                            text: "PREVIEW INSPECTOR"
                            color: rootWindow.textMuted
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                        }
                        TinexusVectorIcon {
                            name: "close"
                            size: 10
                            color: inspCloseMouse.containsMouse ? rootWindow.textPrimary : rootWindow.textMuted
                            MouseArea {
                                id: inspCloseMouse
                                anchors.fill: parent
                                anchors.margins: -4
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { if (typeof bridge !== "undefined") bridge.setPreviewVisible(false); }
                            }
                        }
                    }

                    // Multi-selection batch inspector view
                    Column {
                        width: parent.width
                        spacing: 10
                        visible: universalInspector.selCount > 1

                        Rectangle {
                            width: parent.width
                            height: 92
                            radius: 8
                            color: rootWindow.inputBg
                            border.color: rootWindow.borderSubtle
                            border.width: 1
                            Column {
                                anchors.centerIn: parent
                                spacing: 4
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: universalInspector.selCount + " items selected"
                                    color: rootWindow.textPrimary
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "Use actions below or right-click"
                                    color: rootWindow.textMuted
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width; height: 30; radius: 6
                            color: rootWindow.accentColor
                            Text { anchors.centerIn: parent; text: "Compress to .zip"; color: rootWindow.accentBtnText; font.bold: true; font.pixelSize: 12 }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: { if (typeof bridge !== "undefined") bridge.compressToZip(bridge.selectedPaths); }
                            }
                        }
                        Rectangle {
                            width: parent.width; height: 28; radius: 6
                            color: rootWindow.hoverBg
                            border.color: rootWindow.borderSubtle; border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: (typeof bridge !== "undefined" && bridge.isInTrash) ? "Delete All Permanently" : "Move All to Trash"
                                color: rootWindow.errorColor; font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") {
                                        if (bridge.isInTrash) rootWindow.requestPermanentDeleteSelected();
                                        else bridge.deleteSelected();
                                    }
                                }
                            }
                        }
                    }

                    // Single-item preview & metadata
                    Column {
                        width: parent.width
                        spacing: 12
                        visible: universalInspector.selCount <= 1

                        Rectangle {
                            width: parent.width
                            height: 130
                            radius: 8
                            color: rootWindow.inputBg
                            border.color: rootWindow.borderSubtle
                            border.width: 1
                            clip: true

                            Image {
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 16, 180)
                                height: Math.min(parent.height - 16, 110)
                                fillMode: Image.PreserveAspectFit
                                source: universalInspector.isImage ? ("file://" + universalInspector.details.path) : ""
                                visible: universalInspector.isImage
                                asynchronous: true
                                cache: true
                            }

                            Text {
                                anchors.fill: parent
                                anchors.margins: 8
                                visible: !universalInspector.isImage && universalInspector.hasTextSnippet
                                text: universalInspector.textSnippet
                                color: rootWindow.textSecondary
                                font.family: "Monospace"
                                font.pixelSize: 10
                                wrapMode: Text.WrapAnywhere
                                elide: Text.ElideRight
                                clip: true
                            }

                            FileVectorIcon {
                                anchors.centerIn: parent
                                iconKind: universalInspector.details ? universalInspector.details.iconKind : "file"
                                iconName: (universalInspector.details && universalInspector.details.iconName) ? universalInspector.details.iconName : ""
                                isDir: universalInspector.details ? universalInspector.details.isDir : false
                                iconSize: 64
                                visible: !universalInspector.isImage && !universalInspector.hasTextSnippet
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: universalInspector.details && universalInspector.details.path && universalInspector.details.path !== ""
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: rootWindow.openQuickLook(universalInspector.details.path)
                            }
                        }

                        Text {
                            text: (universalInspector.details && universalInspector.details.name) ? universalInspector.details.name : "No Selection"
                            color: rootWindow.textPrimary
                            font.pixelSize: 14
                            font.bold: true
                            elide: Text.ElideMiddle
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: rootWindow.borderSubtle
                        }

                        Grid {
                            columns: 2
                            width: parent.width
                            rowSpacing: 6
                            columnSpacing: 8

                            Text { text: "Kind:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: universalInspector.details ? (universalInspector.details.kind || "--") : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: 150 }

                            Text { text: "Size:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: universalInspector.details ? (universalInspector.details.sizeStr || "--") : "--"; color: rootWindow.textPrimary; font.pixelSize: 11 }

                            Text { text: "Created:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: (universalInspector.details && universalInspector.details.created) ? universalInspector.details.created : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: 150 }

                            Text { text: "Modified:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: universalInspector.details ? (universalInspector.details.modified || "--") : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: 150 }

                            Text { text: "Permissions:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: (universalInspector.details && universalInspector.details.permissions) ? universalInspector.details.permissions : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; font.family: "Monospace" }

                            Text { text: "Owner:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: (universalInspector.details && universalInspector.details.owner) ? (universalInspector.details.owner + (universalInspector.details.group ? " (" + universalInspector.details.group + ")" : "")) : "--"; color: rootWindow.textPrimary; font.pixelSize: 11 }

                            Text { text: "Where:"; color: rootWindow.textMuted; font.pixelSize: 11; font.weight: Font.Medium }
                            Text { text: (universalInspector.details && universalInspector.details.fullPath) ? universalInspector.details.fullPath : "--"; color: rootWindow.textMuted; font.pixelSize: 10; elide: Text.ElideMiddle; width: 150 }
                        }

                        Rectangle {
                            width: parent.width; height: 30; radius: 6
                            color: rootWindow.accentColor
                            visible: universalInspector.details && universalInspector.details.path && universalInspector.details.path !== ""
                            Text { anchors.centerIn: parent; text: "Open"; color: rootWindow.accentBtnText; font.bold: true; font.pixelSize: 12 }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (universalInspector.details && typeof bridge !== "undefined") {
                                        bridge.openItem(universalInspector.details.path, universalInspector.details.isDir);
                                    }
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width; height: 28; radius: 6
                            color: rootWindow.hoverBg
                            border.color: rootWindow.borderSubtle; border.width: 1
                            visible: universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "" && !universalInspector.details.isDir
                            Text { anchors.centerIn: parent; text: "Open With..."; color: rootWindow.textPrimary; font.pixelSize: 11 }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: rootWindow.openOpenWithDialog(universalInspector.details.path)
                            }
                        }

                        Rectangle {
                            width: parent.width; height: 28; radius: 6
                            color: rootWindow.hoverBg
                            border.color: rootWindow.borderSubtle; border.width: 1
                            visible: universalInspector.details && universalInspector.details.path && universalInspector.details.path !== ""
                            Text {
                                anchors.centerIn: parent
                                text: (typeof bridge !== "undefined" && bridge.isInTrash) ? "Delete Permanently" : "Move to Trash"
                                color: rootWindow.errorColor; font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (universalInspector.details && typeof bridge !== "undefined") {
                                        if (bridge.isInTrash) rootWindow.requestPermanentDeleteSingle(universalInspector.details.path);
                                        else bridge.deleteItem(universalInspector.details.path);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Bottom Status Bar (item count, selection count, available space) ──
        Rectangle {
            Layout.fillWidth: true
            height: 26
            color: rootWindow.sidebarBg

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: rootWindow.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 12

                Text {
                    text: {
                        if (typeof bridge === "undefined") return "";
                        var total = bridge.itemCount;
                        var sel = bridge.selectedCount;
                        var base = total + (total === 1 ? " item" : " items");
                        return sel > 0 ? (base + "  •  " + sel + " selected") : base;
                    }
                    color: rootWindow.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: typeof bridge !== "undefined" ? bridge.freeSpaceStr : ""
                    color: rootWindow.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    visible: text.length > 0
                }
            }
        }
    }

    // ── 3. Right-Click Context Menu Modal ───────────────────────────
    MouseArea {
        id: contextMenuBackdrop
        anchors.fill: parent
        visible: rootWindow.contextMenuVisible
        enabled: rootWindow.contextMenuVisible
        acceptedButtons: Qt.AllButtons
        z: 219
        onPressed: rootWindow.contextMenuVisible = false
    }

    Rectangle {
        id: contextMenu
        opacity: rootWindow.contextMenuVisible ? 1.0 : 0.0
        scale: rootWindow.contextMenuVisible ? 1.0 : 0.96
        transformOrigin: Item.TopLeft
        visible: opacity > 0.01 || rootWindow.contextMenuVisible
        x: Math.max(8, Math.min(rootWindow.width - width - 8, rootWindow.contextMenuX))
        y: Math.max(8, Math.min(rootWindow.height - height - 8, rootWindow.contextMenuY))
        width: 210
        height: ctxCol.implicitHeight + 10
        radius: 8
        color: rootWindow.menuBg
        border.color: rootWindow.borderSubtle
        border.width: 1
        z: 220
        Behavior on opacity { NumberAnimation { duration: rootWindow.contextMenuVisible ? 130 : 95; easing.type: rootWindow.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }
        Behavior on scale { NumberAnimation { duration: rootWindow.contextMenuVisible ? 140 : 95; easing.type: rootWindow.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property bool inTrash: typeof bridge !== "undefined" && bridge.isInTrash

        // Absorb clicks on menu padding/spacing/dividers so they never bleed through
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
            anchors.margins: 4
            spacing: 2

            // Background Actions
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: bgNewFMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "New Folder"; color: bgNewFMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgNewFMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; rootWindow.newFolderDialogVisible = true; }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: bgNewDocMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "New Document"; color: bgNewDocMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgNewDocMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.createNewFile("Untitled.txt");
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: bgPasteMouse.containsMouse ? rootWindow.accentColor : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.hasClipboard) ? 1.0 : 0.4
                Text { text: "Paste"; color: bgPasteMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgPasteMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.hasClipboard
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.pasteItem(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: rootWindow.contextMenuIsBg && contextMenu.inTrash && (typeof bridge !== "undefined" && bridge.itemCount > 0)
                color: bgEmptyTrashMouse.containsMouse ? rootWindow.errorColor : "transparent"
                Text { text: "Empty Trash"; color: bgEmptyTrashMouse.containsMouse ? "#FFFFFF" : rootWindow.errorColor; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgEmptyTrashMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; rootWindow.requestEmptyTrash(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: rootWindow.contextMenuIsBg
                color: bgRefMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Refresh"; color: bgRefMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgRefMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.refresh(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: (rootWindow.contextMenuIsBg || rootWindow.contextMenuIsDir) && !contextMenu.inTrash
                color: termMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Open in Terminal"; color: termMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: termMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openInTerminal(rootWindow.contextMenuTarget); }
                }
            }

            // Item Specific Actions
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && contextMenu.inTrash
                color: itmRestoreMouse.containsMouse ? rootWindow.successColor : "transparent"
                Text { text: "Restore from Trash"; color: itmRestoreMouse.containsMouse ? "#FFFFFF" : rootWindow.successColor; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmRestoreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.restoreItem(rootWindow.contextMenuTarget); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: itmOpenMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Open"; color: itmOpenMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmOpenMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openItem(rootWindow.contextMenuTarget, rootWindow.contextMenuIsDir); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash && !rootWindow.contextMenuIsDir && (typeof bridge === "undefined" || bridge.selectedCount <= 1)
                color: itmOpenWithMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Open With..."; color: itmOpenWithMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmOpenWithMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        var t = rootWindow.contextMenuTarget;
                        rootWindow.contextMenuVisible = false;
                        rootWindow.openOpenWithDialog(t);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash && !rootWindow.contextMenuIsDir && typeof bridge !== "undefined" && bridge.selectedCount <= 1 && bridge.isArchiveFile(rootWindow.contextMenuTarget)
                color: itmExtractMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Extract Here"; color: itmExtractMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmExtractMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { rootWindow.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.extractArchive(rootWindow.contextMenuTarget); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: itmCompressMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text {
                    text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Compress (" + bridge.selectedCount + " items) to .zip") : "Compress to .zip"
                    color: itmCompressMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10
                }
                MouseArea {
                    id: itmCompressMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.compressToZip(bridge.selectedPaths);
                            } else {
                                bridge.compressItem(rootWindow.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg
                color: itmQuickLookMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Quick Look (Space)"; color: itmQuickLookMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmQuickLookMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.selectItem(rootWindow.contextMenuTarget);
                        rootWindow.openQuickLook(rootWindow.contextMenuTarget);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg
                color: itmGetInfoMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Get Info"; color: itmGetInfoMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmGetInfoMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.selectItem(rootWindow.contextMenuTarget);
                        rootWindow.openGetInfo(rootWindow.contextMenuTarget);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: itmCopyMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Copy (" + bridge.selectedCount + " items)") : "Copy"; color: itmCopyMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmCopyMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.copySelected();
                            } else {
                                bridge.copyItem(rootWindow.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash
                color: itmCutMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Cut (" + bridge.selectedCount + " items)") : "Cut"; color: itmCutMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmCutMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.cutSelected();
                            } else {
                                bridge.cutItem(rootWindow.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg && !contextMenu.inTrash && (typeof bridge === "undefined" || bridge.selectedCount <= 1)
                color: itmRenMouse.containsMouse ? rootWindow.accentColor : "transparent"
                Text { text: "Rename..."; color: itmRenMouse.containsMouse ? rootWindow.accentBtnText : rootWindow.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmRenMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        rootWindow.renameTarget = rootWindow.contextMenuTarget;
                        rootWindow.renameDialogVisible = true;
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !rootWindow.contextMenuIsBg
                color: itmDelMouse.containsMouse ? rootWindow.errorColor : "transparent"
                Text {
                    text: contextMenu.inTrash
                          ? (typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Delete " + bridge.selectedCount + " items Permanently") : "Delete Permanently")
                          : (typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Move " + bridge.selectedCount + " items to Trash") : "Move to Trash")
                    color: itmDelMouse.containsMouse ? "#FFFFFF" : rootWindow.errorColor; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10
                }
                MouseArea {
                    id: itmDelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rootWindow.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (contextMenu.inTrash) {
                                if (bridge.selectedCount > 1) {
                                    rootWindow.requestPermanentDeleteSelected();
                                } else {
                                    rootWindow.requestPermanentDeleteSingle(rootWindow.contextMenuTarget);
                                }
                            } else {
                                if (bridge.selectedCount > 1) {
                                    bridge.deleteSelected();
                                } else {
                                    bridge.deleteItem(rootWindow.contextMenuTarget);
                                }
                            }
                        }
                    }
                }
            }

            // Color Tags Divider & Row — Phase 1: actually calls setTagOnItem
            Rectangle {
                width: parent.width - 12; height: 1
                anchors.horizontalCenter: parent.horizontalCenter
                color: rootWindow.borderSubtle
                visible: !rootWindow.contextMenuIsBg
            }

            // Tag names must match TagManager::S_TAGS order exactly
            property var _tagNames: ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                visible: !rootWindow.contextMenuIsBg
                height: 28

                Repeater {
                    model: ["#FF453A", "#FF9F0A", "#FFD60A", "#30D158", "#0A84FF", "#BF5AF2", "#8E8E93"]
                    delegate: Rectangle {
                        width: 16; height: 16; radius: 8
                        color: modelData
                        anchors.verticalCenter: parent.verticalCenter

                        // Check if this tag is currently applied to target
                        // Uses bridge.getTagForItem() here because contextMenuTarget is not a model item.
                        // bridge.tagRevision in the binding forces re-eval after tag change.
                        readonly property bool isApplied: {
                            if (typeof bridge === "undefined" || rootWindow.contextMenuTarget === "") return false
                            void(bridge.tagRevision) // reactivity dependency
                            var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]
                            return bridge.getTagForItem(rootWindow.contextMenuTarget) === tagNames[index]
                        }

                        border.color: isApplied ? rootWindow.textPrimary : (tagMouse.containsMouse ? rootWindow.textSecondary : "transparent")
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
                                    var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]
                                    var tagName = tagNames[index]
                                    if (bridge.selectedCount > 1) {
                                        bridge.setTagOnSelected(tagName);
                                    } else if (rootWindow.contextMenuTarget !== "") {
                                        var current = bridge.getTagForItem(rootWindow.contextMenuTarget)
                                        if (current === tagName) {
                                            bridge.setTagOnItem(rootWindow.contextMenuTarget, "")
                                        } else {
                                            bridge.setTagOnItem(rootWindow.contextMenuTarget, tagName)
                                        }
                                    }
                                }
                                rootWindow.contextMenuVisible = false
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 3A. QuickLook Preview Modal (Space) ─────────────────────────
    Rectangle {
        id: quickLookModal
        opacity: rootWindow.quickLookVisible ? 1.0 : 0.0
        visible: opacity > 0.01 || rootWindow.quickLookVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.72)
        z: 110
        Behavior on opacity { NumberAnimation { duration: rootWindow.quickLookVisible ? 160 : 110; easing.type: rootWindow.quickLookVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property var details: (visible && typeof bridge !== "undefined" && rootWindow.quickLookTarget !== "")
                                       ? bridge.getFileDetails(rootWindow.quickLookTarget)
                                       : null
        readonly property bool isImage: details && details.iconKind === "image"
        readonly property bool isTextLike: details && !details.isDir && !isImage &&
                                           (details.iconKind === "code" || details.iconKind === "file")
        readonly property string textBody: (visible && isTextLike && typeof bridge !== "undefined")
                                           ? bridge.readTextPreview(rootWindow.quickLookTarget, 16384)
                                           : ""

        MouseArea {
            anchors.fill: parent
            enabled: rootWindow.quickLookVisible
            acceptedButtons: Qt.AllButtons
            onClicked: rootWindow.quickLookVisible = false
        }

        Rectangle {
            width: Math.min(parent.width - 80, 620)
            height: Math.min(parent.height - 64, 460)
            anchors.centerIn: parent
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1
            scale: rootWindow.quickLookVisible ? 1.0 : 0.95
            Behavior on scale { NumberAnimation { duration: rootWindow.quickLookVisible ? 160 : 110; easing.type: rootWindow.quickLookVisible ? Easing.OutCubic : Easing.InCubic } }

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        text: quickLookModal.details ? quickLookModal.details.name : "Quick Look"
                        color: rootWindow.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }

                    Text {
                        text: quickLookModal.details ? (quickLookModal.details.kind + " • " + quickLookModal.details.sizeStr) : ""
                        color: rootWindow.textSecondary
                        font.pixelSize: 11
                    }

                    Rectangle {
                        width: 64; height: 26; radius: 6; color: rootWindow.accentColor
                        visible: quickLookModal.details !== null
                        Text { anchors.centerIn: parent; text: "Open"; color: rootWindow.accentBtnText; font.pixelSize: 11; font.bold: true }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (quickLookModal.details && typeof bridge !== "undefined") {
                                    bridge.openItem(quickLookModal.details.path, quickLookModal.details.isDir);
                                }
                                rootWindow.quickLookVisible = false;
                            }
                        }
                    }

                    Rectangle {
                        width: 26; height: 26; radius: 6; color: qlCloseMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                        TinexusVectorIcon { anchors.centerIn: parent; name: "close"; size: 10; color: rootWindow.textPrimary }
                        MouseArea {
                            id: qlCloseMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: rootWindow.quickLookVisible = false
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 8
                    color: rootWindow.inputBg
                    border.color: rootWindow.borderSubtle
                    clip: true

                    Image {
                        anchors.fill: parent
                        anchors.margins: 10
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        cache: true
                        visible: quickLookModal.isImage
                        source: quickLookModal.isImage ? ("file://" + quickLookModal.details.path) : ""
                    }

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 10
                        visible: quickLookModal.isTextLike && quickLookModal.textBody.length > 0
                        clip: true

                        TextArea {
                            readOnly: true
                            text: quickLookModal.textBody
                            color: rootWindow.textPrimary
                            font.family: "Monospace"
                            font.pixelSize: 11
                            wrapMode: TextEdit.Wrap
                            background: null
                        }
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 10
                        visible: !quickLookModal.isImage && !(quickLookModal.isTextLike && quickLookModal.textBody.length > 0)

                        FileVectorIcon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            iconKind: quickLookModal.details ? quickLookModal.details.iconKind : "file"
                            iconName: (quickLookModal.details && quickLookModal.details.iconName) ? quickLookModal.details.iconName : ""
                            isDir: quickLookModal.details ? quickLookModal.details.isDir : false
                            iconSize: 96
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: quickLookModal.details ? (quickLookModal.details.fullPath || "") : ""
                            color: rootWindow.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                            width: 440
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }
        }
    }

    // ── 3B. Get Info Modal ──────────────────────────────────────────
    Rectangle {
        id: getInfoModal
        opacity: rootWindow.getInfoVisible ? 1.0 : 0.0
        visible: opacity > 0.01 || rootWindow.getInfoVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.65)
        z: 110
        Behavior on opacity { NumberAnimation { duration: rootWindow.getInfoVisible ? 160 : 110; easing.type: rootWindow.getInfoVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property var details: (visible && typeof bridge !== "undefined" && rootWindow.getInfoTarget !== "")
                                       ? bridge.getFileDetails(rootWindow.getInfoTarget)
                                       : null

        MouseArea {
            anchors.fill: parent
            enabled: rootWindow.getInfoVisible
            acceptedButtons: Qt.AllButtons
            onClicked: rootWindow.getInfoVisible = false
        }

        Rectangle {
            width: 340
            height: infoModalCol.implicitHeight + 32
            anchors.centerIn: parent
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1
            scale: rootWindow.getInfoVisible ? 1.0 : 0.95
            Behavior on scale { NumberAnimation { duration: rootWindow.getInfoVisible ? 160 : 110; easing.type: rootWindow.getInfoVisible ? Easing.OutCubic : Easing.InCubic } }

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            Column {
                id: infoModalCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    width: parent.width
                    FileVectorIcon {
                        iconKind: getInfoModal.details ? getInfoModal.details.iconKind : "file"
                        iconName: (getInfoModal.details && getInfoModal.details.iconName) ? getInfoModal.details.iconName : ""
                        isDir: getInfoModal.details ? getInfoModal.details.isDir : false
                        iconSize: 36
                    }
                    Column {
                        Layout.fillWidth: true
                        Text {
                            text: getInfoModal.details ? getInfoModal.details.name : ""
                            color: rootWindow.textPrimary; font.pixelSize: 14; font.bold: true; elide: Text.ElideMiddle; width: parent.width
                        }
                        Text {
                            text: getInfoModal.details ? (getInfoModal.details.kind + " • " + getInfoModal.details.sizeStr) : ""
                            color: rootWindow.textSecondary; font.pixelSize: 11
                        }
                    }
                }

                Rectangle { width: parent.width; height: 1; color: rootWindow.borderSubtle }

                Grid {
                    columns: 2
                    width: parent.width
                    rowSpacing: 8
                    columnSpacing: 12

                    Text { text: "Where:"; color: rootWindow.textMuted; font.pixelSize: 11 }
                    Text { text: getInfoModal.details ? (getInfoModal.details.fullPath || "--") : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; elide: Text.ElideMiddle; width: 220 }
                    Text { text: "Created:"; color: rootWindow.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.created) ? getInfoModal.details.created : "--"; color: rootWindow.textPrimary; font.pixelSize: 11 }
                    Text { text: "Modified:"; color: rootWindow.textMuted; font.pixelSize: 11 }
                    Text { text: getInfoModal.details ? (getInfoModal.details.modified || "--") : "--"; color: rootWindow.textPrimary; font.pixelSize: 11 }
                    Text { text: "Permissions:"; color: rootWindow.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.permissions) ? getInfoModal.details.permissions : "--"; color: rootWindow.textPrimary; font.pixelSize: 11; font.family: "Monospace" }
                    Text { text: "Owner:"; color: rootWindow.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.owner) ? (getInfoModal.details.owner + (getInfoModal.details.group ? " (" + getInfoModal.details.group + ")" : "")) : "--"; color: rootWindow.textPrimary; font.pixelSize: 11 }
                }

                Rectangle {
                    width: 80; height: 28; radius: 6; color: rootWindow.accentColor; anchors.right: parent.right
                    Text { anchors.centerIn: parent; text: "Done"; color: rootWindow.accentBtnText; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.getInfoVisible = false }
                }
            }
        }
    }

    // ── 4. New Folder Dialog Modal ──────────────────────────────────
    Rectangle {
        visible: rootWindow.newFolderDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.6)
        z: 100

        Rectangle {
            anchors.centerIn: parent
            width: 320
            height: 140
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text { text: "New Folder Name:"; color: rootWindow.textPrimary; font.pixelSize: 13; font.bold: true }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 6
                    color: rootWindow.inputBg
                    border.color: rootWindow.accentColor
                    border.width: 1

                    TextInput {
                        id: newFolderInput
                        anchors.fill: parent
                        anchors.margins: 6
                        color: rootWindow.textPrimary
                        font.pixelSize: 13
                        focus: rootWindow.newFolderDialogVisible
                        text: "Untitled Folder"
                        selectByMouse: true
                    }
                }

                Row {
                    spacing: 10
                    anchors.right: parent.right

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: rootWindow.hoverBg; border.color: rootWindow.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.newFolderDialogVisible = false }
                    }

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: rootWindow.accentColor
                        Text { anchors.centerIn: parent; text: "Create"; color: rootWindow.accentBtnText; font.bold: true; font.pixelSize: 12 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.createNewFolder(newFolderInput.text);
                                rootWindow.newFolderDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5. Rename Dialog Modal ──────────────────────────────────────
    Rectangle {
        visible: rootWindow.renameDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.6)
        z: 100

        Rectangle {
            anchors.centerIn: parent
            width: 320
            height: 140
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text { text: "Rename Item:"; color: rootWindow.textPrimary; font.pixelSize: 13; font.bold: true }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 6
                    color: rootWindow.inputBg
                    border.color: rootWindow.accentColor
                    border.width: 1

                    TextInput {
                        id: renameInput
                        anchors.fill: parent
                        anchors.margins: 6
                        color: rootWindow.textPrimary
                        font.pixelSize: 13
                        focus: rootWindow.renameDialogVisible
                        text: rootWindow.renameTarget.split("/").pop()
                        selectByMouse: true
                    }
                }

                Row {
                    spacing: 10
                    anchors.right: parent.right

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: rootWindow.hoverBg; border.color: rootWindow.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.renameDialogVisible = false }
                    }

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: rootWindow.accentColor
                        Text { anchors.centerIn: parent; text: "Rename"; color: rootWindow.accentBtnText; font.bold: true; font.pixelSize: 12 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.renameItem(rootWindow.renameTarget, renameInput.text);
                                rootWindow.renameDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5A. Permanent Delete / Empty Trash Confirmation Modal ────────
    Rectangle {
        id: confirmDestroyModal
        visible: rootWindow.confirmDestroyVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.62)
        z: 260

        MouseArea {
            anchors.fill: parent
            enabled: rootWindow.confirmDestroyVisible
            acceptedButtons: Qt.AllButtons
            onClicked: rootWindow.confirmDestroyVisible = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: 380
            height: confirmDestroyCol.implicitHeight + 36
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            ColumnLayout {
                id: confirmDestroyCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        width: 34; height: 34; radius: 8
                        color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.16)
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "warning"
                            size: 18
                            color: rootWindow.errorColor
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: rootWindow.confirmDestroyTitle
                        color: rootWindow.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                        wrapMode: Text.WordWrap
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: rootWindow.confirmDestroyBody
                    color: rootWindow.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        width: 80; height: 30; radius: 6
                        color: cdCancelMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                        border.color: rootWindow.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.textPrimary; font.pixelSize: 12 }
                        MouseArea {
                            id: cdCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: rootWindow.confirmDestroyVisible = false
                        }
                    }

                    Rectangle {
                        width: 136; height: 30; radius: 6
                        color: rootWindow.errorColor
                        opacity: cdConfirmMouse.containsMouse ? 0.88 : 1.0
                        Text {
                            anchors.centerIn: parent
                            text: rootWindow.confirmDestroyButtonLabel
                            color: "#FFFFFF"
                            font.pixelSize: 12
                            font.bold: true
                        }
                        MouseArea {
                            id: cdConfirmMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                var mode = rootWindow.confirmDestroyMode;
                                var tgt = rootWindow.confirmDestroyTarget;
                                rootWindow.confirmDestroyVisible = false;
                                if (typeof bridge === "undefined") return;
                                if (mode === "empty_trash") {
                                    bridge.emptyTrash(true);
                                } else if (mode === "perm_single") {
                                    bridge.deleteItem(tgt, true);
                                } else if (mode === "perm_selected") {
                                    bridge.deleteSelected(true);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5B. Open With App Chooser Modal ─────────────────────────────
    Rectangle {
        id: openWithOverlay
        visible: rootWindow.openWithDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.62)
        z: 250

        MouseArea {
            anchors.fill: parent
            enabled: rootWindow.openWithDialogVisible
            onClicked: rootWindow.openWithDialogVisible = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: 390
            height: Math.min(460, openWithCol.implicitHeight + 32)
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: openWithCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                ColumnLayout {
                    spacing: 2
                    Text {
                        text: "Open With Application"
                        color: rootWindow.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                    }
                    Text {
                        text: rootWindow.openWithTarget.split("/").pop() + (rootWindow.openWithMime !== "" ? ("  (" + rootWindow.openWithMime + ")") : "")
                        color: rootWindow.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: rootWindow.borderSubtle }

                ListView {
                    id: openWithList
                    Layout.fillWidth: true
                    Layout.preferredHeight: 230
                    clip: true
                    spacing: 4
                    model: rootWindow.openWithShowAll
                           ? rootWindow.openWithRecommended.concat(rootWindow.openWithAllApps)
                           : rootWindow.openWithRecommended

                    delegate: Rectangle {
                        width: openWithList.width
                        height: 36
                        radius: 6
                        readonly property bool isChosen: rootWindow.openWithSelectedExec === modelData.exec &&
                                                         rootWindow.openWithSelectedDesktop === modelData.desktopFile
                        color: isChosen ? rootWindow.accentColor : (owRowMouse.containsMouse ? rootWindow.hoverBg : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: modelData.name || "Application"
                                color: isChosen ? rootWindow.accentBtnText : rootWindow.textPrimary
                                font.pixelSize: 12
                                font.weight: modelData.isDefault ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: modelData.isDefault === true
                                width: defTxt.implicitWidth + 10
                                height: 18
                                radius: 4
                                color: isChosen ? Qt.rgba(rootWindow.accentBtnText.r, rootWindow.accentBtnText.g, rootWindow.accentBtnText.b, 0.20) : Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.16)
                                Text {
                                    id: defTxt
                                    anchors.centerIn: parent
                                    text: "Default"
                                    color: isChosen ? rootWindow.accentBtnText : rootWindow.accentColor
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }
                            }
                        }

                        MouseArea {
                            id: owRowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.openWithSelectedExec = modelData.exec || "";
                                rootWindow.openWithSelectedDesktop = modelData.desktopFile || "";
                            }
                            onDoubleClicked: {
                                rootWindow.openWithSelectedExec = modelData.exec || "";
                                rootWindow.openWithSelectedDesktop = modelData.desktopFile || "";
                                if (typeof bridge !== "undefined" && rootWindow.openWithSelectedExec !== "") {
                                    bridge.openWithApp(rootWindow.openWithTarget,
                                                       rootWindow.openWithSelectedExec,
                                                       rootWindow.openWithSelectedDesktop,
                                                       rootWindow.openWithSetDefault);
                                    rootWindow.openWithDialogVisible = false;
                                }
                            }
                        }
                    }
                }

                // Expand all applications toggle
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: rootWindow.openWithShowAll ? "Show Recommended Only" : ("Show All Applications (" + rootWindow.openWithAllApps.length + ")")
                        color: rootWindow.accentColor
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: rootWindow.openWithShowAll = !rootWindow.openWithShowAll
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Set as default checkbox
                    Item {
                        implicitWidth: alwaysUseRow.implicitWidth
                        implicitHeight: 20

                        Row {
                            id: alwaysUseRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle {
                                width: 14; height: 14; radius: 3
                                anchors.verticalCenter: parent.verticalCenter
                                color: rootWindow.openWithSetDefault ? rootWindow.accentColor : "transparent"
                                border.color: rootWindow.openWithSetDefault ? rootWindow.accentColor : rootWindow.textMuted
                                border.width: 1.5
                                TinexusVectorIcon {
                                    visible: rootWindow.openWithSetDefault
                                    anchors.centerIn: parent
                                    name: "check"; size: 9; color: rootWindow.accentBtnText
                                }
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Always use"
                                color: rootWindow.textSecondary
                                font.pixelSize: 11
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: rootWindow.openWithSetDefault = !rootWindow.openWithSetDefault
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        width: 74; height: 28; radius: 6; color: rootWindow.hoverBg
                        border.color: rootWindow.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.openWithDialogVisible = false }
                    }

                    Rectangle {
                        width: 74; height: 28; radius: 6
                        color: rootWindow.openWithSelectedExec !== "" ? rootWindow.accentColor : rootWindow.hoverBg
                        Text {
                            anchors.centerIn: parent
                            text: "Open"
                            color: rootWindow.openWithSelectedExec !== "" ? rootWindow.accentBtnText : rootWindow.textMuted
                            font.bold: true
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: rootWindow.openWithSelectedExec !== ""
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.openWithApp(rootWindow.openWithTarget,
                                                       rootWindow.openWithSelectedExec,
                                                       rootWindow.openWithSelectedDesktop,
                                                       rootWindow.openWithSetDefault);
                                }
                                rootWindow.openWithDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Phase 2A: Async File Operation Progress Toast / Card ────────────────
    Rectangle {
        id: operationCard
        visible: typeof bridge !== "undefined" && bridge.isOperating
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        width: 320
        height: 74
        radius: 10
        color: rootWindow.modalBg
        border.color: rootWindow.borderSubtle
        border.width: 1
        z: 9999

        Column {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6

            Row {
                width: parent.width
                spacing: 8

                Text {
                    id: opTitle
                    text: typeof bridge !== "undefined" ? bridge.currentOperationName : "Working..."
                    color: rootWindow.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                    width: parent.width - cancelBtn.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                }

                Rectangle {
                    id: cancelBtn
                    width: 54
                    height: 20
                    radius: 4
                    color: cancelMouse.containsMouse ? rootWindow.errorColor : rootWindow.hoverBg
                    border.color: rootWindow.borderSubtle
                    border.width: 1
                    anchors.verticalCenter: parent.verticalCenter

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: cancelMouse.containsMouse ? "#FFFFFF" : rootWindow.textPrimary
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: cancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.cancelCurrentOperation()
                            }
                        }
                    }
                }
            }

            // Progress bar track
            Rectangle {
                width: parent.width
                height: 6
                radius: 3
                color: rootWindow.hoverBg

                Rectangle {
                    height: parent.height
                    radius: 3
                    color: rootWindow.accentColor
                    width: parent.width * (typeof bridge !== "undefined" ? Math.min(Math.max(bridge.operationProgress, 0.0), 1.0) : 0.0)

                    Behavior on width {
                        NumberAnimation { duration: 100 }
                    }
                }
            }

            // Telemetry label: % and speed
            Row {
                width: parent.width

                Text {
                    text: {
                        if (typeof bridge === "undefined") return "0%"
                        var pct = Math.round(bridge.operationProgress * 100)
                        return pct + "%"
                    }
                    color: rootWindow.textSecondary
                    font.pixelSize: 10
                }

                Item { Layout.fillWidth: true; width: 10 }

                Text {
                    anchors.right: parent.right
                    text: typeof bridge !== "undefined" && bridge.operationSpeedStr !== "" ? bridge.operationSpeedStr : ""
                    color: rootWindow.successColor
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }
    }

    // =========================================================================
    // PHASE 2B: INTERACTIVE CONFLICT RESOLUTION MODAL DIALOG
    // =========================================================================
    Rectangle {
        id: conflictModalOverlay
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.65)
        visible: typeof bridge !== "undefined" && bridge.conflictDialogVisible
        z: 9999

        // Consume mouse clicks so underlying window cannot be clicked
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: true
        }

        // Modal Dialog Card
        Rectangle {
            id: conflictCard
            width: 480
            height: cardContent.height + 40
            radius: 12
            color: rootWindow.modalBg
            border.color: rootWindow.borderSubtle
            border.width: 1
            anchors.centerIn: parent

            Column {
                id: cardContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 16

                // Header with Warning / Duplicate Icon
                Row {
                    spacing: 12
                    width: parent.width

                    Rectangle {
                        width: 36
                        height: 36
                        radius: 8
                        color: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch)
                               ? Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.15)
                               : Qt.rgba(rootWindow.warningColor.r, rootWindow.warningColor.g, rootWindow.warningColor.b, 0.15)

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch) ? "warning" : "document"
                            size: 18
                            color: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch) ? rootWindow.errorColor : rootWindow.warningColor
                        }
                    }

                    Column {
                        width: parent.width - 48
                        spacing: 4

                        Text {
                            text: {
                                var name = (typeof bridge !== "undefined" && bridge.conflictDetails) ? (bridge.conflictDetails.fileName || "") : "";
                                return "An item named \"" + name + "\" already exists."
                            }
                            color: rootWindow.textPrimary
                            font.pixelSize: 14
                            font.bold: true
                            elide: Text.ElideMiddle
                            width: parent.width
                        }

                        Text {
                            text: "Do you want to replace it with the new item you are pasting?"
                            color: rootWindow.textSecondary
                            font.pixelSize: 12
                            width: parent.width
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // Type mismatch warning banner (Safeguard)
                Rectangle {
                    width: parent.width
                    height: typeMismatchCol.height + 16
                    radius: 8
                    color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.12)
                    border.color: rootWindow.errorColor
                    visible: typeof bridge !== "undefined" && bridge.conflictDetails ? Boolean(bridge.conflictDetails.isTypeMismatch) : false

                    Column {
                        id: typeMismatchCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 4

                        Text {
                            text: "WARNING: Type Mismatch (Folder vs File)"
                            color: rootWindow.errorColor
                            font.pixelSize: 11
                            font.bold: true
                        }

                        Text {
                            text: {
                                if (typeof bridge === "undefined" || !bridge.conflictDetails) return "";
                                var count = bridge.conflictDetails.destDirItemCount || 0;
                                var sizeStr = bridge.conflictDetails.destDirTotalSizeStr || "0 B";
                                return "Replacing this folder will permanently delete all " + count + " items (" + sizeStr + ") inside it."
                            }
                            color: rootWindow.textPrimary
                            font.pixelSize: 11
                            width: parent.width
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // Comparison Cards (Existing vs Incoming)
                Row {
                    width: parent.width
                    spacing: 12

                    // Existing Item Card
                    Rectangle {
                        width: (parent.width - 12) / 2
                        height: 72
                        radius: 8
                        color: rootWindow.hoverBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Text {
                                text: "Existing Item"
                                color: rootWindow.textSecondary
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.destSizeStr || "0 B") : ""
                                color: rootWindow.textPrimary
                                font.pixelSize: 12
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.destMtimeStr || "") : ""
                                color: rootWindow.textMuted
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }

                    // Incoming Item Card
                    Rectangle {
                        width: (parent.width - 12) / 2
                        height: 72
                        radius: 8
                        color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.10)
                        border.color: Qt.rgba(rootWindow.accentColor.r, rootWindow.accentColor.g, rootWindow.accentColor.b, 0.28)
                        border.width: 1

                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Text {
                                text: "Incoming Item"
                                color: rootWindow.accentColor
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.sourceSizeStr || "0 B") : ""
                                color: rootWindow.textPrimary
                                font.pixelSize: 12
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.sourceMtimeStr || "") : ""
                                color: rootWindow.textMuted
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }
                }

                // "Apply to all" checkbox (disabled if type mismatch)
                Row {
                    spacing: 8
                    visible: !(typeof bridge !== "undefined" && bridge.conflictDetails && Boolean(bridge.conflictDetails.isTypeMismatch))

                    Rectangle {
                        width: 16
                        height: 16
                        radius: 4
                        color: (typeof bridge !== "undefined" && bridge.applyToAll) ? rootWindow.accentColor : rootWindow.hoverBg
                        border.color: (typeof bridge !== "undefined" && bridge.applyToAll) ? rootWindow.accentColor : rootWindow.borderSubtle
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "check"
                            size: 11
                            color: rootWindow.accentBtnText
                            visible: typeof bridge !== "undefined" && bridge.applyToAll
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.applyToAll = !bridge.applyToAll;
                                }
                            }
                        }
                    }

                    Text {
                        text: "Apply to all conflicts in this operation"
                        color: rootWindow.textSecondary
                        font.pixelSize: 12
                        anchors.verticalCenter: parent.verticalCenter

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.applyToAll = !bridge.applyToAll;
                                }
                            }
                        }
                    }
                }

                // Action Buttons Row: Skip, Keep Both, Replace
                Row {
                    width: parent.width
                    spacing: 10

                    Item {
                        width: parent.width - (skipBtn.width + keepBtn.width + replaceBtn.width + 20)
                    }

                    // Skip Button
                    Rectangle {
                        id: skipBtn
                        width: 80
                        height: 32
                        radius: 6
                        color: skipMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Skip"
                            color: rootWindow.textPrimary
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: skipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(0, bridge.applyToAll); // 0 = Skip
                                }
                            }
                        }
                    }

                    // Keep Both Button
                    Rectangle {
                        id: keepBtn
                        width: 96
                        height: 32
                        radius: 6
                        color: keepMouse.containsMouse ? rootWindow.pressBg : rootWindow.hoverBg
                        border.color: rootWindow.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Keep Both"
                            color: rootWindow.textPrimary
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: keepMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(2, bridge.applyToAll); // 2 = KeepBoth
                                }
                            }
                        }
                    }

                    // Replace Button
                    Rectangle {
                        id: replaceBtn
                        width: 86
                        height: 32
                        radius: 6
                        color: rootWindow.accentColor
                        opacity: replaceMouse.containsMouse ? 0.88 : 1.0

                        Text {
                            anchors.centerIn: parent
                            text: "Replace"
                            color: rootWindow.accentBtnText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        MouseArea {
                            id: replaceMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(1, bridge.applyToAll); // 1 = Replace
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

