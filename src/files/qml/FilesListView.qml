// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesListView.qml — Responsive Sortable List / Table View (Mockup 4-7 Layout)
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: listRoot
    required property var appWin
    readonly property var tagColorMap: ({
        "Red": "#FF453A", "Orange": "#FF9F0A",
        "Yellow": "#FFD60A", "Green": "#30D158",
        "Blue": "#0A84FF", "Purple": "#BF5AF2",
        "Gray": "#8E8E93"
    })
    required property var viewportArea
    required property bool rubberBandVisible

    property alias listView: listView

    // Responsive column visibility (narrow widths hide Kind first, then Modified)
    readonly property bool showKindCol: listRoot.width >= 520
    readonly property bool showModCol: listRoot.width >= 400

    opacity: (typeof bridge !== "undefined" && bridge.currentViewMode === 1) ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: appWin.motion.viewMs; easing.type: appWin.motion.ease } }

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
                Layout.fillHeight: true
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
                Layout.fillHeight: true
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
                Layout.fillHeight: true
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
                Layout.fillHeight: true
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
            objectName: "filesListView"
            width: parent.width
            keyNavigationEnabled: false
            interactive: false
            reuseItems: true
            model: typeof bridge !== "undefined" ? bridge.fileModel : null

            WheelHandler {
                target: null
                blocking: true
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) {
                    if (listRoot.viewportArea.handleRubberWheel(listView, event.x, event.y, event)) {
                        event.accepted = true;
                        return;
                    }
                    event.accepted = listRoot.viewportArea.scrollFlickableByWheel(listView, event, "vertical");
                }
            }

            TouchScrollHandler {
                flickable: listView
                viewportArea: listRoot.viewportArea
                orientation: "vertical"
            }

            MouseArea {
                id: listBgMouse
                x: 0
                y: 0
                width: Math.max(listView.width, listView.contentWidth)
                height: Math.max(listView.height, listView.contentHeight)
                z: -1
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                preventStealing: false
                onPressed: function(mouse) {
                    if (mouse.source !== Qt.MouseEventNotSynthesized) {
                        mouse.accepted = false;
                        return;
                    }
                    if (mouse.button === Qt.LeftButton) {
                        listRoot.viewportArea.beginRubberBand(listBgMouse, mouse.x, mouse.y, mouse.modifiers);
                    }
                }
                onPositionChanged: function(mouse) {
                    if (mouse.source === Qt.MouseEventNotSynthesized) {
                        listRoot.viewportArea.updateRubberBand(listBgMouse, mouse.x, mouse.y);
                    }
                }
                onReleased: function(mouse) {
                    if (mouse.source === Qt.MouseEventNotSynthesized) {
                        listRoot.viewportArea.endRubberBand(listBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                    }
                }
                onCanceled: listRoot.viewportArea.cancelRubberBand()
                onWheel: function(wheel) {
                    if (!listRoot.viewportArea.handleRubberWheel(listBgMouse, wheel.x, wheel.y, wheel)) {
                        wheel.accepted = false;
                    }
                }
            }

            delegate: Rectangle {
                id: listDelegate
                width: listView.width
                height: 34
                radius: 6
                property bool pooled: false
                property bool suppressColorAnim: false
                readonly property bool isSelected: {
                    if (typeof bridge === "undefined") return false;
                    const _sel = bridge.selectedPaths;
                    return bridge.isSelected(model.path);
                }
                color: listDropTarget.activeDragHover
                       ? (listDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.16))
                       : (isSelected ? appWin.selectedBg : ((!listDelegate.pooled && rowMouse.pressed) ? appWin.pressBg : ((!listDelegate.pooled && rowMouse.containsMouse) ? appWin.hoverBg : "transparent")))
                border.color: listDropTarget.activeDragHover
                              ? (listDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                              : (isSelected ? appWin.selectedBorder : "transparent")
                border.width: listDropTarget.activeDragHover ? 2 : (isSelected ? 1 : 0)
                Behavior on color {
                    enabled: !listDelegate.pooled && !listDelegate.suppressColorAnim
                    ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease }
                }

                ListView.onPooled: {
                    listDelegate.pooled = true;
                    listDelegate.suppressColorAnim = true;
                    listDelegate.opacity = 1.0;
                    listDelegate.scale = 1.0;
                    listDropTarget.resetForPool();
                    listIcon.pooled = true;
                    listProgRing.pooled = true;
                    listInlineRename.resetForPool();
                    rowMouse.dragArmed = false;
                    rowMouse.marqueeArmed = false;
                    rowMouse.suppressNextClick = false;
                    rowMouse.wasMultiOnPress = false;
                }
                ListView.onReused: {
                    listDelegate.opacity = 1.0;
                    listDelegate.scale = 1.0;
                    listDropTarget.resetForPool();
                    rowMouse.dragArmed = false;
                    rowMouse.marqueeArmed = false;
                    rowMouse.suppressNextClick = false;
                    rowMouse.wasMultiOnPress = false;
                    listIcon.pooled = false;
                    listProgRing.pooled = false;
                    listInlineRename.restoreAfterReuse();
                    listDelegate.pooled = false;
                    Qt.callLater(function() {
                        if (listDelegate && !listDelegate.pooled) {
                            listDelegate.suppressColorAnim = false;
                        }
                    });
                }

                FolderDropTarget {
                    id: listDropTarget
                    anchors.fill: parent
                    z: 4
                    enabled: model.isDir === true && typeof bridge !== "undefined" && !bridge.isInTrash
                    appWin: listRoot.appWin
                    viewportArea: listRoot.viewportArea
                    targetPath: model.path || ""
                    enableSpringLoad: model.isDir === true
                    useSpringOpenItem: true
                }

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    height: 1
                    color: appWin.borderSubtle
                    opacity: 0.45
                    visible: !listDelegate.pooled && !isSelected
                }

                RowLayout {
                    visible: !listDelegate.pooled
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        spacing: 8
                        Layout.alignment: Qt.AlignVCenter

                        Item {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            Layout.alignment: Qt.AlignVCenter

                            FileVectorIcon {
                                id: listIcon
                                anchors.centerIn: parent
                                iconKind: model.iconKind
                                iconName: model.iconName ? model.iconName : ""
                                isDir: model.isDir
                                isSymLink: model.isSymLink === true
                                iconSize: 20
                            }

                            ItemProgressRing {
                                id: listProgRing
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: -2
                                ringSize: 12
                                strokeWidth: 2.0
                                fillColor: appWin.accentColor
                                bgColor: appWin.modalBg
                                trackColor: appWin.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.16)
                                progress: {
                                    if (typeof bridge === "undefined") return -1.0;
                                    const _map = bridge.itemProgressMap;
                                    return bridge.itemProgressFor(model.path);
                                }
                            }
                        }

                        Text {
                            id: nameLabel
                            Layout.fillWidth: true
                            maximumLineCount: 1
                            visible: !listInlineRename.visible
                            textFormat: (typeof bridge !== "undefined" && bridge.isSearching) ? Text.RichText : Text.PlainText
                            text: (typeof bridge !== "undefined" && bridge.isSearching)
                                  ? appWin.highlightMatch((model.relativePath || "") !== "" ? model.relativePath : (model.name || ""), bridge.searchQuery)
                                  : (model.name || "")
                            color: appWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: isSelected ? Font.Medium : Font.Normal
                            elide: Text.ElideRight
                            Layout.alignment: Qt.AlignVCenter
                        }

                        InlineRenameField {
                            id: listInlineRename
                            Layout.fillWidth: true
                            Layout.preferredHeight: 24
                            Layout.alignment: Qt.AlignVCenter
                            appWin: listRoot.appWin
                            focusReturnTarget: listRoot.viewportArea
                            viewActive: typeof bridge !== "undefined" && bridge.currentViewMode === 1
                            itemPath: model.path || ""
                            itemName: model.name || ""
                            isDir: model.isDir === true
                        }

                        Rectangle {
                            visible: (model.tag || "") !== ""
                            Layout.preferredWidth: 8
                            Layout.preferredHeight: 8
                            radius: 4
                            Layout.alignment: Qt.AlignVCenter
                            color: listRoot.tagColorMap[model.tag] || "transparent"
                        }
                    }

                    Text {
                        visible: listRoot.showModCol
                        text: model.modified
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        leftPadding: 8
                        Layout.preferredWidth: 132
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: model.isDir ? "—" : model.sizeStr
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        Layout.preferredWidth: 74
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        visible: listRoot.showKindCol
                        text: model.kind ? model.kind : (model.isDir ? "Folder" : "File")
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
                    preventStealing: false
                    enabled: !listDelegate.pooled && !(typeof bridge !== "undefined" && bridge.inlineRenamePath === model.path)
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.ArrowCursor
                    property real pressX: 0
                    property real pressY: 0
                    property bool dragArmed: false
                    property bool marqueeArmed: false
                    property bool suppressNextClick: false
                    property bool wasMultiOnPress: false
                    function isOverIconOrName(mx) {
                        var textW = (nameLabel.contentWidth > 0 ? Math.min(nameLabel.contentWidth, nameLabel.width) : nameLabel.width);
                        var tagW = ((model.tag || "") !== "") ? 18 : 0;
                        var hitRight = 14 + 22 + 8 + textW + tagW;
                        return mx <= hitRight;
                    }
                    onPressed: function(mouse) {
                        listRoot.viewportArea.forceActiveFocus();
                        suppressNextClick = false;
                        marqueeArmed = false;
                        dragArmed = false;
                        if (mouse.source !== Qt.MouseEventNotSynthesized) {
                            wasMultiOnPress = false;
                            return;
                        }
                        if (mouse.button === Qt.LeftButton) {
                            pressX = mouse.x;
                            pressY = mouse.y;
                            if (isOverIconOrName(mouse.x)) {
                                wasMultiOnPress = appWin.handleItemPress(model.path, mouse.button, mouse.modifiers);
                                dragArmed = true;
                            } else {
                                // Blank area of a list row starts rubber-band selection
                                marqueeArmed = true;
                                listRoot.viewportArea.beginRubberBand(rowMouse, mouse.x, mouse.y, mouse.modifiers);
                            }
                        } else {
                            wasMultiOnPress = appWin.handleItemPress(model.path, mouse.button, mouse.modifiers);
                        }
                    }
                    onPositionChanged: function(mouse) {
                        if (marqueeArmed && (pressedButtons & Qt.LeftButton)) {
                            listRoot.viewportArea.updateRubberBand(rowMouse, mouse.x, mouse.y);
                            return;
                        }
                        if (dragArmed && (pressedButtons & Qt.LeftButton)) {
                            if (Math.hypot(mouse.x - pressX, mouse.y - pressY) >= 8) {
                                dragArmed = false;
                                appWin.startItemDrag(model.path, mouse.modifiers, appWin);
                            }
                        }
                    }
                    onReleased: function(mouse) {
                        dragArmed = false;
                        if (marqueeArmed) {
                            marqueeArmed = false;
                            var wasDragged = listRoot.viewportArea.endRubberBand(rowMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                            if (wasDragged) {
                                suppressNextClick = true;
                            }
                        }
                    }
                    onCanceled: {
                        dragArmed = false;
                        if (marqueeArmed) {
                            marqueeArmed = false;
                            listRoot.viewportArea.cancelRubberBand();
                        }
                    }
                    onWheel: function(wheel) {
                        if (!listRoot.viewportArea.handleRubberWheel(rowMouse, wheel.x, wheel.y, wheel)) {
                            wheel.accepted = false;
                        }
                    }
                    onClicked: function(mouse) {
                        if (suppressNextClick) {
                            suppressNextClick = false;
                            return;
                        }
                        listRoot.viewportArea.forceActiveFocus();
                        appWin.handleItemClick(model.path, mouse.button, mouse.modifiers, wasMultiOnPress);
                        if (mouse.button === Qt.RightButton) {
                            var pt = rowMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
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
}
