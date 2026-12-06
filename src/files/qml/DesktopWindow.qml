// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DesktopWindow.qml — LayerBottom ~/Desktop Icons, Selection, Context Menu & DnD
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: desktopWin
    width: Screen.width > 0 ? Screen.width : 1280
    height: Screen.height > 0 ? Screen.height : 720
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Tinexus Desktop"

    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color menuBg: pal.bgCard
    readonly property color modalBg: pal.bgCard
    readonly property color inputBg: isDark ? Qt.rgba(0, 0, 0, 0.72) : Qt.rgba(1, 1, 1, 0.90)
    readonly property color textPrimary: pal.textPrimary
    readonly property color textSecondary: pal.textSecondary
    readonly property color textMuted: pal.textDisabled
    readonly property color borderSubtle: pal.borderHairline
    readonly property color hoverBg: pal.hoverFill
    readonly property color pressBg: pal.pressedFill
    readonly property color selectedBg: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.32)
    readonly property color errorColor: pal.error

    // Shared properties expected by FolderDropTarget & InlineRenameField
    property string dndHoverTarget: ""
    property string dndActionHint: ""
    property bool dndDropAllowed: false
    property int dndAutoScrollDir: 0
    property bool contextMenuVisible: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property string contextMenuTarget: ""
    property bool contextMenuIsDir: false
    property bool contextMenuIsBg: true
    property bool confirmDestroyVisible: false
    property var confirmDestroyPaths: []
    property bool newFolderModalVisible: false
    property bool propertiesVisible: false
    property string propertiesTarget: ""
    property var propertiesDetails: null

    readonly property bool isInputFocused: (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "") ||
                                           newFolderInput.activeFocus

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
        // Desktop grid fits on screen without vertical overflow scroll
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
        bridge.beginExternalDrag(dragPaths, modifiers, sourceObj);
        desktopWin.clearDndHover();
    }

    function requestPermanentDeleteSelected() {
        if (typeof bridge === "undefined" || bridge.selectedCount <= 0) return;
        confirmDestroyPaths = bridge.selectedPaths.slice();
        confirmDestroyVisible = true;
    }

    function openProperties(targetPath) {
        var p = targetPath || (typeof bridge !== "undefined" ? bridge.selectedPath : "");
        if (!p || p === "" || typeof bridge === "undefined") return;
        propertiesTarget = p;
        propertiesDetails = bridge.getFileDetails(p);
        propertiesVisible = true;
    }

    Shortcut {
        sequence: "Escape"
        enabled: desktopWin.contextMenuVisible || desktopWin.confirmDestroyVisible || desktopWin.newFolderModalVisible || desktopWin.propertiesVisible || (typeof bridge !== "undefined" && (bridge.inlineRenamePath !== "" || bridge.selectedCount > 0))
        onActivated: {
            if (typeof bridge !== "undefined" && bridge.inlineRenamePath !== "") {
                bridge.cancelInlineRename();
                return;
            }
            if (desktopWin.contextMenuVisible) { desktopWin.contextMenuVisible = false; return; }
            if (desktopWin.confirmDestroyVisible) { desktopWin.confirmDestroyVisible = false; return; }
            if (desktopWin.newFolderModalVisible) { desktopWin.newFolderModalVisible = false; return; }
            if (desktopWin.propertiesVisible) { desktopWin.propertiesVisible = false; return; }
            if (typeof bridge !== "undefined") bridge.clearSelection();
        }
    }
    Shortcut { sequence: "Ctrl+A"; enabled: !desktopWin.isInputFocused; onActivated: if (typeof bridge !== "undefined") bridge.selectAll() }
    Shortcut { sequence: "Ctrl+C"; enabled: !desktopWin.isInputFocused; onActivated: if (typeof bridge !== "undefined") bridge.copySelected() }
    Shortcut { sequence: "Ctrl+X"; enabled: !desktopWin.isInputFocused; onActivated: if (typeof bridge !== "undefined") bridge.cutSelected() }
    Shortcut { sequence: "Ctrl+V"; enabled: !desktopWin.isInputFocused; onActivated: if (typeof bridge !== "undefined") bridge.pasteItem("") }
    Shortcut { sequence: "Ctrl+Z"; enabled: !desktopWin.isInputFocused && typeof bridge !== "undefined" && bridge.canUndo; onActivated: bridge.undoLastAction() }
    Shortcut { sequence: "Ctrl+D"; enabled: !desktopWin.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount > 0; onActivated: bridge.duplicateSelected() }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: !desktopWin.isInputFocused; onActivated: { newFolderInput.text = "New Folder"; desktopWin.newFolderModalVisible = true; newFolderInput.forceActiveFocus(); newFolderInput.selectAll(); } }
    Shortcut { sequence: "F2"; enabled: !desktopWin.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount === 1; onActivated: bridge.beginInlineRename(bridge.selectedPath) }
    Shortcut { sequence: "F5"; enabled: !desktopWin.isInputFocused; onActivated: if (typeof bridge !== "undefined") bridge.refresh() }
    Shortcut { sequence: "Delete"; enabled: !desktopWin.isInputFocused && !desktopWin.confirmDestroyVisible; onActivated: if (typeof bridge !== "undefined") bridge.deleteSelected(false) }
    Shortcut { sequence: "Shift+Delete"; enabled: !desktopWin.isInputFocused && !desktopWin.confirmDestroyVisible; onActivated: desktopWin.requestPermanentDeleteSelected() }
    Shortcut {
        sequence: "Return"
        enabled: !desktopWin.isInputFocused && typeof bridge !== "undefined" && bridge.selectedCount === 1
        onActivated: {
            var details = bridge.selectedItemDetails;
            bridge.openItem(bridge.selectedPath, details.isDir === true);
        }
    }

    Item {
        id: desktopCanvas
        anchors.fill: parent
        anchors.topMargin: 44
        anchors.bottomMargin: 84
        anchors.leftMargin: 18
        anchors.rightMargin: 18
        focus: true

        // Operation error pill (top center)
        Rectangle {
            visible: typeof bridge !== "undefined" && bridge.operationError !== ""
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            z: 50
            radius: 9
            height: 30
            width: Math.min(parent.width - 40, errText.implicitWidth + 44)
            color: "#3D181C"
            border.color: desktopWin.errorColor
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 8
                Text {
                    id: errText
                    Layout.fillWidth: true
                    text: typeof bridge !== "undefined" ? bridge.operationError : ""
                    color: "#FF8A80"
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                MouseArea {
                    width: 20; height: 20
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (typeof bridge !== "undefined") bridge.clearOperationError()
                    Text { anchors.centerIn: parent; text: "×"; color: "#FFFFFF"; font.pixelSize: 14 }
                }
            }
        }

        // Background DropArea for dropping items from File Manager -> ~/Desktop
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
                if (typeof bridge !== "undefined" && paths && paths.length > 0 &&
                    bridge.performDropPaths(paths, bridge.currentPath, -1)) {
                    drop.acceptProposedAction();
                }
            }
        }

        // Marquee rubber-band on empty desktop
        Rectangle {
            id: rubberBand
            visible: false
            z: 30
            color: Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.22)
            border.color: desktopWin.accentColor
            border.width: 1.5
            radius: 4
            property real startX: 0
            property real startY: 0
        }

        property var baseDragSelection: []

        function computeRubberBandSelection() {
            if (typeof bridge === "undefined" || !bridge.fileModel) return;
            var count = bridge.fileModel.count;
            var rows = Math.max(1, Math.floor(desktopGrid.height / 98));
            var hits = [];
            for (var i = 0; i < count; ++i) {
                var col = Math.floor(i / rows);
                var row = i % rows;
                var ix = col * 98;
                var iy = row * 98;
                if (!(rubberBand.x > ix + 90 || rubberBand.x + rubberBand.width < ix ||
                      rubberBand.y > iy + 90 || rubberBand.y + rubberBand.height < iy)) {
                    hits.push(bridge.entryPathAt(i));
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
                if (mouse.button === Qt.LeftButton) {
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
                } else if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined" &&
                           !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                    bridge.clearSelection();
                }
            }
        }

        GridView {
            id: desktopGrid
            anchors.fill: parent
            z: 4
            flow: GridView.FlowTopToBottom
            cellWidth: 98
            cellHeight: 98
            keyNavigationEnabled: false
            interactive: false
            model: typeof bridge !== "undefined" ? bridge.fileModel : null

            delegate: Rectangle {
                id: desktopTile
                width: 90
                height: 90
                radius: 10
                readonly property bool isSelected: typeof bridge !== "undefined" && (void(bridge.selectedPaths), bridge.isSelected(model.path))
                color: tileDrop.activeDragHover
                       ? (tileDrop.dropAllowed ? desktopWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.22))
                       : (isSelected ? desktopWin.selectedBg : (tileMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"))
                border.color: tileDrop.activeDragHover
                              ? (tileDrop.dropAllowed ? desktopWin.accentColor : "#FF453A")
                              : (isSelected ? desktopWin.accentColor : "transparent")
                border.width: (tileDrop.activeDragHover || isSelected) ? 1.5 : 0

                FolderDropTarget {
                    id: tileDrop
                    anchors.fill: parent
                    z: 4
                    enabled: model.isDir === true
                    appWin: desktopWin
                    targetPath: model.path || ""
                    enableSpringLoad: false
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 5
                    width: 82

                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 46
                        height: 46

                        FileVectorIcon {
                            anchors.centerIn: parent
                            iconKind: model.iconKind
                            iconName: model.iconName ? model.iconName : ""
                            filePath: model.path ? model.path : ""
                            isDir: model.isDir
                            isSymLink: model.isSymLink === true
                            iconSize: 46
                        }
                    }

                    Item {
                        width: 82
                        height: 28

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width, tileText.paintedWidth + 10)
                            height: Math.min(parent.height, tileText.paintedHeight + 4)
                            radius: 5
                            visible: !tileRename.visible && tileText.text !== ""
                            color: isSelected ? Qt.rgba(desktopWin.accentColor.r, desktopWin.accentColor.g, desktopWin.accentColor.b, 0.72) : Qt.rgba(0, 0, 0, 0.36)
                        }

                        Text {
                            id: tileText
                            anchors.fill: parent
                            visible: !tileRename.visible
                            text: model.name || ""
                            color: "#FFFFFF"
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: isSelected ? Font.Medium : Font.Normal
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignTop
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideMiddle
                        }

                        InlineRenameField {
                            id: tileRename
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            height: 22
                            appWin: desktopWin
                            focusReturnTarget: desktopCanvas
                            viewActive: true
                            itemPath: model.path || ""
                            itemName: model.name || ""
                            isDir: model.isDir === true
                            horizontalAlign: Text.AlignHCenter
                        }
                    }
                }

                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    z: 5
                    hoverEnabled: true
                    preventStealing: true
                    enabled: !(typeof bridge !== "undefined" && bridge.inlineRenamePath === model.path)
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.ArrowCursor
                    property real pressX: 0
                    property real pressY: 0
                    property bool dragArmed: false
                    property bool wasMultiOnPress: false

                    onPressed: function(mouse) {
                        desktopCanvas.forceActiveFocus();
                        desktopWin.contextMenuVisible = false;
                        wasMultiOnPress = false;
                        if (mouse.button === Qt.LeftButton) {
                            if (typeof bridge !== "undefined" && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                                if (bridge.isSelected(model.path) && bridge.selectedCount > 1) {
                                    wasMultiOnPress = true;
                                } else {
                                    bridge.selectItem(model.path);
                                }
                            } else if (typeof bridge !== "undefined" && (mouse.modifiers & Qt.ShiftModifier)) {
                                bridge.selectRange(model.path);
                            }
                            pressX = mouse.x;
                            pressY = mouse.y;
                            dragArmed = true;
                        } else if (mouse.button === Qt.RightButton && typeof bridge !== "undefined" && !bridge.isSelected(model.path)) {
                            bridge.selectItem(model.path);
                        }
                    }
                    onPositionChanged: function(mouse) {
                        if (dragArmed && (pressedButtons & Qt.LeftButton)) {
                            if (Math.hypot(mouse.x - pressX, mouse.y - pressY) >= 8) {
                                dragArmed = false;
                                desktopWin.startItemDrag(model.path, mouse.modifiers, tileMouse);
                            }
                        }
                    }
                    onReleased: dragArmed = false
                    onCanceled: dragArmed = false
                    onClicked: function(mouse) {
                        desktopWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (mouse.modifiers & Qt.ControlModifier) bridge.toggleSelectItem(model.path);
                            else if (mouse.modifiers & Qt.ShiftModifier) bridge.selectRange(model.path);
                            else if (wasMultiOnPress) bridge.selectItem(model.path);
                        }
                        if (mouse.button === Qt.RightButton) {
                            var pt = tileMouse.mapToItem(desktopWin.contentItem, mouse.x, mouse.y);
                            desktopWin.contextMenuTarget = model.path;
                            desktopWin.contextMenuIsDir = model.isDir;
                            desktopWin.contextMenuIsBg = false;
                            desktopWin.contextMenuX = pt.x;
                            desktopWin.contextMenuY = pt.y;
                            desktopWin.contextMenuVisible = true;
                        }
                    }
                    onDoubleClicked: function(mouse) {
                        if (mouse.button === Qt.LeftButton && typeof bridge !== "undefined") {
                            bridge.openItem(model.path, model.isDir);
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
            height: 26
            width: dtDndLbl.implicitWidth + 24
            color: desktopWin.dndDropAllowed ? desktopWin.menuBg : "#3D181C"
            border.color: desktopWin.dndDropAllowed ? desktopWin.accentColor : desktopWin.errorColor
            border.width: 1
            Text {
                id: dtDndLbl
                anchors.centerIn: parent
                text: desktopWin.dndActionHint
                color: desktopWin.dndDropAllowed ? desktopWin.textPrimary : "#FF8A80"
                font.pixelSize: 11
                font.weight: Font.Medium
            }
        }
    }

    // Desktop Context Menu overlay
    MouseArea {
        anchors.fill: parent
        z: 99
        visible: desktopWin.contextMenuVisible
        acceptedButtons: Qt.AllButtons
        onPressed: desktopWin.contextMenuVisible = false
    }

    Rectangle {
        id: desktopContextMenu
        visible: desktopWin.contextMenuVisible
        z: 100
        width: 216
        height: ctxCol.implicitHeight + 12
        x: Math.max(8, Math.min(desktopWin.width - width - 8, desktopWin.contextMenuX))
        y: Math.max(8, Math.min(desktopWin.height - height - 8, desktopWin.contextMenuY))
        radius: 10
        color: desktopWin.menuBg
        border.color: desktopWin.borderSubtle
        border.width: 1

        readonly property var menuItems: {
            var list = [];
            if (desktopWin.contextMenuIsBg) {
                list.push({ id: "newFolder", label: "New Folder" });
                list.push({ id: "newFile", label: "New File" });
                list.push({ id: "paste", label: "Paste", disabled: typeof bridge === "undefined" || !bridge.hasClipboard });
                list.push({ id: "undo", label: (typeof bridge !== "undefined" && bridge.canUndo) ? ("Undo " + bridge.undoLabel) : "Undo", disabled: typeof bridge === "undefined" || !bridge.canUndo });
                list.push({ id: "openFiles", label: "Open in File Manager" });
                list.push({ id: "terminal", label: "Open Terminal Here" });
                list.push({ id: "refresh", label: "Refresh" });
            } else {
                list.push({ id: "open", label: desktopWin.contextMenuIsDir ? "Open in File Manager" : "Open" });
                list.push({ id: "cut", label: "Cut" });
                list.push({ id: "copy", label: "Copy" });
                list.push({ id: "duplicate", label: "Duplicate" });
                list.push({ id: "copyPath", label: "Copy Path" });
                list.push({ id: "rename", label: "Rename", disabled: typeof bridge !== "undefined" && bridge.selectedCount > 1 });
                list.push({ id: "trash", label: "Move to Trash", danger: true });
                list.push({ id: "permDelete", label: "Delete Permanently...", danger: true });
                list.push({ id: "properties", label: "Properties", disabled: typeof bridge !== "undefined" && bridge.selectedCount > 1 });
            }
            return list;
        }

        Column {
            id: ctxCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 2

            Repeater {
                model: desktopContextMenu.menuItems
                delegate: Rectangle {
                    width: ctxCol.width
                    height: 28
                    radius: 6
                    color: (!modelData.disabled && dmMouse.containsMouse) ? desktopWin.selectedBg : "transparent"
                    opacity: modelData.disabled ? 0.45 : 1.0

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        text: modelData.label
                        color: modelData.danger ? desktopWin.errorColor : desktopWin.textPrimary
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: dmMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !modelData.disabled
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            desktopWin.contextMenuVisible = false;
                            if (typeof bridge === "undefined") return;
                            switch (modelData.id) {
                            case "newFolder": newFolderInput.text = "New Folder"; desktopWin.newFolderModalVisible = true; newFolderInput.forceActiveFocus(); newFolderInput.selectAll(); break;
                            case "newFile": if (bridge.createNewFile("New Document.txt") && bridge.selectedPath !== "") bridge.beginInlineRename(bridge.selectedPath); break;
                            case "paste": bridge.pasteItem(""); break;
                            case "undo": bridge.undoLastAction(); break;
                            case "openFiles": bridge.openNewWindow(bridge.currentPath); break;
                            case "terminal": bridge.openInTerminal(bridge.currentPath); break;
                            case "refresh": bridge.refresh(); break;
                            case "open": bridge.openItem(desktopWin.contextMenuTarget, desktopWin.contextMenuIsDir); break;
                            case "cut": bridge.cutSelected(); break;
                            case "copy": bridge.copySelected(); break;
                            case "duplicate": bridge.duplicateSelected(); break;
                            case "copyPath": bridge.copyPath(desktopWin.contextMenuTarget); break;
                            case "rename": bridge.beginInlineRename(desktopWin.contextMenuTarget); break;
                            case "trash": bridge.deleteSelected(false); break;
                            case "permDelete": desktopWin.requestPermanentDeleteSelected(); break;
                            case "properties": desktopWin.openProperties(desktopWin.contextMenuTarget); break;
                            }
                        }
                    }
                }
            }
        }
    }

    // New Folder Modal
    Rectangle {
        anchors.fill: parent
        z: 120
        visible: desktopWin.newFolderModalVisible
        color: Qt.rgba(0, 0, 0, 0.5)
        MouseArea { anchors.fill: parent; onClicked: desktopWin.newFolderModalVisible = false }
        Rectangle {
            anchors.centerIn: parent
            width: 320
            height: 130
            radius: 12
            color: desktopWin.modalBg
            border.color: desktopWin.borderSubtle
            border.width: 1
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12
                Text { text: "New Folder"; color: desktopWin.textPrimary; font.pixelSize: 14; font.bold: true }
                Rectangle {
                    Layout.fillWidth: true; height: 32; radius: 7
                    color: Qt.rgba(0, 0, 0, 0.25); border.color: desktopWin.accentColor; border.width: 1
                    TextInput {
                        id: newFolderInput
                        anchors.fill: parent; anchors.margins: 8
                        color: desktopWin.textPrimary; font.pixelSize: 13
                        Keys.onReturnPressed: { if (typeof bridge !== "undefined") bridge.createNewFolder(text); desktopWin.newFolderModalVisible = false; }
                        Keys.onEscapePressed: desktopWin.newFolderModalVisible = false
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: "Cancel"; onClicked: desktopWin.newFolderModalVisible = false }
                    Button { text: "Create"; onClicked: { if (typeof bridge !== "undefined") bridge.createNewFolder(newFolderInput.text); desktopWin.newFolderModalVisible = false; } }
                }
            }
        }
    }

    // Permanent Delete Confirmation Modal (never silently delete permanently)
    Rectangle {
        anchors.fill: parent
        z: 130
        visible: desktopWin.confirmDestroyVisible
        color: Qt.rgba(0, 0, 0, 0.55)
        MouseArea { anchors.fill: parent; onClicked: desktopWin.confirmDestroyVisible = false }
        Rectangle {
            anchors.centerIn: parent
            width: 360
            height: 148
            radius: 12
            color: desktopWin.modalBg
            border.color: desktopWin.errorColor
            border.width: 1
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10
                Text { text: "Delete Permanently?"; color: desktopWin.textPrimary; font.pixelSize: 14; font.bold: true }
                Text {
                    Layout.fillWidth: true
                    text: "This cannot be undone (" + desktopWin.confirmDestroyPaths.length + " item" + (desktopWin.confirmDestroyPaths.length === 1 ? "" : "s") + ")."
                    color: desktopWin.textSecondary; font.pixelSize: 12; wrapMode: Text.Wrap
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: "Cancel"; onClicked: desktopWin.confirmDestroyVisible = false }
                    Button {
                        text: "Delete Permanently"
                        onClicked: {
                            desktopWin.confirmDestroyVisible = false;
                            if (typeof bridge !== "undefined") bridge.deleteSelected(true);
                        }
                    }
                }
            }
        }
    }

    // Simple Desktop Properties Dialog
    Rectangle {
        anchors.fill: parent
        z: 125
        visible: desktopWin.propertiesVisible && desktopWin.propertiesDetails !== null
        color: Qt.rgba(0, 0, 0, 0.5)
        MouseArea { anchors.fill: parent; onClicked: desktopWin.propertiesVisible = false }
        Rectangle {
            anchors.centerIn: parent
            width: 340
            height: 210
            radius: 12
            color: desktopWin.modalBg
            border.color: desktopWin.borderSubtle
            border.width: 1
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 8
                Text { text: desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.name || "Properties") : "Properties"; color: desktopWin.textPrimary; font.pixelSize: 14; font.bold: true; elide: Text.ElideMiddle; Layout.fillWidth: true }
                Text { text: "Kind: " + (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.kind || "") : ""); color: desktopWin.textSecondary; font.pixelSize: 12 }
                Text { text: "Size: " + (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.sizeStr || "") : ""); color: desktopWin.textSecondary; font.pixelSize: 12 }
                Text { text: "Modified: " + (desktopWin.propertiesDetails ? (desktopWin.propertiesDetails.modified || "") : ""); color: desktopWin.textSecondary; font.pixelSize: 12 }
                Text { text: "Location: " + desktopWin.propertiesTarget; color: desktopWin.textMuted; font.pixelSize: 11; elide: Text.ElideMiddle; Layout.fillWidth: true }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: "Close"; onClicked: desktopWin.propertiesVisible = false }
                }
            }
        }
    }
}
