// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesColumnView.qml — Multi-Column Miller Browser View (Mockup 2 Layout)
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: columnsRoot
    required property var appWin
    property var viewportArea: null
    property bool rubberBandVisible: false
    property string lastColClickPath: ""
    property double lastColClickMs: 0

    function lastColumnTarget() {
        if (!colRepeater || colRepeater.count <= 0) return null;
        var wrap = colRepeater.itemAt(colRepeater.count - 1);
        if (!wrap) return null;
        var items = (typeof bridge !== "undefined") ? bridge.columnItemsAt(wrap.colIdx) : [];
        return { list: wrap.colListRef, items: items };
    }

    spacing: 0
    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 2) ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: appWin.motion.viewMs; easing.type: appWin.motion.ease } }

    readonly property var selDetails: typeof bridge !== "undefined" ? bridge.selectedItemDetails : null
    readonly property bool showInlineFileSummary: Boolean(columnsRoot.width >= 480 &&
                                                  (typeof bridge === "undefined" || !bridge.previewVisible) &&
                                                  selDetails && selDetails.path && selDetails.path !== "" && !selDetails.isDir)

    ScrollView {
        id: colScrollView
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentHeight: availableHeight

        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        ListModel {
            id: colIndexModel
        }

        function syncColumnIndexModel() {
            var target = (typeof bridge !== "undefined") ? bridge.columnCount : 0;
            while (colIndexModel.count < target) {
                colIndexModel.append({ idx: colIndexModel.count });
            }
            while (colIndexModel.count > target) {
                colIndexModel.remove(colIndexModel.count - 1, 1);
            }
        }

        Component.onCompleted: {
            if (contentItem && "interactive" in contentItem) {
                contentItem.interactive = false;
            }
            syncColumnIndexModel();
        }

        WheelHandler {
            target: null
            blocking: true
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                var flick = colScrollView.contentItem;
                if (columnsRoot.viewportArea && columnsRoot.viewportArea.handleRubberWheel(colScrollView, event.x, event.y, event)) {
                    event.accepted = true;
                    return;
                }
                if (columnsRoot.viewportArea && flick) {
                    event.accepted = columnsRoot.viewportArea.scrollFlickableByWheel(flick, event, "horizontal-only");
                } else {
                    event.accepted = false;
                }
            }
        }

        TouchScrollHandler {
            flickable: colScrollView.contentItem
            viewportArea: columnsRoot.viewportArea
            orientation: "horizontal"
        }

        MouseArea {
            id: colOuterBgMouse
            anchors.fill: parent
            z: -1
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: false
            onPressed: function(mouse) {
                if (mouse.source !== Qt.MouseEventNotSynthesized) {
                    mouse.accepted = false;
                    return;
                }
                if (mouse.button === Qt.LeftButton && columnsRoot.viewportArea) {
                    columnsRoot.viewportArea.beginRubberBand(colOuterBgMouse, mouse.x, mouse.y, mouse.modifiers);
                }
            }
            onPositionChanged: function(mouse) {
                if (mouse.source === Qt.MouseEventNotSynthesized && columnsRoot.viewportArea) {
                    columnsRoot.viewportArea.updateRubberBand(colOuterBgMouse, mouse.x, mouse.y);
                }
            }
            onReleased: function(mouse) {
                if (mouse.source === Qt.MouseEventNotSynthesized && columnsRoot.viewportArea) {
                    columnsRoot.viewportArea.endRubberBand(colOuterBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                }
            }
            onCanceled: if (columnsRoot.viewportArea) columnsRoot.viewportArea.cancelRubberBand()
            onWheel: function(wheel) {
                if (columnsRoot.viewportArea && columnsRoot.viewportArea.handleRubberWheel(colOuterBgMouse, wheel.x, wheel.y, wheel)) {
                    return;
                }
                wheel.accepted = false;
            }
        }

        Connections {
            target: typeof bridge !== "undefined" ? bridge : null
            function onColumnsCountChanged() {
                colScrollView.syncColumnIndexModel();
            }
            function onColumnsDataChanged() {
                Qt.callLater(function() {
                    if (colRow.width > colScrollView.width) {
                        colScrollAnim.to = colRow.width - colScrollView.width;
                        colScrollAnim.restart();
                    }
                });
            }
        }

        NumberAnimation {
            id: colScrollAnim
            target: colScrollView.contentItem
            property: "contentX"
            duration: appWin.motion.navMs
            easing.type: appWin.motion.ease
        }

        Row {
            id: colRow
            height: parent.height
            spacing: 0

            Repeater {
                id: colRepeater
                model: colIndexModel

                delegate: Item {
                    id: colWrap
                    readonly property int colIdx: model.idx
                    readonly property alias colListRef: colList
                    width: 210
                    height: parent.height

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 1
                        color: appWin.borderSubtle
                    }

                    ListView {
                        id: colList
                        objectName: "columnListView_" + colWrap.colIdx
                        anchors.fill: parent
                        anchors.margins: 6
                        anchors.rightMargin: 7
                        clip: true
                        spacing: 2
                        interactive: false
                        reuseItems: true
                        model: typeof bridge !== "undefined" ? bridge.columnModelAt(colWrap.colIdx) : null
                        boundsBehavior: Flickable.StopAtBounds

                        WheelHandler {
                            target: null
                            blocking: true
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: function(event) {
                                if (columnsRoot.viewportArea && columnsRoot.viewportArea.handleRubberWheel(colList, event.x, event.y, event)) {
                                    event.accepted = true;
                                    return;
                                }
                                var dy = (event.pixelDelta && event.pixelDelta.y !== 0) ? event.pixelDelta.y : event.angleDelta.y;
                                var dx = (event.pixelDelta && event.pixelDelta.x !== 0) ? event.pixelDelta.x : event.angleDelta.x;
                                if (Math.abs(dx) > Math.abs(dy)) {
                                    event.accepted = false;
                                    return;
                                }
                                if (columnsRoot.viewportArea) {
                                    event.accepted = columnsRoot.viewportArea.scrollFlickableByWheel(colList, event, "vertical");
                                } else {
                                    event.accepted = false;
                                }
                            }
                        }

                        TouchScrollHandler {
                            flickable: colList
                            viewportArea: columnsRoot.viewportArea
                            orientation: "vertical"
                        }

                        MouseArea {
                            id: colEmptyMouse
                            x: 0
                            y: 0
                            width: Math.max(colList.width, colList.contentWidth)
                            height: Math.max(colList.height, colList.contentHeight)
                            z: -1
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            preventStealing: false
                            onPressed: function(mouse) {
                                if (mouse.source !== Qt.MouseEventNotSynthesized) {
                                    mouse.accepted = false;
                                    return;
                                }
                                appWin.closeAllToolbarPopups();
                                if (columnsRoot.viewportArea) columnsRoot.viewportArea.forceActiveFocus();
                                else if (columnsRoot.parent) columnsRoot.parent.forceActiveFocus();
                                if (mouse.button === Qt.LeftButton && columnsRoot.viewportArea) {
                                    var colItems = (typeof bridge !== "undefined") ? bridge.columnItemsAt(colWrap.colIdx) : [];
                                    columnsRoot.viewportArea.beginRubberBandColumn(colList, colItems, colEmptyMouse, mouse.x, mouse.y, mouse.modifiers);
                                }
                            }
                            onPositionChanged: function(mouse) {
                                if (mouse.source === Qt.MouseEventNotSynthesized && columnsRoot.viewportArea) {
                                    columnsRoot.viewportArea.updateRubberBand(colEmptyMouse, mouse.x, mouse.y);
                                }
                            }
                            onReleased: function(mouse) {
                                if (mouse.source === Qt.MouseEventNotSynthesized && columnsRoot.viewportArea && mouse.button === Qt.LeftButton) {
                                    columnsRoot.viewportArea.endRubberBand(colEmptyMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                                    return;
                                }
                                if (mouse.button === Qt.RightButton) {
                                    var colPath = (typeof bridge !== "undefined") ? bridge.columnPathAt(colWrap.colIdx) : "";
                                    appWin.contextMenuTarget = colPath ? colPath : (typeof bridge !== "undefined" ? bridge.currentPath : "");
                                    appWin.contextMenuIsDir = true;
                                    appWin.contextMenuIsBg = true;
                                    var pt = colEmptyMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
                                    appWin.contextMenuX = pt.x;
                                    appWin.contextMenuY = pt.y;
                                    appWin.contextMenuVisible = true;
                                }
                            }
                            onCanceled: if (columnsRoot.viewportArea) columnsRoot.viewportArea.cancelRubberBand()
                            onWheel: function(wheel) {
                                if (columnsRoot.viewportArea && columnsRoot.viewportArea.handleRubberWheel(colEmptyMouse, wheel.x, wheel.y, wheel)) {
                                    return;
                                }
                                wheel.accepted = false;
                            }
                        }

                        ScrollBar.vertical: ScrollBar {
                            policy: colList.contentHeight > colList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                        }

                        delegate: Rectangle {
                            id: colItemRect
                            width: colList.width
                            height: 28
                            radius: 6
                            property bool pooled: false
                            property bool suppressColorAnim: false
                            readonly property bool isColCursor: {
                                if (typeof bridge === "undefined") return false;
                                const _cv = bridge.columnsVersion;
                                return bridge.getColumnSelectedIndex(colIdx) === index;
                            }
                            readonly property bool isItemSelected: {
                                if (typeof bridge === "undefined") return false;
                                const _sel = bridge.selectedPaths;
                                return bridge.isSelected(model.path || "");
                            }
                            readonly property bool isSelected: isColCursor || isItemSelected
                            color: colDropTarget.activeDragHover
                                   ? (colDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.16))
                                   : (isSelected ? appWin.selectedBg : ((!colItemRect.pooled && cMouse.pressed) ? appWin.pressBg : ((!colItemRect.pooled && cMouse.containsMouse) ? appWin.hoverBg : "transparent")))
                            border.color: colDropTarget.activeDragHover
                                          ? (colDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                                          : (isSelected ? appWin.selectedBorder : "transparent")
                            border.width: colDropTarget.activeDragHover ? 2 : (isSelected ? 1 : 0)
                            Behavior on color {
                                enabled: !colItemRect.pooled && !colItemRect.suppressColorAnim
                                ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease }
                            }

                            ListView.onPooled: {
                                colItemRect.pooled = true;
                                colItemRect.suppressColorAnim = true;
                                colItemRect.opacity = 1.0;
                                colItemRect.scale = 1.0;
                                colDropTarget.resetForPool();
                                colIcon.pooled = true;
                                colProgRing.pooled = true;
                                colInlineRename.resetForPool();
                                cMouse.dragArmed = false;
                            }
                            ListView.onReused: {
                                colItemRect.opacity = 1.0;
                                colItemRect.scale = 1.0;
                                colDropTarget.resetForPool();
                                cMouse.dragArmed = false;
                                colIcon.pooled = false;
                                colProgRing.pooled = false;
                                colInlineRename.restoreAfterReuse();
                                colItemRect.pooled = false;
                                Qt.callLater(function() {
                                    if (colItemRect && !colItemRect.pooled) {
                                        colItemRect.suppressColorAnim = false;
                                    }
                                });
                            }

                            FolderDropTarget {
                                id: colDropTarget
                                anchors.fill: parent
                                z: 4
                                enabled: model.isDir === true && typeof bridge !== "undefined" && !bridge.isInTrash
                                appWin: columnsRoot.appWin
                                targetPath: model.path || ""
                                enableSpringLoad: model.isDir === true
                                openTargetOnSpring: false
                                onSpringTriggered: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.openColumnItem(colIdx, index);
                                    }
                                }
                            }

                            RowLayout {
                                visible: !colItemRect.pooled
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 6
                                spacing: 6

                                Item {
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    Layout.alignment: Qt.AlignVCenter

                                    FileVectorIcon {
                                        id: colIcon
                                        anchors.centerIn: parent
                                        iconKind: model.iconKind || "file"
                                        iconName: model.iconName ? model.iconName : ""
                                        isDir: model.isDir === true
                                        isSymLink: model.isSymLink === true
                                        iconSize: 16
                                    }

                                    ItemProgressRing {
                                        id: colProgRing
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: -2
                                        ringSize: 11
                                        strokeWidth: 1.8
                                        fillColor: appWin.accentColor
                                        bgColor: appWin.modalBg
                                        trackColor: appWin.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.16)
                                        progress: {
                                            if (typeof bridge === "undefined") return -1.0;
                                            const _map = bridge.itemProgressMap;
                                            return bridge.itemProgressFor(model.path || "");
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    visible: !colInlineRename.visible
                                    textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                                    text: (typeof bridge !== "undefined" && bridge.isSearching)
                                          ? appWin.highlightMatch(model.name || "", bridge.searchQuery)
                                          : (model.name || "")
                                    color: appWin.textPrimary
                                    font.pixelSize: 12
                                    font.weight: isSelected ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                InlineRenameField {
                                    id: colInlineRename
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 22
                                    Layout.alignment: Qt.AlignVCenter
                                    appWin: columnsRoot.appWin
                                    focusReturnTarget: columnsRoot.parent
                                    viewActive: typeof bridge !== "undefined" && bridge.currentViewMode === 2
                                    itemPath: model.path || ""
                                    itemName: model.name || ""
                                    isDir: model.isDir === true
                                }

                                TinexusVectorIcon {
                                    visible: model.isDir === true
                                    name: "chevron-right-small"
                                    size: 11
                                    color: isSelected ? appWin.accentColor : appWin.textMuted
                                    Layout.alignment: Qt.AlignVCenter
                                }
                            }

                            MouseArea {
                                id: cMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                preventStealing: false
                                enabled: !colItemRect.pooled && !(typeof bridge !== "undefined" && bridge.inlineRenamePath === (model.path || ""))
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.ArrowCursor
                                property real pressX: 0
                                property real pressY: 0
                                property bool dragArmed: false

                                onPressed: function(mouse) {
                                    appWin.closeAllToolbarPopups();
                                    if (columnsRoot.viewportArea) columnsRoot.viewportArea.forceActiveFocus();
                                    else if (columnsRoot.parent) columnsRoot.parent.forceActiveFocus();
                                    if (mouse.button === Qt.LeftButton && mouse.source === Qt.MouseEventNotSynthesized) {
                                        // Do NOT call selectColumnItem() in onPressed (rebuilds columnsData
                                        // and destroys this MouseArea mid-gesture) (H-5).
                                        pressX = mouse.x;
                                        pressY = mouse.y;
                                        dragArmed = true;
                                    }
                                }

                                onPositionChanged: function(mouse) {
                                    if (dragArmed && (pressedButtons & Qt.LeftButton)) {
                                        if (Math.hypot(mouse.x - pressX, mouse.y - pressY) >= 8) {
                                            dragArmed = false;
                                            appWin.startItemDrag(model.path || "", mouse.modifiers, appWin);
                                        }
                                    }
                                }

                                onReleased: dragArmed = false
                                onCanceled: dragArmed = false

                                onClicked: function(mouse) {
                                    appWin.closeAllToolbarPopups();
                                    if (columnsRoot.viewportArea) columnsRoot.viewportArea.forceActiveFocus();
                                    else if (columnsRoot.parent) columnsRoot.parent.forceActiveFocus();
                                    if (mouse.button === Qt.RightButton) {
                                        const win = appWin;
                                        const targetPath = model.path || "";
                                        const targetIsDir = model.isDir === true;
                                        const pt = cMouse.mapToItem(win.contentItem, mouse.x, mouse.y);
                                        win.contextMenuTarget = targetPath;
                                        win.contextMenuIsDir = targetIsDir;
                                        win.contextMenuIsBg = false;
                                        win.contextMenuX = pt.x;
                                        win.contextMenuY = pt.y;
                                        win.contextMenuVisible = true;
                                        if (typeof bridge !== "undefined" && !bridge.isSelected(targetPath)) {
                                            bridge.selectColumnItem(colIdx, index);
                                        }
                                    } else {
                                        // Hide menu before selectColumnItem()/openColumnItem() updates the column.
                                        appWin.contextMenuVisible = false;
                                        if (typeof bridge !== "undefined") {
                                            if (mouse.modifiers & Qt.ControlModifier) {
                                                bridge.toggleSelectItem(model.path || "");
                                            } else if (mouse.modifiers & Qt.ShiftModifier) {
                                                bridge.selectRange(model.path || "");
                                            } else {
                                                const nowMs = Date.now();
                                                const dblInt = (Qt.styleHints && Qt.styleHints.mouseDoubleClickInterval > 0)
                                                    ? Qt.styleHints.mouseDoubleClickInterval : 400;
                                                if (columnsRoot.lastColClickPath === (model.path || "") &&
                                                    (nowMs - columnsRoot.lastColClickMs) <= dblInt) {
                                                    columnsRoot.lastColClickPath = "";
                                                    columnsRoot.lastColClickMs = 0;
                                                    bridge.openColumnItem(colIdx, index);
                                                } else {
                                                    columnsRoot.lastColClickPath = model.path || "";
                                                    columnsRoot.lastColClickMs = nowMs;
                                                    bridge.selectColumnItem(colIdx, index);
                                                }
                                            }
                                        }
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

            // Inline Preview Summary Column when a File is selected (Mockup 2)
            Item {
                visible: columnsRoot.showInlineFileSummary
                width: Math.max(210, colScrollView.width - ((typeof bridge !== "undefined" ? bridge.columnCount : 1) * 210))
                height: parent.height

                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 220)
                    spacing: 8

                    FileVectorIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        iconKind: (columnsRoot.selDetails && columnsRoot.selDetails.iconKind) ? columnsRoot.selDetails.iconKind : "file"
                        iconName: (columnsRoot.selDetails && columnsRoot.selDetails.iconName) ? columnsRoot.selDetails.iconName : ""
                        filePath: (columnsRoot.selDetails && columnsRoot.selDetails.path) ? columnsRoot.selDetails.path : ""
                        isDir: false
                        isSymLink: Boolean(columnsRoot.selDetails && columnsRoot.selDetails.isSymLink === true)
                        iconSize: 72
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: columnsRoot.selDetails ? (columnsRoot.selDetails.name || "") : ""
                        color: appWin.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideMiddle
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: columnsRoot.selDetails ? ((columnsRoot.selDetails.kind || "File") + " • " + (columnsRoot.selDetails.sizeStr || "")) : ""
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: columnsRoot.selDetails && columnsRoot.selDetails.modified ? ("Modified " + columnsRoot.selDetails.modified) : ""
                        color: appWin.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
