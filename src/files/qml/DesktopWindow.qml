// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DesktopWindow.qml — Multi-Display Desktop Layer, Free Icon Layout & Menu
// Icons live on the primary output; every output displays the desktop surface
// and shared theme-styled context menu.
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: desktopWin
    width: Screen.width > 0 ? Screen.width : 1280
    height: Screen.height > 0 ? Screen.height : 720
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Tinexus Desktop"

    property bool isPrimaryScreen: true
    property string screenName: ""

    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color menuBg: pal.bgCard
    readonly property color modalBg: pal.bgCard
    readonly property color inputBg: isDark ? Qt.rgba(0.06, 0.06, 0.07, 0.88) : Qt.rgba(1, 1, 1, 0.94)
    readonly property color textPrimary: pal.textPrimary
    readonly property color textSecondary: pal.textSecondary
    readonly property color textMuted: pal.textDisabled
    readonly property color borderSubtle: pal.borderHairline
    readonly property color hoverBg: pal.hoverFill
    readonly property color pressBg: pal.pressedFill
    readonly property color selectedBg: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.18)
    readonly property color errorColor: pal.error
    readonly property color successColor: pal.success

    readonly property int cellW: 98
    readonly property int cellH: 104
    readonly property int tileW: 90
    readonly property int tileH: 96

    // Shared properties expected by FolderDropTarget & InlineRenameField
    property string dndHoverTarget: ""
    property string dndActionHint: ""
    property bool dndDropAllowed: false
    property int dndAutoScrollDir: 0
    readonly property bool overlayMenuMode: (typeof desktopMenuHost !== "undefined" && desktopMenuHost !== null)
    property bool contextMenuVisible: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property string contextMenuTarget: ""
    property bool contextMenuIsDir: false
    property bool contextMenuIsBg: true

    onContextMenuVisibleChanged: {
        if (!overlayMenuMode) return;
        if (contextMenuVisible) {
            desktopMenuHost.openMenu(desktopWin, desktopWin.screenName,
                                     desktopWin.contextMenuX, desktopWin.contextMenuY,
                                     desktopWin.buildContextMenuItems(),
                                     desktopWin.isDark, desktopWin.accentColor, desktopWin.accentBtnText);
        } else {
            desktopMenuHost.closeMenu();
        }
    }
    property bool confirmDestroyVisible: false
    property var confirmDestroyPaths: []
    property bool newFolderModalVisible: false
    property string newFolderValidationError: ""
    property bool propertiesVisible: false
    property string propertiesTarget: ""
    property var propertiesDetails: null
    property bool propertiesIsMulti: false
    property var propertiesMultiSummary: null

    // Open With dialog state
    property bool openWithDialogVisible: false
    property string openWithTarget: ""
    property string openWithMime: ""
    property var openWithRecommended: []
    property var openWithAllApps: []
    property bool openWithShowAll: false
    property bool openWithSetDefault: false
    property string openWithSelectedExec: ""
    property string openWithSelectedDesktop: ""

    // Local free-placement drag state (tracks active reposition gesture)
    property bool itemDragging: false
    property string draggingPath: ""
    property real dragDeltaX: 0
    property real dragDeltaY: 0

    readonly property bool isInputFocused: (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "") ||
                                           newFolderInput.activeFocus
    readonly property bool isModalOpen: confirmDestroyVisible || newFolderModalVisible ||
                                        propertiesVisible || openWithDialogVisible

    function formatDisplayLabel(rawName) {
        if (!rawName) return "";
        const s = String(rawName);
        if (s.length <= 22) return s;
        // Preserve start + extension so long filenames always render with a crisp ellipsis.
        const dot = s.lastIndexOf(".");
        if (dot > 0 && s.length - dot <= 8) {
            const ext = s.slice(dot);
            const keepStart = Math.max(6, 17 - ext.length);
            return s.slice(0, keepStart) + "…" + ext;
        }
        return s.slice(0, 11) + "…" + s.slice(s.length - 8);
    }

    function validateFolderName(name) {
        const clean = String(name || "").trim();
        if (clean.length === 0) return "Folder name cannot be empty.";
        if (clean === "." || clean === "..") return "Reserved folder name.";
        if (clean.indexOf("/") >= 0) return "Folder name cannot contain '/'.";
        return "";
    }

    function isDesktopOriginDrag(dragObj) {
        if (!dragObj || typeof dragObj.getDataAsString !== "function") return false;
        var meta = dragObj.getDataAsString("application/x-tinexus-desktop-drag");
        return Boolean(meta && meta.indexOf(",") >= 0);
    }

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
        return [];
    }

    function clearDndHover() {
        dndHoverTarget = "";
        dndActionHint = "";
        dndDropAllowed = false;
        dndAutoScrollDir = 0;
    }

    function updateDragAutoScroll(y) {
        dndAutoScrollDir = 0;
    }

    function startItemDrag(pressedPath, modifiers, sourceObj, originX, originY) {
        if (typeof bridge === "undefined" || !pressedPath || pressedPath === "") return;
        var dragPaths;
        if (bridge.isSelected(pressedPath)) {
            dragPaths = bridge.selectedPaths.slice();
        } else {
            bridge.selectItem(pressedPath);
            dragPaths = [pressedPath];
        }
        if (!dragPaths || dragPaths.length === 0) dragPaths = [pressedPath];
        bridge.setDesktopDragOrigin(Math.round(originX || 0), Math.round(originY || 0));
        bridge.scheduleExternalDrag(dragPaths, modifiers, desktopWin);
    }

    Connections {
        target: (typeof bridge !== "undefined") ? bridge : null
        function onExternalDragFinished() {
            desktopWin.clearDndHover();
            desktopWin.itemDragging = false;
            desktopWin.draggingPath = "";
            desktopWin.dragDeltaX = 0;
            desktopWin.dragDeltaY = 0;
        }
    }

    function requestPermanentDeleteSelected() {
        if (typeof bridge === "undefined" || bridge.selectedCount <= 0) return;
        confirmDestroyPaths = bridge.selectedPaths.slice();
        confirmDestroyVisible = true;
    }

    function createFolderInline() {
        if (typeof bridge === "undefined") return;
        if (bridge.createNewFolder("New Folder") && bridge.selectedPath !== "") {
            bridge.beginInlineRename(bridge.selectedPath);
        }
    }

    function openNewFolderModal() {
        createFolderInline();
    }

    function openProperties(targetPath) {
        if (typeof bridge === "undefined") return;
        if (bridge.selectedCount > 1 && (!targetPath || bridge.isSelected(targetPath))) {
            propertiesIsMulti = true;
            propertiesTarget = bridge.currentPath;
            propertiesMultiSummary = bridge.getMultiFileSummary(bridge.selectedPaths);
            propertiesDetails = null;
            propertiesVisible = true;
            return;
        }
        const p = targetPath || (bridge.selectedPath !== "" ? bridge.selectedPath : bridge.currentPath);
        if (!p || p === "") return;
        propertiesIsMulti = false;
        propertiesTarget = p;
        propertiesMultiSummary = null;
        propertiesDetails = bridge.getFileDetails(p);
        propertiesVisible = true;
    }

    function openOpenWithDialog(targetPath) {
        if (typeof bridge === "undefined" || !targetPath || targetPath === "") return;
        const data = bridge.getOpenWithApps(targetPath);
        openWithTarget = targetPath;
        openWithMime = data.mimeType || "";
        openWithRecommended = data.recommended || [];
        openWithAllApps = data.otherApps || [];
        openWithShowAll = (openWithRecommended.length === 0);
        openWithSetDefault = false;
        if (openWithRecommended.length > 0) {
            openWithSelectedExec = openWithRecommended[0].exec || "";
            openWithSelectedDesktop = openWithRecommended[0].desktopFile || "";
        } else if (openWithAllApps.length > 0) {
            openWithSelectedExec = openWithAllApps[0].exec || "";
            openWithSelectedDesktop = openWithAllApps[0].desktopFile || "";
        } else {
            openWithSelectedExec = "";
            openWithSelectedDesktop = "";
        }
        openWithDialogVisible = true;
    }

    function hitTestIconAt(lx, ly) {
        if (!desktopWin.isPrimaryScreen || typeof bridge === "undefined" || !bridge.fileModel) return "";
        const posMap = bridge.desktopPositions;
        const count = bridge.fileModel.count;
        for (var i = count - 1; i >= 0; --i) {
            const p = bridge.entryPathAt(i);
            const name = p.split("/").pop();
            const pt = posMap[name];
            if (!pt) continue;
            if (lx >= pt.x && lx <= pt.x + desktopWin.tileW &&
                ly >= pt.y && ly <= pt.y + desktopWin.tileH) {
                return p;
            }
        }
        return "";
    }

    // ── Keyboard shortcuts (enabled when no modal or text input has focus) ──
    Shortcut {
        sequence: "Escape"
        enabled: !desktopWin.isModalOpen && (desktopWin.contextMenuVisible || (typeof bridge !== "undefined" && (bridge.inlineRenamePath !== "" || bridge.selectedCount > 0)))
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "") {
                bridge.cancelInlineRename();
                return;
            }
            if (desktopWin.contextMenuVisible) { desktopWin.contextMenuVisible = false; return; }
            if (typeof bridge !== "undefined") bridge.clearSelection();
        }
    }
    Shortcut { sequence: "Ctrl+A"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.selectAll() }
    Shortcut { sequence: "Ctrl+C"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.copySelected() }
    Shortcut { sequence: "Ctrl+X"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.cutSelected() }
    Shortcut { sequence: "Ctrl+V"; enabled: !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.pasteItem("") }
    Shortcut { sequence: "Ctrl+Z"; enabled: !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible && typeof bridge !== "undefined" && bridge.canUndo; onActivated: bridge.undoLastAction() }
    Shortcut { sequence: "Ctrl+D"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible && typeof bridge !== "undefined" && bridge.selectedCount > 0; onActivated: bridge.duplicateSelected() }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: desktopWin.openNewFolderModal() }
    Shortcut { sequence: "F2"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible && typeof bridge !== "undefined" && bridge.selectedCount === 1; onActivated: bridge.beginInlineRename(bridge.selectedPath) }
    Shortcut { sequence: "F5"; enabled: !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.refresh() }
    Shortcut { sequence: "Delete"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: if (typeof bridge !== "undefined") bridge.deleteSelected(false) }
    Shortcut { sequence: "Shift+Delete"; enabled: desktopWin.isPrimaryScreen && !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: desktopWin.requestPermanentDeleteSelected() }
    Shortcut { sequence: "Alt+Return"; enabled: !desktopWin.isModalOpen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible; onActivated: desktopWin.openProperties("") }
    Shortcut {
        sequence: "Return"
        enabled: desktopWin.isPrimaryScreen && !desktopWin.isInputFocused && !desktopWin.contextMenuVisible && !desktopWin.isModalOpen && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            var details = bridge.selectedItemDetails;
            bridge.openItem(bridge.selectedPath, details.isDir === true);
        }
    }

    // Full usable-area canvas: covers every edge pixel so rubber-band selection
    // and right-click work along all edges and corners without a dead border strip.
    Item {
        id: desktopCanvas
        anchors.fill: parent
        focus: true

        Keys.onLeftPressed: function(e) {
            if (!desktopWin.isPrimaryScreen || desktopWin.contextMenuVisible || desktopWin.isModalOpen || desktopWin.isInputFocused) return;
            if (typeof bridge !== "undefined") bridge.navigateDesktopArrow(-1, 0, (e.modifiers & Qt.ShiftModifier) !== 0);
            e.accepted = true;
        }
        Keys.onRightPressed: function(e) {
            if (!desktopWin.isPrimaryScreen || desktopWin.contextMenuVisible || desktopWin.isModalOpen || desktopWin.isInputFocused) return;
            if (typeof bridge !== "undefined") bridge.navigateDesktopArrow(1, 0, (e.modifiers & Qt.ShiftModifier) !== 0);
            e.accepted = true;
        }
        Keys.onUpPressed: function(e) {
            if (!desktopWin.isPrimaryScreen || desktopWin.contextMenuVisible || desktopWin.isModalOpen || desktopWin.isInputFocused) return;
            if (typeof bridge !== "undefined") bridge.navigateDesktopArrow(0, -1, (e.modifiers & Qt.ShiftModifier) !== 0);
            e.accepted = true;
        }
        Keys.onDownPressed: function(e) {
            if (!desktopWin.isPrimaryScreen || desktopWin.contextMenuVisible || desktopWin.isModalOpen || desktopWin.isInputFocused) return;
            if (typeof bridge !== "undefined") bridge.navigateDesktopArrow(0, 1, (e.modifiers & Qt.ShiftModifier) !== 0);
            e.accepted = true;
        }

        // Operation error pill (top center, never truncates short messages)
        Rectangle {
            visible: typeof bridge !== "undefined" && bridge.operationError !== ""
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            z: 50
            radius: 10
            height: 34
            width: Math.min(parent.width - 32, Math.max(180, errRow.implicitWidth + 28))
            color: "#3D181C"
            border.color: desktopWin.errorColor
            border.width: 1

            RowLayout {
                id: errRow
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                spacing: 10

                Text {
                    id: errText
                    Layout.fillWidth: true
                    text: typeof bridge !== "undefined" ? bridge.operationError : ""
                    textFormat: Text.PlainText
                    color: "#FF8A80"
                    font.family: "Inter"
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                Rectangle {
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    radius: 10
                    color: errCloseMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"
                    Text { anchors.centerIn: parent; text: "×"; color: "#FFFFFF"; font.pixelSize: 14 }
                    MouseArea {
                        id: errCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof bridge !== "undefined") bridge.clearOperationError()
                    }
                }
            }
        }

        // Background DropArea: repositions desktop-origin drags (collision-free) and
        // accepts external drops from File Manager -> ~/Desktop.
        DropArea {
            id: desktopBgDrop
            anchors.fill: parent
            z: 1
            function evaluateHover(drag) {
                if (typeof bridge === "undefined") { drag.accepted = false; return false; }
                var paths = desktopWin.extractDropPaths(drag);
                if (!paths || paths.length === 0) {
                    drag.accepted = false;
                    desktopWin.clearDndHover();
                    return false;
                }
                if (desktopWin.isDesktopOriginDrag(drag)) {
                    desktopWin.clearDndHover();
                    drag.accepted = true;
                    return true;
                }
                var allowed = bridge.canDropPaths(paths, bridge.currentPath, -1);
                desktopWin.dndHoverTarget = bridge.currentPath;
                desktopWin.dndDropAllowed = allowed;
                desktopWin.dndActionHint = allowed ? bridge.dropActionLabel(paths, bridge.currentPath, -1) : "Cannot drop here";
                drag.accepted = allowed;
                return allowed;
            }
            onEntered: function(drag) { evaluateHover(drag); }
            onPositionChanged: function(drag) { evaluateHover(drag); }
            onExited: desktopWin.clearDndHover()
            onDropped: function(drop) {
                var paths = desktopWin.extractDropPaths(drop);
                desktopWin.clearDndHover();
                if (typeof bridge === "undefined" || !paths || paths.length === 0) return;
                if (desktopWin.isDesktopOriginDrag(drop)) {
                    var parts = drop.getDataAsString("application/x-tinexus-desktop-drag").split(",");
                    if (parts.length === 2) {
                        var ox = parseInt(parts[0], 10);
                        var oy = parseInt(parts[1], 10);
                        if (!isNaN(ox) && !isNaN(oy)) {
                            var dx = Math.round((drop.x - iconLayer.x) - ox);
                            var dy = Math.round((drop.y - iconLayer.y) - oy);
                            bridge.moveDesktopItems(paths, dx, dy);
                            drop.acceptProposedAction();
                            return;
                        }
                    }
                    return;
                }
                if (bridge.performDropPaths(paths, bridge.currentPath, -1)) {
                    drop.acceptProposedAction();
                }
            }
        }

        // Marquee rubber-band on empty desktop
        Rectangle {
            id: rubberBand
            visible: false
            z: 30
            color: Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.12)
            border.color: Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.65)
            border.width: 1
            radius: 2
            property real startX: 0
            property real startY: 0
        }

        property var baseDragSelection: []

        function computeRubberBandSelection() {
            if (!desktopWin.isPrimaryScreen || typeof bridge === "undefined" || !bridge.fileModel) return;
            const posMap = bridge.desktopPositions;
            const count = bridge.fileModel.count;
            const rx = rubberBand.x - iconLayer.x;
            const ry = rubberBand.y - iconLayer.y;
            const hits = [];
            for (var i = 0; i < count; ++i) {
                const p = bridge.entryPathAt(i);
                const name = p.split("/").pop();
                const pt = posMap[name];
                if (!pt) continue;
                const ix = pt.x;
                const iy = pt.y;
                if (!(rx > ix + desktopWin.tileW || rx + rubberBand.width < ix ||
                      ry > iy + desktopWin.tileH || ry + rubberBand.height < iy)) {
                    hits.push(p);
                }
            }
            var merged = desktopCanvas.baseDragSelection.slice();
            for (var m = 0; m < hits.length; ++m) {
                if (merged.indexOf(hits[m]) === -1) merged.push(hits[m]);
            }
            bridge.setSelectedPaths(merged);
        }

        MouseArea {
            id: bgMouse
            anchors.fill: parent
            z: 2
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: true
            onPressed: function(mouse) {
                desktopCanvas.forceActiveFocus();
                desktopWin.contextMenuVisible = false;
                if (mouse.button === Qt.LeftButton && desktopWin.isPrimaryScreen) {
                    rubberBand.startX = mouse.x;
                    rubberBand.startY = mouse.y;
                    rubberBand.x = mouse.x;
                    rubberBand.y = mouse.y;
                    rubberBand.width = 0;
                    rubberBand.height = 0;
                    rubberBand.visible = true;
                    desktopCanvas.baseDragSelection = (typeof bridge !== "undefined" && (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                                                      ? bridge.selectedPaths.slice() : [];
                }
            }
            onPositionChanged: function(mouse) {
                if (!rubberBand.visible) return;
                rubberBand.x = Math.min(rubberBand.startX, mouse.x);
                rubberBand.y = Math.min(rubberBand.startY, mouse.y);
                rubberBand.width = Math.abs(mouse.x - rubberBand.startX);
                rubberBand.height = Math.abs(mouse.y - rubberBand.startY);
                if (rubberBand.width > 4 || rubberBand.height > 4) {
                    desktopCanvas.computeRubberBandSelection();
                }
            }
            onReleased: function(mouse) {
                if (rubberBand.visible) {
                    var wasDragged = rubberBand.width > 5 || rubberBand.height > 5;
                    if (wasDragged) desktopCanvas.computeRubberBandSelection();
                    rubberBand.visible = false;
                    if (wasDragged) return;
                }
                if (mouse.button === Qt.RightButton) {
                    desktopWin.contextMenuTarget = typeof bridge !== "undefined" ? bridge.currentPath : "";
                    desktopWin.contextMenuIsDir = true;
                    desktopWin.contextMenuIsBg = true;
                    var pt = bgMouse.mapToItem(desktopWin.contentItem, mouse.x, mouse.y);
                    desktopWin.contextMenuX = pt.x;
                    desktopWin.contextMenuY = pt.y;
                    desktopWin.contextMenuVisible = true;
                } else if (mouse.button === Qt.LeftButton && desktopWin.isPrimaryScreen &&
                           typeof bridge !== "undefined" &&
                           !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                    bridge.clearSelection();
                }
            }
        }

        // Free-placement icon canvas (primary display only) with 12px outer breathing margin
        Item {
            id: iconLayer
            anchors.fill: parent
            anchors.margins: 12
            z: 4
            visible: desktopWin.isPrimaryScreen

            onWidthChanged: if (desktopWin.isPrimaryScreen && typeof bridge !== "undefined" && width > 0 && height > 0) bridge.setDesktopViewport(Math.floor(width), Math.floor(height))
            onHeightChanged: if (desktopWin.isPrimaryScreen && typeof bridge !== "undefined" && width > 0 && height > 0) bridge.setDesktopViewport(Math.floor(width), Math.floor(height))
            Component.onCompleted: if (desktopWin.isPrimaryScreen && typeof bridge !== "undefined" && width > 0 && height > 0) bridge.setDesktopViewport(Math.floor(width), Math.floor(height))

            Repeater {
                id: iconRepeater
                model: (desktopWin.isPrimaryScreen && typeof bridge !== "undefined") ? bridge.fileModel : null

                delegate: Rectangle {
                    id: desktopTile
                    required property var model
                    required property int index

                    readonly property string itemPath: model.path || ""
                    readonly property string itemName: model.name || ""
                    readonly property bool itemIsDir: model.isDir === true
                    readonly property bool isSelected: typeof bridge !== "undefined" && bridge.selectedPaths.indexOf(itemPath) >= 0
                    readonly property var savedPos: {
                        if (typeof bridge === "undefined") return { x: 0, y: 0 };
                        void(bridge.desktopLayoutVersion);
                        const map = bridge.desktopPositions;
                        return map[itemName] || { x: 0, y: 0 };
                    }
                    readonly property bool isPartOfMove: desktopWin.itemDragging &&
                        (itemPath === desktopWin.draggingPath || isSelected)

                    x: Math.max(0, Math.min(Math.max(0, iconLayer.width - width),
                                            savedPos.x + (isPartOfMove ? desktopWin.dragDeltaX : 0)))
                    y: Math.max(0, Math.min(Math.max(0, iconLayer.height - height),
                                            savedPos.y + (isPartOfMove ? desktopWin.dragDeltaY : 0)))
                    width: desktopWin.tileW
                    height: desktopWin.tileH
                    radius: 10
                    z: isPartOfMove ? 20 : (isSelected ? 10 : 4)
                    opacity: isPartOfMove ? 0.86 : 1.0

                    color: tileDrop.activeDragHover
                           ? (tileDrop.dropAllowed ? desktopWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.22))
                           : (isSelected ? desktopWin.selectedBg : (tileMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"))
                    border.color: tileDrop.activeDragHover
                                  ? (tileDrop.dropAllowed ? desktopWin.accentColor : "#FF453A")
                                  : (isSelected ? Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.55) : "transparent")
                    border.width: tileDrop.activeDragHover ? 1.5 : (isSelected ? 1 : 0)

                    FolderDropTarget {
                        id: tileDrop
                        anchors.fill: parent
                        z: 4
                        enabled: desktopTile.itemIsDir
                        appWin: desktopWin
                        targetPath: desktopTile.itemPath
                        enableSpringLoad: false
                    }

                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        anchors.topMargin: 6
                        spacing: 5
                        width: desktopWin.tileW - 2

                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 46
                            height: 46

                            FileVectorIcon {
                                anchors.centerIn: parent
                                iconKind: model.iconKind
                                iconName: model.iconName ? model.iconName : ""
                                filePath: desktopTile.itemPath
                                isDir: desktopTile.itemIsDir
                                isSymLink: model.isSymLink === true
                                iconSize: 46
                            }
                        }

                        Item {
                            id: labelWrap
                            width: desktopWin.tileW - 2
                            height: 34

                            Rectangle {
                                id: labelPill
                                anchors.top: parent.top
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.min(parent.width, Math.ceil(tileText.paintedWidth) + 10)
                                height: Math.min(parent.height, Math.ceil(tileText.paintedHeight) + 4)
                                radius: 5
                                visible: !tileRename.visible && tileText.text !== ""
                                color: isSelected
                                       ? Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.90)
                                       : (desktopWin.isDark ? Qt.rgba(0, 0, 0, 0.44) : Qt.rgba(0, 0, 0, 0.50))
                            }

                            Text {
                                id: tileText
                                anchors.top: parent.top
                                anchors.topMargin: 2
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: parent.width - 4
                                visible: !tileRename.visible
                                text: desktopWin.formatDisplayLabel(desktopTile.itemName)
                                textFormat: Text.PlainText
                                color: isSelected ? desktopWin.accentBtnText : "#FFFFFF"
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: isSelected ? Font.Medium : Font.Normal
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignTop
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideMiddle
                            }

                            InlineRenameField {
                                id: tileRename
                                x: 2
                                width: parent.width - 4
                                anchors.top: parent.top
                                height: 24
                                fontPixelSize: 11
                                allowMultilineWidth: false
                                horizontalAlign: Text.AlignHCenter
                                appWin: desktopWin
                                focusReturnTarget: desktopCanvas
                                viewActive: true
                                itemPath: desktopTile.itemPath
                                itemName: desktopTile.itemName
                                isDir: desktopTile.itemIsDir
                            }
                        }
                    }

                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        z: 5
                        hoverEnabled: true
                        preventStealing: true
                        enabled: !(typeof bridge !== "undefined" && bridge.inlineRenamePath === desktopTile.itemPath)
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.ArrowCursor
                        property real pressWinX: 0
                        property real pressWinY: 0
                        property bool dragArmed: false
                        property bool dragMoved: false
                        property bool wasMultiOnPress: false

                        onPressed: function(mouse) {
                            desktopCanvas.forceActiveFocus();
                            desktopWin.contextMenuVisible = false;
                            wasMultiOnPress = false;
                            dragMoved = false;
                            if (mouse.button === Qt.LeftButton) {
                                if (typeof bridge !== "undefined" && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                                    if (bridge.isSelected(desktopTile.itemPath) && bridge.selectedCount > 1) {
                                        wasMultiOnPress = true;
                                    } else {
                                        bridge.selectItem(desktopTile.itemPath);
                                    }
                                }
                                const wpt = tileMouse.mapToItem(iconLayer, mouse.x, mouse.y);
                                pressWinX = wpt.x;
                                pressWinY = wpt.y;
                                dragArmed = true;
                            } else if (mouse.button === Qt.RightButton && typeof bridge !== "undefined" && !bridge.isSelected(desktopTile.itemPath)) {
                                bridge.selectItem(desktopTile.itemPath);
                            }
                        }
                        onPositionChanged: function(mouse) {
                            if (!dragArmed || !(pressedButtons & Qt.LeftButton)) return;
                            const wpt = tileMouse.mapToItem(iconLayer, mouse.x, mouse.y);
                            const dx = wpt.x - pressWinX;
                            const dy = wpt.y - pressWinY;
                            if (!dragMoved && Math.hypot(dx, dy) >= 8) {
                                // Use real Wayland QDrag on live sessions so dragging onto Files,
                                // browsers, or any other app delivers text/uri-list seamlessly.
                                if (typeof bridge !== "undefined" && bridge.platformSupportsSystemDrag()) {
                                    dragArmed = false;
                                    desktopWin.itemDragging = false;
                                    desktopWin.startItemDrag(desktopTile.itemPath, mouse.modifiers, desktopWin, pressWinX, pressWinY);
                                    return;
                                }
                                dragMoved = true;
                                desktopWin.itemDragging = true;
                                desktopWin.draggingPath = desktopTile.itemPath;
                            }
                            if (dragMoved) {
                                desktopWin.dragDeltaX = dx;
                                desktopWin.dragDeltaY = dy;
                            }
                        }
                        onReleased: function(mouse) {
                            if (dragMoved && typeof bridge !== "undefined") {
                                const wpt = tileMouse.mapToItem(iconLayer, mouse.x, mouse.y);
                                const dx = Math.round(desktopWin.dragDeltaX);
                                const dy = Math.round(desktopWin.dragDeltaY);
                                desktopWin.itemDragging = false;
                                desktopWin.draggingPath = "";
                                desktopWin.dragDeltaX = 0;
                                desktopWin.dragDeltaY = 0;
                                dragArmed = false;

                                // Dropping onto a folder moves items into that folder.
                                const target = desktopWin.hitTestIconAt(wpt.x, wpt.y);
                                if (target !== "" && target !== desktopTile.itemPath) {
                                    const details = bridge.getFileDetails(target);
                                    if (details && details.isDir === true) {
                                        const sources = bridge.isSelected(desktopTile.itemPath)
                                            ? bridge.selectedPaths.slice()
                                            : [desktopTile.itemPath];
                                        if (bridge.canDropPaths(sources, target, 0)) {
                                            bridge.performDropPaths(sources, target, 0);
                                            return;
                                        }
                                    }
                                }

                                if (bridge.isSelected(desktopTile.itemPath) && bridge.selectedCount > 1) {
                                    bridge.moveDesktopItems(bridge.selectedPaths.slice(), dx, dy);
                                } else {
                                    bridge.moveDesktopItem(desktopTile.itemPath,
                                                           Math.round(desktopTile.savedPos.x + dx),
                                                           Math.round(desktopTile.savedPos.y + dy));
                                }
                                return;
                            }
                            dragArmed = false;
                        }
                        onCanceled: {
                            dragArmed = false;
                            dragMoved = false;
                            desktopWin.itemDragging = false;
                            desktopWin.draggingPath = "";
                            desktopWin.dragDeltaX = 0;
                            desktopWin.dragDeltaY = 0;
                        }
                        onClicked: function(mouse) {
                            if (dragMoved) { dragMoved = false; return; }
                            desktopWin.contextMenuVisible = false;
                            if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                if (mouse.modifiers & Qt.ControlModifier) bridge.toggleSelectItem(desktopTile.itemPath);
                                else if (mouse.modifiers & Qt.ShiftModifier) bridge.selectRange(desktopTile.itemPath);
                                else if (wasMultiOnPress) bridge.selectItem(desktopTile.itemPath);
                            }
                            if (mouse.button === Qt.RightButton) {
                                var pt = tileMouse.mapToItem(desktopWin.contentItem, mouse.x, mouse.y);
                                desktopWin.contextMenuTarget = desktopTile.itemPath;
                                desktopWin.contextMenuIsDir = desktopTile.itemIsDir;
                                desktopWin.contextMenuIsBg = false;
                                desktopWin.contextMenuX = pt.x;
                                desktopWin.contextMenuY = pt.y;
                                desktopWin.contextMenuVisible = true;
                            }
                        }
                        onDoubleClicked: function(mouse) {
                            if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                                bridge.openItem(desktopTile.itemPath, desktopTile.itemIsDir);
                            }
                        }
                    }
                }
            }
        }

        // Active DnD pill
        Rectangle {
            visible: desktopWin.dndActionHint !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            z: 60
            radius: 8
            height: 28
            width: dtDndLbl.implicitWidth + 28
            color: desktopWin.dndDropAllowed ? desktopWin.menuBg : "#3D181C"
            border.color: desktopWin.dndDropAllowed ? desktopWin.accentColor : desktopWin.errorColor
            border.width: 1
            Text {
                id: dtDndLbl
                anchors.centerIn: parent
                text: desktopWin.dndActionHint
                color: desktopWin.dndDropAllowed ? desktopWin.textPrimary : "#FF8A80"
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.Medium
            }
        }
    }

    function buildContextMenuItems() {
        var list = [];
        const hasBridge = (typeof bridge !== "undefined");
        const sortCol = hasBridge ? bridge.sortColumn : "name";
        const sortAsc = hasBridge ? bridge.sortAscending : true;
        const selCount = hasBridge ? bridge.selectedCount : 0;
        const isMulti = !desktopWin.contextMenuIsBg && selCount > 1;

        if (desktopWin.contextMenuIsBg) {
            list.push({ id: "newFolder", label: "New Folder", icon: "actions/new-folder", shortcut: "Ctrl+Shift+N" });
            list.push({ id: "newFile", label: "New File", icon: "actions/new-file" });
            list.push({ separator: true });
            list.push({ id: "paste", label: "Paste", icon: "actions/paste", shortcut: "Ctrl+V", enabled: hasBridge && bridge.hasClipboard });
            list.push({ id: "undo", label: (hasBridge && bridge.canUndo && bridge.undoLabel !== "") ? ("Undo " + bridge.undoLabel) : "Undo", icon: "actions/undo", shortcut: "Ctrl+Z", enabled: hasBridge && bridge.canUndo });
            if (desktopWin.isPrimaryScreen) {
                list.push({ id: "selectAll", label: "Select All", shortcut: "Ctrl+A", enabled: hasBridge && bridge.itemCount > 0 });
            }
            list.push({ separator: true });
            if (desktopWin.isPrimaryScreen) {
                list.push({
                    id: "sort",
                    label: "Sort By",
                    icon: "sort",
                    submenu: [
                        { id: "sort:name", label: "Name" + (sortCol === "name" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "name" },
                        { id: "sort:modified", label: "Date Modified" + (sortCol === "modified" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "modified" },
                        { id: "sort:size", label: "Size" + (sortCol === "size" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "size" },
                        { id: "sort:kind", label: "Kind" + (sortCol === "kind" ? (sortAsc ? " ↑" : " ↓") : ""), checked: sortCol === "kind" }
                    ]
                });
                list.push({ id: "cleanUp", label: "Clean Up", icon: "view-grid" });
            }
            list.push({ id: "refresh", label: "Refresh", icon: "refresh", shortcut: "F5" });
            list.push({ separator: true });
            list.push({ id: "changeWallpaper", label: "Change Wallpaper...", icon: "actions/preview" });
            list.push({ id: "openFiles", label: "Open in File Manager", icon: "actions/new-window" });
            list.push({ id: "terminal", label: "Open Terminal Here", icon: "actions/terminal" });
            list.push({ separator: true });
            list.push({ id: "properties", label: "Get Info", icon: "actions/info", shortcut: "Alt+Enter" });
        } else {
            if (!isMulti) {
                list.push({ id: "open", label: desktopWin.contextMenuIsDir ? "Open in File Manager" : "Open", icon: "actions/open", shortcut: "Enter", bold: true });
                if (!desktopWin.contextMenuIsDir) {
                    if (hasBridge && bridge.isInstallablePackage(desktopWin.contextMenuTarget)) {
                        list.push({ id: "install", label: "Install", icon: "actions/open" });
                    }
                    list.push({ id: "openWith", label: "Open With...", icon: "actions/open-with" });
                }
                if (desktopWin.contextMenuIsDir) {
                    list.push({ id: "terminalTarget", label: "Open Terminal Here", icon: "actions/terminal" });
                }
                list.push({ separator: true });
            }
            list.push({ id: "cut", label: isMulti ? ("Cut (" + selCount + " items)") : "Cut", icon: "actions/cut", shortcut: "Ctrl+X" });
            list.push({ id: "copy", label: isMulti ? ("Copy (" + selCount + " items)") : "Copy", icon: "actions/copy", shortcut: "Ctrl+C" });
            list.push({ id: "duplicate", label: isMulti ? ("Duplicate (" + selCount + " items)") : "Duplicate", icon: "actions/duplicate", shortcut: "Ctrl+D" });
            list.push({ id: "copyPath", label: isMulti ? "Copy Paths" : "Copy Path", icon: "actions/copy-path" });
            list.push({ separator: true });
            if (!isMulti) {
                list.push({ id: "rename", label: "Rename", icon: "actions/rename", shortcut: "F2" });
            }
            list.push({ id: "trash", label: isMulti ? ("Move to Trash (" + selCount + ")") : "Move to Trash", icon: "actions/delete", shortcut: "Del", danger: true });
            list.push({ id: "permDelete", label: isMulti ? ("Delete Permanently (" + selCount + ")...") : "Delete Permanently...", icon: "actions/empty-trash", shortcut: "Shift+Del", danger: true });
            list.push({ separator: true });
            list.push({ id: "properties", label: isMulti ? ("Get Info (" + selCount + " items)") : "Get Info", icon: "actions/info", shortcut: "Alt+Enter" });
        }
        return list;
    }

    function handleContextMenuItem(itemId) {
        if (typeof bridge === "undefined") return;
        if (itemId.indexOf("sort:") === 0) {
            const col = itemId.slice(5);
            const asc = (bridge.sortColumn !== col) ? true : !bridge.sortAscending;
            bridge.sortDesktopBy(col, asc);
            return;
        }
        switch (itemId) {
        case "newFolder": desktopWin.createFolderInline(); break;
        case "newFile": if (bridge.createNewFile("New Document.txt") && bridge.selectedPath !== "") bridge.beginInlineRename(bridge.selectedPath); break;
        case "paste": bridge.pasteItem(""); break;
        case "undo": bridge.undoLastAction(); break;
        case "selectAll": bridge.selectAll(); break;
        case "cleanUp": bridge.cleanUpDesktop(); break;
        case "changeWallpaper": bridge.openSettingsAppearance(); break;
        case "openFiles": bridge.openNewWindow(bridge.currentPath); break;
        case "terminal": bridge.openInTerminal(bridge.currentPath); break;
        case "terminalTarget": bridge.openInTerminal(desktopWin.contextMenuTarget); break;
        case "refresh": bridge.refresh(); break;
        case "open": bridge.openItem(desktopWin.contextMenuTarget, desktopWin.contextMenuIsDir); break;
        case "install": bridge.openAppInstaller(desktopWin.contextMenuTarget); break;
        case "openWith": desktopWin.openOpenWithDialog(desktopWin.contextMenuTarget); break;
        case "cut": bridge.cutSelected(); break;
        case "copy": bridge.copySelected(); break;
        case "duplicate": bridge.duplicateSelected(); break;
        case "copyPath": bridge.copyPath(desktopWin.contextMenuTarget); break;
        case "rename": bridge.beginInlineRename(desktopWin.contextMenuTarget); break;
        case "trash": bridge.deleteSelected(false); break;
        case "permDelete": desktopWin.requestPermanentDeleteSelected(); break;
        case "properties": desktopWin.openProperties(desktopWin.contextMenuIsBg ? bridge.currentPath : desktopWin.contextMenuTarget); break;
        }
    }

    // ── In-window fallback Context Menu (used when no LayerOverlay host exists, e.g. offscreen tests) ──
    TinexusContextMenu {
        id: sharedMenu
        visible: !desktopWin.overlayMenuMode
        menuOpen: !desktopWin.overlayMenuMode && desktopWin.contextMenuVisible
        anchorX: desktopWin.contextMenuX
        anchorY: desktopWin.contextMenuY
        darkMode: desktopWin.isDark
        accentColor: desktopWin.accentColor
        accentBtnText: desktopWin.accentBtnText
        compositorBlurActive: false
        iconDelegate: Component {
            TinexusVectorIcon {
                property string iconName: ""
                property color iconColor: desktopWin.textSecondary
                property real iconSize: 14
                name: iconName
                size: iconSize
                color: iconColor
            }
        }
        onCloseRequested: desktopWin.contextMenuVisible = false
        items: (!desktopWin.overlayMenuMode && desktopWin.contextMenuVisible) ? desktopWin.buildContextMenuItems() : []
        onItemTriggered: function(itemId) {
            desktopWin.handleContextMenuItem(itemId);
        }
    }

    // ── Styled New Folder Modal (with inline validation) ─────────────────
    BaseModal {
        id: desktopNewFolderModal
        open: desktopWin.newFolderModalVisible
        darkMode: desktopWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: 340
        cardHeight: newFolderCol.implicitHeight + 32
        cardRadius: 12
        cardColor: desktopWin.modalBg
        cardBorderColor: desktopWin.borderSubtle
        scrimOpacity: 0.52
        initialFocusItem: newFolderInput
        onCloseRequested: desktopWin.newFolderModalVisible = false
        onOpened: newFolderInput.selectAll()

        ColumnLayout {
            id: newFolderCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Text { text: "New Folder"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 14; font.bold: true }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                radius: 8
                color: desktopWin.inputBg
                border.color: desktopWin.newFolderValidationError !== "" ? desktopWin.errorColor : desktopWin.accentColor
                border.width: 1.5
                TextInput {
                    id: newFolderInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: desktopWin.textPrimary
                    selectionColor: desktopWin.accentColor
                    selectedTextColor: desktopWin.accentBtnText
                    font.family: "Inter"
                    font.pixelSize: 13
                    onTextChanged: desktopWin.newFolderValidationError = desktopWin.validateFolderName(text)
                    Keys.onReturnPressed: {
                        const err = desktopWin.validateFolderName(text);
                        if (err !== "") { desktopWin.newFolderValidationError = err; return; }
                        if (typeof bridge !== "undefined" && bridge.createNewFolder(text)) {
                            desktopWin.newFolderModalVisible = false;
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: desktopWin.newFolderValidationError !== ""
                text: desktopWin.newFolderValidationError
                color: desktopWin.errorColor
                font.family: "Inter"
                font.pixelSize: 11
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }

                Rectangle {
                    Layout.preferredWidth: 78; Layout.preferredHeight: 30; radius: 7
                    color: nfCancelMouse.containsMouse ? desktopWin.hoverBg : "transparent"
                    border.color: desktopWin.borderSubtle; border.width: 1
                    Text { anchors.centerIn: parent; text: "Cancel"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12 }
                    MouseArea { id: nfCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: desktopWin.newFolderModalVisible = false }
                }
                Rectangle {
                    readonly property bool valid: desktopWin.validateFolderName(newFolderInput.text) === ""
                    Layout.preferredWidth: 78; Layout.preferredHeight: 30; radius: 7
                    color: valid ? desktopWin.accentColor : desktopWin.hoverBg
                    opacity: valid ? 1.0 : 0.45
                    Text { anchors.centerIn: parent; text: "Create"; color: parent.valid ? desktopWin.accentBtnText : desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea {
                        anchors.fill: parent
                        enabled: parent.valid
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (typeof bridge !== "undefined" && bridge.createNewFolder(newFolderInput.text)) {
                                desktopWin.newFolderModalVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Destructive Permanent Delete Modal (lists exact filenames) ───────
    BaseModal {
        id: desktopConfirmDestroyModal
        open: desktopWin.confirmDestroyVisible
        darkMode: desktopWin.isDark
        closeOnBackdropClick: false
        closeOnEscape: true
        cardWidth: 388
        cardHeight: Math.min(360, destroyCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: desktopWin.modalBg
        cardBorderColor: desktopWin.borderSubtle
        scrimOpacity: 0.58
        initialFocusItem: destroyKeyScope
        onCloseRequested: desktopWin.confirmDestroyVisible = false

        property int focusedBtn: 0 // 0 = Cancel (safe default), 1 = Delete Permanently

        onOpenChanged: {
            if (open) {
                focusedBtn = 0;
                Qt.callLater(function() {
                    if (desktopConfirmDestroyModal.open) destroyKeyScope.forceActiveFocus();
                });
            }
        }

        FocusScope {
            id: destroyKeyScope
            anchors.fill: parent
            focus: desktopConfirmDestroyModal.open

            Keys.onPressed: function(event) {
                if (!desktopConfirmDestroyModal.open) return;
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right ||
                    event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                    desktopConfirmDestroyModal.focusedBtn = desktopConfirmDestroyModal.focusedBtn === 0 ? 1 : 0;
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                    if (desktopConfirmDestroyModal.focusedBtn === 1) {
                        const snapshot = desktopWin.confirmDestroyPaths.slice();
                        desktopWin.confirmDestroyVisible = false;
                        if (typeof bridge !== "undefined" && snapshot.length > 0) {
                            bridge.deletePathsPermanently(snapshot, true);
                        }
                    } else {
                        desktopWin.confirmDestroyVisible = false;
                    }
                    event.accepted = true;
                    return;
                }
            }

            ColumnLayout {
                id: destroyCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                        Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 12
                        color: Qt.rgba(desktopWin.errorColor.r, desktopWin.errorColor.g, desktopWin.errorColor.b, 0.16)
                        Text { anchors.centerIn: parent; text: "!"; color: desktopWin.errorColor; font.pixelSize: 14; font.bold: true }
                    }
                    Text {
                        text: desktopWin.confirmDestroyPaths.length === 1
                              ? "Delete Item Permanently?"
                              : ("Delete " + desktopWin.confirmDestroyPaths.length + " Items Permanently?")
                        color: desktopWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.bold: true
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: "These items will be removed immediately and cannot be recovered from Trash:"
                    color: desktopWin.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(140, Math.max(36, desktopWin.confirmDestroyPaths.length * 22 + 12))
                    radius: 8
                    color: desktopWin.inputBg
                    border.color: desktopWin.borderSubtle
                    border.width: 1
                    clip: true

                    ListView {
                        anchors.fill: parent
                        anchors.margins: 6
                        model: desktopWin.confirmDestroyPaths
                        spacing: 2
                        clip: true
                        delegate: Text {
                            required property string modelData
                            width: ListView.view.width
                            height: 20
                            verticalAlignment: Text.AlignVCenter
                            text: "• " + modelData.split("/").pop()
                            textFormat: Text.PlainText
                            color: desktopWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        Layout.preferredWidth: 82; Layout.preferredHeight: 30; radius: 7
                        color: (delCancelMouse.containsMouse || desktopConfirmDestroyModal.focusedBtn === 0)
                               ? desktopWin.hoverBg : "transparent"
                        border.color: desktopConfirmDestroyModal.focusedBtn === 0
                                      ? desktopWin.accentColor : desktopWin.borderSubtle
                        border.width: desktopConfirmDestroyModal.focusedBtn === 0 ? 2 : 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12; font.weight: desktopConfirmDestroyModal.focusedBtn === 0 ? Font.Medium : Font.Normal }
                        MouseArea {
                            id: delCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onEntered: desktopConfirmDestroyModal.focusedBtn = 0
                            onClicked: desktopWin.confirmDestroyVisible = false
                        }
                    }
                    Rectangle {
                        Layout.preferredWidth: 146; Layout.preferredHeight: 30; radius: 7
                        color: delConfirmMouse.pressed ? Qt.darker(desktopWin.errorColor, 1.15) : desktopWin.errorColor
                        border.color: desktopConfirmDestroyModal.focusedBtn === 1 ? "#FFFFFF" : "transparent"
                        border.width: desktopConfirmDestroyModal.focusedBtn === 1 ? 2 : 0
                        Text { anchors.centerIn: parent; text: "Delete Permanently"; color: "#FFFFFF"; font.family: "Inter"; font.pixelSize: 12; font.weight: Font.DemiBold }
                        MouseArea {
                            id: delConfirmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: desktopConfirmDestroyModal.focusedBtn = 1
                            onClicked: {
                                const snapshot = desktopWin.confirmDestroyPaths.slice();
                                desktopWin.confirmDestroyVisible = false;
                                if (typeof bridge !== "undefined" && snapshot.length > 0) {
                                    bridge.deletePathsPermanently(snapshot, true);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Styled Get Info Modal (single & multi-select summary) ────────────
    BaseModal {
        id: desktopPropertiesModal
        open: desktopWin.propertiesVisible && (desktopWin.propertiesDetails !== null || desktopWin.propertiesMultiSummary !== null)
        darkMode: desktopWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: 368
        cardHeight: Math.min(420, propsCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: desktopWin.modalBg
        cardBorderColor: desktopWin.borderSubtle
        scrimOpacity: 0.52
        onCloseRequested: desktopWin.propertiesVisible = false

        ColumnLayout {
            id: propsCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                FileVectorIcon {
                    visible: !desktopWin.propertiesIsMulti && desktopWin.propertiesDetails !== null
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    iconKind: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.iconKind || "file") : "file"
                    iconName: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.iconName || "") : ""
                    filePath: desktopWin.propertiesTarget
                    isDir: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.isDir === true) : false
                    iconSize: 40
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        text: desktopWin.propertiesIsMulti
                              ? (desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.name : "Multiple Items")
                              : (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.name || "Get Info") : "Get Info")
                        textFormat: Text.PlainText
                        color: desktopWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideMiddle
                    }
                    Text {
                        text: desktopWin.propertiesIsMulti
                              ? (desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.kind : "")
                              : (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.kind || "") : "")
                        color: desktopWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: desktopWin.borderSubtle }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 12
                rowSpacing: 5

                Text { text: "Size"; color: desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12 }
                Text {
                    Layout.fillWidth: true
                    text: desktopWin.propertiesIsMulti
                          ? (desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.sizeStr : "")
                          : (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.sizeStr || "") : "")
                    color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12; elide: Text.ElideRight
                }
                Text { visible: !desktopWin.propertiesIsMulti; text: "Modified"; color: desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12 }
                Text {
                    visible: !desktopWin.propertiesIsMulti
                    Layout.fillWidth: true
                    text: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.modified || "") : ""
                    color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12; elide: Text.ElideRight
                }
                Text { visible: !desktopWin.propertiesIsMulti; text: "Permissions"; color: desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12 }
                Text {
                    visible: !desktopWin.propertiesIsMulti
                    Layout.fillWidth: true
                    text: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.permissions || "--") : "--"
                    color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12; elide: Text.ElideRight
                }
                Text { text: "Location"; color: desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12 }
                Text {
                    Layout.fillWidth: true
                    text: desktopWin.propertiesIsMulti
                          ? (desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.location : "")
                          : desktopWin.propertiesTarget
                    textFormat: Text.PlainText
                    color: desktopWin.textSecondary; font.family: "Inter"; font.pixelSize: 11; elide: Text.ElideMiddle
                }
            }

            Rectangle {
                visible: desktopWin.propertiesIsMulti && desktopWin.propertiesMultiSummary !== null
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(110, Math.max(32, (desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.names.length : 0) * 20 + 10))
                radius: 8
                color: desktopWin.inputBg
                border.color: desktopWin.borderSubtle
                border.width: 1
                clip: true

                ListView {
                    anchors.fill: parent
                    anchors.margins: 5
                    model: desktopWin.propertiesMultiSummary ? desktopWin.propertiesMultiSummary.names : []
                    delegate: Text {
                        required property string modelData
                        width: ListView.view.width
                        height: 20
                        text: "• " + modelData
                        textFormat: Text.PlainText
                        color: desktopWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Rectangle {
                    id: propsCloseBtn
                    Layout.preferredWidth: 78; Layout.preferredHeight: 30; radius: 7
                    color: propsCloseMouse.containsMouse ? desktopWin.hoverBg : "transparent"
                    border.color: activeFocus ? desktopWin.accentColor : desktopWin.borderSubtle; border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: desktopWin.propertiesVisible = false
                    Keys.onEnterPressed: desktopWin.propertiesVisible = false
                    Keys.onSpacePressed: desktopWin.propertiesVisible = false
                    Text { anchors.centerIn: parent; text: "Close"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12 }
                    MouseArea { id: propsCloseMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: desktopWin.propertiesVisible = false }
                }
            }
        }
    }

    // ── Styled Open With Modal ───────────────────────────────────────────
    BaseModal {
        id: desktopOpenWithModal
        open: desktopWin.openWithDialogVisible
        darkMode: desktopWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: 380
        cardHeight: Math.min(440, owCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: desktopWin.modalBg
        cardBorderColor: desktopWin.borderSubtle
        scrimOpacity: 0.56
        initialFocusItem: owList
        onCloseRequested: desktopWin.openWithDialogVisible = false

        ColumnLayout {
            id: owCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { text: "Open With Application"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 14; font.bold: true }
                Text {
                    Layout.fillWidth: true
                    text: desktopWin.openWithTarget.split("/").pop() + (desktopWin.openWithMime !== "" ? ("  (" + desktopWin.openWithMime + ")") : "")
                    textFormat: Text.PlainText
                    color: desktopWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: desktopWin.borderSubtle }

            ListView {
                id: owList
                Layout.fillWidth: true
                Layout.preferredHeight: 210
                clip: true
                spacing: 4
                activeFocusOnTab: true
                model: desktopWin.openWithShowAll
                       ? desktopWin.openWithRecommended.concat(desktopWin.openWithAllApps)
                       : desktopWin.openWithRecommended
                Keys.onUpPressed: {
                    if (count <= 0) return;
                    currentIndex = Math.max(0, currentIndex - 1);
                    var it = model[currentIndex];
                    if (it) {
                        desktopWin.openWithSelectedExec = it.exec || "";
                        desktopWin.openWithSelectedDesktop = it.desktopFile || "";
                    }
                }
                Keys.onDownPressed: {
                    if (count <= 0) return;
                    currentIndex = Math.min(count - 1, currentIndex + 1);
                    var it = model[currentIndex];
                    if (it) {
                        desktopWin.openWithSelectedExec = it.exec || "";
                        desktopWin.openWithSelectedDesktop = it.desktopFile || "";
                    }
                }
                Keys.onReturnPressed: desktopOwOpenBtn.triggerDesktopOpen()
                Keys.onEnterPressed: desktopOwOpenBtn.triggerDesktopOpen()

                delegate: Rectangle {
                    required property var modelData
                    width: owList.width
                    height: 36
                    radius: 7
                    readonly property bool isChosen: desktopWin.openWithSelectedExec === modelData.exec &&
                                                     desktopWin.openWithSelectedDesktop === modelData.desktopFile
                    color: isChosen ? desktopWin.accentColor : (owRowMouse.containsMouse ? desktopWin.hoverBg : "transparent")

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: modelData.name || "Application"
                            textFormat: Text.PlainText
                            color: isChosen ? desktopWin.accentBtnText : desktopWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: modelData.isDefault ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: modelData.isDefault === true
                            width: owDefTxt.implicitWidth + 10
                            height: 18
                            radius: 4
                            color: isChosen ? Qt.rgba(desktopWin.accentBtnText.r, desktopWin.accentBtnText.g, desktopWin.accentBtnText.b, 0.20)
                                            : Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.16)
                            Text { id: owDefTxt; anchors.centerIn: parent; text: "Default"; color: isChosen ? desktopWin.accentBtnText : desktopWin.accentColor; font.pixelSize: 10; font.weight: Font.Medium }
                        }
                    }

                    MouseArea {
                        id: owRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            desktopWin.openWithSelectedExec = modelData.exec || "";
                            desktopWin.openWithSelectedDesktop = modelData.desktopFile || "";
                        }
                        onDoubleClicked: {
                            if (typeof bridge !== "undefined" && (modelData.exec || "") !== "") {
                                bridge.openWithApp(desktopWin.openWithTarget, modelData.exec, modelData.desktopFile || "", desktopWin.openWithSetDefault);
                                desktopWin.openWithDialogVisible = false;
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Text {
                    visible: desktopWin.openWithRecommended.length > 0
                    text: desktopWin.openWithShowAll ? "Show Recommended Only" : ("Show All Applications (" + desktopWin.openWithAllApps.length + ")")
                    color: desktopWin.accentColor
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            desktopWin.openWithShowAll = !desktopWin.openWithShowAll;
                            if (!desktopWin.openWithShowAll) {
                                var found = false;
                                for (var ri = 0; ri < desktopWin.openWithRecommended.length; ++ri) {
                                    var rec = desktopWin.openWithRecommended[ri];
                                    if (rec && rec.exec === desktopWin.openWithSelectedExec &&
                                        (rec.desktopFile || "") === desktopWin.openWithSelectedDesktop) {
                                        found = true;
                                        break;
                                    }
                                }
                                if (!found) {
                                    if (desktopWin.openWithRecommended.length > 0) {
                                        desktopWin.openWithSelectedExec = desktopWin.openWithRecommended[0].exec || "";
                                        desktopWin.openWithSelectedDesktop = desktopWin.openWithRecommended[0].desktopFile || "";
                                    } else {
                                        desktopWin.openWithSelectedExec = "";
                                        desktopWin.openWithSelectedDesktop = "";
                                    }
                                }
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Rectangle {
                    Layout.preferredWidth: owAlwaysRow.implicitWidth + 8
                    Layout.preferredHeight: 22
                    radius: 4
                    color: "transparent"
                    activeFocusOnTab: true
                    border.color: activeFocus ? desktopWin.accentColor : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Keys.onReturnPressed: desktopWin.openWithSetDefault = !desktopWin.openWithSetDefault
                    Keys.onEnterPressed: desktopWin.openWithSetDefault = !desktopWin.openWithSetDefault
                    Keys.onSpacePressed: desktopWin.openWithSetDefault = !desktopWin.openWithSetDefault

                    Row {
                        id: owAlwaysRow
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            width: 14; height: 14; radius: 3
                            anchors.verticalCenter: parent.verticalCenter
                            color: desktopWin.openWithSetDefault ? desktopWin.accentColor : "transparent"
                            border.color: desktopWin.openWithSetDefault ? desktopWin.accentColor : desktopWin.textMuted
                            border.width: 1.5
                            TinexusVectorIcon { visible: desktopWin.openWithSetDefault; anchors.centerIn: parent; name: "check"; size: 9; color: desktopWin.accentBtnText }
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "Always use"; color: desktopWin.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: desktopWin.openWithSetDefault = !desktopWin.openWithSetDefault }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                Rectangle {
                    Layout.preferredWidth: 78; Layout.preferredHeight: 30; radius: 7
                    color: owCancelMouse.containsMouse ? desktopWin.hoverBg : "transparent"
                    border.color: activeFocus ? desktopWin.accentColor : desktopWin.borderSubtle; border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: desktopWin.openWithDialogVisible = false
                    Keys.onEnterPressed: desktopWin.openWithDialogVisible = false
                    Keys.onSpacePressed: desktopWin.openWithDialogVisible = false
                    Text { anchors.centerIn: parent; text: "Cancel"; color: desktopWin.textPrimary; font.family: "Inter"; font.pixelSize: 12 }
                    MouseArea { id: owCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: desktopWin.openWithDialogVisible = false }
                }
                Rectangle {
                    id: desktopOwOpenBtn
                    Layout.preferredWidth: 78; Layout.preferredHeight: 30; radius: 7
                    color: desktopWin.openWithSelectedExec !== "" ? desktopWin.accentColor : desktopWin.hoverBg
                    border.color: activeFocus ? desktopWin.accentBtnText : "transparent"; border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: desktopOwOpenBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 9
                        color: "transparent"; border.color: desktopWin.accentColor; border.width: 2
                    }
                    activeFocusOnTab: true
                    function triggerDesktopOpen() {
                        if (desktopWin.openWithSelectedExec === "") return;
                        if (typeof bridge !== "undefined") {
                            bridge.openWithApp(desktopWin.openWithTarget,
                                               desktopWin.openWithSelectedExec,
                                               desktopWin.openWithSelectedDesktop,
                                               desktopWin.openWithSetDefault);
                        }
                        desktopWin.openWithDialogVisible = false;
                    }
                    Keys.onReturnPressed: triggerDesktopOpen()
                    Keys.onEnterPressed: triggerDesktopOpen()
                    Keys.onSpacePressed: triggerDesktopOpen()
                    Text { anchors.centerIn: parent; text: "Open"; color: desktopWin.openWithSelectedExec !== "" ? desktopWin.accentBtnText : desktopWin.textMuted; font.family: "Inter"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea {
                        anchors.fill: parent
                        enabled: desktopWin.openWithSelectedExec !== ""
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: desktopOwOpenBtn.triggerDesktopOpen()
                    }
                }
            }
        }
    }
}
