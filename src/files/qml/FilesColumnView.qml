// ============================================================================
// FilesColumnView.qml — Multi-Column Miller Browser View
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: columnsRoot
    required property var appWin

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
                    color: appWin.windowBg
                    border.color: appWin.borderSubtle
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
                                    appWin.contextMenuTarget = colData.path ? colData.path : (typeof bridge !== "undefined" ? bridge.currentPath : "");
                                    appWin.contextMenuIsDir = true;
                                    appWin.contextMenuIsBg = true;
                                    var pt = colEmptyMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
                                    appWin.contextMenuX = pt.x;
                                    appWin.contextMenuY = pt.y;
                                    appWin.contextMenuVisible = true;
                                } else {
                                    appWin.contextMenuVisible = false;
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
                            color: isSelected ? appWin.accentColor : (cMouse.pressed ? appWin.pressBg : (cMouse.containsMouse ? appWin.hoverBg : "transparent"))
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
                                    text: appWin.highlightMatch(modelData.name, typeof bridge !== "undefined" ? bridge.searchQuery : "")
                                    color: isSelected ? appWin.accentBtnText : appWin.textPrimary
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
                                    color: isSelected ? appWin.accentBtnText : appWin.textMuted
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
                                        var pt = cMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
                                        if (typeof bridge !== "undefined" && !bridge.isSelected(modelData.path)) {
                                            bridge.selectItem(modelData.path);
                                        }
                                        appWin.contextMenuTarget = modelData.path;
                                        appWin.contextMenuIsDir = modelData.isDir;
                                        appWin.contextMenuIsBg = false;
                                        appWin.contextMenuX = pt.x;
                                        appWin.contextMenuY = pt.y;
                                        appWin.contextMenuVisible = true;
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
                                        appWin.contextMenuVisible = false;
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
