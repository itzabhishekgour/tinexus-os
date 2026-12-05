// ============================================================================
// FilesGridView.qml — Icons / Grid View (Mockup 1 & 3 Layout)
// ============================================================================
import QtQuick
import QtQuick.Controls

ScrollView {
    id: gridScrollRoot
    required property var appWin
    required property var viewportArea
    required property bool rubberBandVisible

    property alias grid: grid

    anchors.margins: 12
    clip: true
    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 0) ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

    GridView {
        id: grid
        width: parent.width
        cellWidth: 112
        cellHeight: 110
        keyNavigationEnabled: false
        interactive: !gridScrollRoot.rubberBandVisible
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
                    gridScrollRoot.viewportArea.beginRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.modifiers);
                }
            }
            onPositionChanged: function(mouse) {
                gridScrollRoot.viewportArea.updateRubberBand(gridBgMouse, mouse.x, mouse.y);
            }
            onReleased: function(mouse) {
                gridScrollRoot.viewportArea.endRubberBand(gridBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
            }
        }

        delegate: Rectangle {
            width: 102
            height: 100
            radius: 10
            readonly property bool isSelected: typeof bridge !== "undefined" && (void(bridge.selectedPaths), bridge.isSelected(modelData.path))
            color: isSelected ? appWin.selectedBg : (itemMouse.pressed ? appWin.pressBg : (itemMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            Column {
                anchors.centerIn: parent
                spacing: 6
                width: 92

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
                        isSymLink: modelData.isSymLink === true
                        iconSize: 52
                    }

                    Rectangle {
                        visible: {
                            if (typeof bridge === "undefined") return false;
                            void(bridge.tagRevision);
                            return modelData.tag !== undefined && modelData.tag !== "";
                        }
                        width: 10; height: 10; radius: 5
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        color: {
                            if (typeof bridge !== "undefined") void(bridge.tagRevision);
                            var tagColors = {
                                "Red": "#FF453A", "Orange": "#FF9F0A",
                                "Yellow": "#FFD60A", "Green": "#30D158",
                                "Blue": "#0A84FF", "Purple": "#BF5AF2",
                                "Gray": "#8E8E93"
                            };
                            return tagColors[modelData.tag] || "transparent";
                        }
                        border.color: appWin.windowBg
                        border.width: 1.5
                    }
                }

                Text {
                    width: 92
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                    text: (typeof bridge !== "undefined" && bridge.isSearching)
                          ? appWin.highlightMatch(modelData.name, bridge.searchQuery)
                          : modelData.name
                    color: appWin.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: isSelected ? Font.Medium : Font.Normal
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
                    appWin.closeAllToolbarPopups();
                    if (typeof bridge !== "undefined") {
                        if (mouse.modifiers & Qt.ControlModifier) {
                            bridge.toggleSelectItem(modelData.path);
                        } else if (mouse.modifiers & Qt.ShiftModifier) {
                            bridge.selectRange(modelData.path);
                        } else {
                            if (mouse.button === Qt.RightButton && bridge.isSelected(modelData.path)) {
                                // keep multi-selection intact
                            } else {
                                bridge.selectItem(modelData.path);
                            }
                        }
                    }
                    if (mouse.button === Qt.RightButton) {
                        var pt = itemMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
                        appWin.contextMenuTarget = modelData.path;
                        appWin.contextMenuIsDir = modelData.isDir;
                        appWin.contextMenuIsBg = false;
                        appWin.contextMenuX = pt.x;
                        appWin.contextMenuY = pt.y;
                        appWin.contextMenuVisible = true;
                    } else {
                        appWin.contextMenuVisible = false;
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
