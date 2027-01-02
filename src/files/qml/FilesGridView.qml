// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesGridView.qml — Icons / Grid View (Mockup 1 & 3 Layout)
// ============================================================================
import QtQuick
import QtQuick.Controls

ScrollView {
    id: gridScrollRoot
    required property var appWin
    readonly property var tagColorMap: ({
        "Red": "#FF453A", "Orange": "#FF9F0A",
        "Yellow": "#FFD60A", "Green": "#30D158",
        "Blue": "#0A84FF", "Purple": "#BF5AF2",
        "Gray": "#8E8E93"
    })
    required property var viewportArea
    required property bool rubberBandVisible

    property alias grid: grid

    anchors.margins: 12
    clip: true
    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 0) ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: appWin.motion.viewMs; easing.type: appWin.motion.ease } }

    GridView {
        id: grid
        width: parent.width
        cellWidth: 112
        cellHeight: 110
        keyNavigationEnabled: false
        interactive: false
        reuseItems: true
        model: typeof bridge !== "undefined" ? bridge.fileModel : null

        WheelHandler {
            target: null
            blocking: true
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                if (gridScrollRoot.viewportArea.handleRubberWheel(grid, event.x, event.y, event)) {
                    event.accepted = true;
                    return;
                }
                event.accepted = gridScrollRoot.viewportArea.scrollFlickableByWheel(grid, event, "vertical");
            }
        }

        TouchScrollHandler {
            flickable: grid
            viewportArea: gridScrollRoot.viewportArea
            orientation: "vertical"
        }

        MouseArea {
            id: gridBgMouse
            x: 0
            y: 0
            width: Math.max(grid.width, grid.contentWidth)
            height: Math.max(grid.height, grid.contentHeight)
            z: -1
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: false
            onPressed: function(mouse) {
                if (mouse.source !== Qt.MouseEventNotSynthesized) {
                    mouse.accepted = false;
                    return;
                }
                if (mouse.button === Qt.LeftButton) {
                    gridScrollRoot.viewportArea.beginRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.modifiers);
                }
            }
            onPositionChanged: function(mouse) {
                if (mouse.source === Qt.MouseEventNotSynthesized) {
                    gridScrollRoot.viewportArea.updateRubberBand(gridBgMouse, mouse.x, mouse.y);
                }
            }
            onReleased: function(mouse) {
                if (mouse.source === Qt.MouseEventNotSynthesized) {
                    gridScrollRoot.viewportArea.endRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                }
            }
            onCanceled: gridScrollRoot.viewportArea.cancelRubberBand()
            onWheel: function(wheel) {
                if (!gridScrollRoot.viewportArea.handleRubberWheel(gridBgMouse, wheel.x, wheel.y, wheel)) {
                    wheel.accepted = false;
                }
            }
        }

        delegate: Rectangle {
            id: gridDelegate
            width: 100
            height: 98
            radius: 9
            property bool pooled: false
            property bool suppressColorAnim: false
            readonly property bool isSelected: {
                if (typeof bridge === "undefined") return false;
                const _sel = bridge.selectedPaths;
                return bridge.isSelected(model.path);
            }
            color: gridDropTarget.activeDragHover
                   ? (gridDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.18))
                   : (isSelected ? appWin.selectedBg : ((!gridDelegate.pooled && itemMouse.pressed) ? appWin.pressBg : ((!gridDelegate.pooled && itemMouse.containsMouse) ? appWin.hoverBg : "transparent")))
            border.color: gridDropTarget.activeDragHover
                          ? (gridDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                          : (isSelected ? appWin.selectedBorder : "transparent")
            border.width: gridDropTarget.activeDragHover ? 2 : (isSelected ? 1 : 0)
            Behavior on color {
                enabled: !gridDelegate.pooled && !gridDelegate.suppressColorAnim
                ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease }
            }

            GridView.onPooled: {
                gridDelegate.pooled = true;
                gridDelegate.suppressColorAnim = true;
                gridDelegate.opacity = 1.0;
                gridDelegate.scale = 1.0;
                gridDropTarget.resetForPool();
                gridIcon.pooled = true;
                gridProgRing.pooled = true;
                gridInlineRename.resetForPool();
                itemMouse.dragArmed = false;
                itemMouse.wasMultiOnPress = false;
            }
            GridView.onReused: {
                gridDelegate.opacity = 1.0;
                gridDelegate.scale = 1.0;
                gridDropTarget.resetForPool();
                itemMouse.dragArmed = false;
                itemMouse.wasMultiOnPress = false;
                gridIcon.pooled = false;
                gridProgRing.pooled = false;
                gridInlineRename.restoreAfterReuse();
                gridDelegate.pooled = false;
                Qt.callLater(function() {
                    if (gridDelegate && !gridDelegate.pooled) {
                        gridDelegate.suppressColorAnim = false;
                    }
                });
            }

            FolderDropTarget {
                id: gridDropTarget
                anchors.fill: parent
                z: 4
                enabled: model.isDir === true && typeof bridge !== "undefined" && !bridge.isInTrash
                appWin: gridScrollRoot.appWin
                viewportArea: gridScrollRoot.viewportArea
                targetPath: model.path || ""
                enableSpringLoad: model.isDir === true
                useSpringOpenItem: true
            }

            Column {
                visible: !gridDelegate.pooled
                anchors.centerIn: parent
                spacing: 6
                width: 92

                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 52
                    height: 52

                    FileVectorIcon {
                        id: gridIcon
                        anchors.centerIn: parent
                        iconKind: model.iconKind
                        iconName: model.iconName ? model.iconName : ""
                        filePath: model.path ? model.path : ""
                        isDir: model.isDir
                        isSymLink: model.isSymLink === true
                        iconSize: 52
                    }

                    ItemProgressRing {
                        id: gridProgRing
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: -2
                        ringSize: 18
                        strokeWidth: 2.6
                        fillColor: appWin.accentColor
                        bgColor: appWin.isDark ? "#2A2926" : "#FFFFFF"
                        trackColor: appWin.isDark ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(0, 0, 0, 0.16)
                        progress: {
                            if (typeof bridge === "undefined") return -1.0;
                            const _map = bridge.itemProgressMap;
                            return bridge.itemProgressFor(model.path);
                        }
                    }

                    Rectangle {
                        visible: (model.tag || "") !== ""
                        width: 10; height: 10; radius: 5
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: -1
                        color: gridScrollRoot.tagColorMap[model.tag] || "transparent"
                        border.color: appWin.windowBg
                        border.width: 1.5
                    }
                }

                Item {
                    width: 92
                    height: 32

                    Text {
                        anchors.fill: parent
                        horizontalAlignment: Text.AlignHCenter
                        visible: !gridInlineRename.visible
                        textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                        text: (typeof bridge !== "undefined" && bridge.isSearching)
                              ? appWin.highlightMatch(model.name || "", bridge.searchQuery)
                              : (model.name || "")
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: isSelected ? Font.Medium : Font.Normal
                        elide: Text.ElideMiddle
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                    }

                    InlineRenameField {
                        id: gridInlineRename
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 24
                        appWin: gridScrollRoot.appWin
                        focusReturnTarget: gridScrollRoot.viewportArea
                        viewActive: typeof bridge !== "undefined" && bridge.currentViewMode === 0
                        itemPath: model.path || ""
                        itemName: model.name || ""
                        isDir: model.isDir === true
                        horizontalAlign: Text.AlignHCenter
                    }
                }
            }

            MouseArea {
                id: itemMouse
                anchors.fill: parent
                z: 5
                hoverEnabled: true
                preventStealing: false
                enabled: !gridDelegate.pooled && !(typeof bridge !== "undefined" && bridge.inlineRenamePath === model.path)
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.ArrowCursor
                property real pressX: 0
                property real pressY: 0
                property bool dragArmed: false
                property bool wasMultiOnPress: false

                onPressed: function(mouse) {
                    gridScrollRoot.viewportArea.forceActiveFocus();
                    if (mouse.source !== Qt.MouseEventNotSynthesized) {
                        wasMultiOnPress = false;
                        return;
                    }
                    wasMultiOnPress = appWin.handleItemPress(model.path, mouse.button, mouse.modifiers);
                    if (mouse.button === Qt.LeftButton) {
                        pressX = mouse.x;
                        pressY = mouse.y;
                        dragArmed = true;
                    }
                }

                onPositionChanged: function(mouse) {
                    if (dragArmed && (pressedButtons & Qt.LeftButton)) {
                        if (Math.hypot(mouse.x - pressX, mouse.y - pressY) >= 8) {
                            dragArmed = false;
                            appWin.startItemDrag(model.path, mouse.modifiers, appWin);
                        }
                    }
                }

                onReleased: dragArmed = false
                onCanceled: dragArmed = false

                onClicked: function(mouse) {
                    gridScrollRoot.viewportArea.forceActiveFocus();
                    appWin.handleItemClick(model.path, mouse.button, mouse.modifiers, wasMultiOnPress);
                    if (mouse.button === Qt.RightButton) {
                        var pt = itemMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
                        appWin.contextMenuTarget = model.path;
                        appWin.contextMenuIsDir = model.isDir;
                        appWin.contextMenuIsBg = false;
                        appWin.contextMenuX = pt.x;
                        appWin.contextMenuY = pt.y;
                        appWin.contextMenuVisible = true;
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
}
