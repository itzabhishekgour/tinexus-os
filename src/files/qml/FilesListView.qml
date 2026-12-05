// ============================================================================
// FilesListView.qml — Responsive Sortable List / Table View (Mockup 4-7 Layout)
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

    // Responsive column visibility (narrow widths hide Kind first, then Modified)
    readonly property bool showKindCol: listRoot.width >= 520
    readonly property bool showModCol: listRoot.width >= 400

    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 1) ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

    // ── Table Column Headers ────────────────────────────────────────────────
    Rectangle {
        id: listHeader
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 28
        color: appWin.toolbarBg

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: appWin.borderSubtle
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 10

            // Name column header
            Item {
                Layout.fillWidth: true
                Layout.minimumWidth: 130
                height: parent.height
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        text: "Name"
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "name") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "name"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 10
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
                            bridge.sortBy("name", bridge.sortColumn !== "name" ? true : !bridge.sortAscending);
                    }
                }
            }

            // Date Modified column header (hidden when < 400px)
            Item {
                visible: listRoot.showModCol
                Layout.preferredWidth: 132
                height: parent.height
                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    width: 1
                    color: appWin.borderSubtle
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    spacing: 4
                    Text {
                        text: "Modified"
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "modified") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "modified"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 10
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
                            bridge.sortBy("modified", bridge.sortColumn !== "modified" ? true : !bridge.sortAscending);
                    }
                }
            }

            // Size column header (always visible, right-aligned)
            Item {
                Layout.preferredWidth: 74
                height: parent.height
                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    width: 1
                    color: appWin.borderSubtle
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    spacing: 4
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "size"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 10
                        color: appWin.accentColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        text: "Size"
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "size") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    onClicked: {
                        if (typeof bridge !== "undefined")
                            bridge.sortBy("size", bridge.sortColumn !== "size" ? true : !bridge.sortAscending);
                    }
                }
            }

            // Kind column header (hidden first when < 520px)
            Item {
                visible: listRoot.showKindCol
                Layout.preferredWidth: 92
                height: parent.height
                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    width: 1
                    color: appWin.borderSubtle
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    spacing: 4
                    Text {
                        text: "Kind"
                        color: (typeof bridge !== "undefined" && bridge.sortColumn === "kind") ? appWin.textPrimary : appWin.textMuted
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                    TinexusVectorIcon {
                        visible: typeof bridge !== "undefined" && bridge.sortColumn === "kind"
                        name: (typeof bridge !== "undefined" && bridge.sortAscending) ? "sort-asc" : "sort-desc"
                        size: 10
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
                            bridge.sortBy("kind", bridge.sortColumn !== "kind" ? true : !bridge.sortAscending);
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
                height: 34
                readonly property bool isSelected: typeof bridge !== "undefined" && (void(bridge.selectedPaths), bridge.isSelected(modelData.path))
                color: isSelected
                       ? appWin.selectedBg
                       : (rowMouse.pressed ? appWin.pressBg : (rowMouse.containsMouse ? appWin.hoverBg : "transparent"))
                Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    height: 1
                    color: appWin.borderSubtle
                    opacity: 0.45
                    visible: !isSelected
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        spacing: 8
                        Layout.alignment: Qt.AlignVCenter

                        FileVectorIcon {
                            iconKind: modelData.iconKind
                            iconName: modelData.iconName ? modelData.iconName : ""
                            isDir: modelData.isDir
                            isSymLink: modelData.isSymLink === true
                            iconSize: 20
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Text {
                            Layout.fillWidth: true
                            maximumLineCount: 1
                            textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                            text: (typeof bridge !== "undefined" && bridge.isSearching)
                                  ? appWin.highlightMatch(modelData.relativePath ? modelData.relativePath : modelData.name, bridge.searchQuery)
                                  : modelData.name
                            color: appWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: isSelected ? Font.Medium : Font.Normal
                            elide: Text.ElideRight
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Rectangle {
                            visible: {
                                if (typeof bridge === "undefined") return false;
                                void(bridge.tagRevision);
                                return modelData.tag !== undefined && modelData.tag !== "";
                            }
                            width: 8; height: 8; radius: 4
                            Layout.alignment: Qt.AlignVCenter
                            color: {
                                if (typeof bridge !== "undefined") void(bridge.tagRevision);
                                var tagColors = {
                                    "Red": "#FF453A", "Orange": "#FF9F0A", "Yellow": "#FFD60A",
                                    "Green": "#30D158", "Blue": "#0A84FF", "Purple": "#BF5AF2", "Gray": "#8E8E93"
                                };
                                return tagColors[modelData.tag] || "transparent";
                            }
                        }
                    }

                    Text {
                        visible: listRoot.showModCol
                        text: modelData.modified
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        leftPadding: 8
                        Layout.preferredWidth: 132
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: modelData.isDir ? "—" : modelData.sizeStr
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        Layout.preferredWidth: 74
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        visible: listRoot.showKindCol
                        text: modelData.kind ? modelData.kind : (modelData.isDir ? "Folder" : "File")
                        color: appWin.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        leftPadding: 8
                        Layout.preferredWidth: 92
                        Layout.alignment: Qt.AlignVCenter
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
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
