// ============================================================================
// FilesListView.qml — Sortable List / Table View
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: listRoot
    required property var appWin
    required property var viewportArea
    required property bool rubberBandVisible

    property alias listView: listView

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
        color: appWin.toolbarBg
        border.color: appWin.borderSubtle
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
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "name") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "name"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 8
                        color: appWin.accentColor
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
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "modified") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "modified"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 8
                        color: appWin.accentColor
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
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "size") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "size"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 8
                        color: appWin.accentColor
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
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "kind") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "kind"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 8
                        color: appWin.accentColor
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
            interactive: !listRoot.rubberBandVisible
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
                        listRoot.viewportArea.beginRubberBand(listBgMouse, mouse.x, mouse.y, mouse.modifiers);
                    }
                }
                onPositionChanged: function(mouse) {
                    listRoot.viewportArea.updateRubberBand(listBgMouse, mouse.x, mouse.y);
                }
                onReleased: function(mouse) {
                    listRoot.viewportArea.endRubberBand(listBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                }
            }

            delegate: Rectangle {
                width: listView.width
                height: 32
                readonly property bool isSelected: typeof bridge !== "undefined" && bridge.isSelected(modelData.path)
                color: isSelected ? appWin.selectedBg : (rowMouse.pressed ? appWin.pressBg : (rowMouse.containsMouse ? appWin.hoverBg : (index % 2 === 0 ? "transparent" : (appWin.isDark ? Qt.rgba(1, 1, 1, 0.02) : Qt.rgba(0, 0, 0, 0.02)))))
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
                                  ? appWin.highlightMatch(modelData.relativePath ? modelData.relativePath : modelData.name, bridge.searchQuery)
                                  : modelData.name
                            color: appWin.textPrimary
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.alignment: Qt.AlignVCenter
                        }
                    }

                    Text {
                        text: modelData.modified
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.preferredWidth: 150
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: modelData.sizeStr
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.preferredWidth: 80
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: modelData.isDir ? "Folder" : modelData.iconKind.toUpperCase()
                        color: appWin.textMuted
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
                            var pt = rowMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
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
}
