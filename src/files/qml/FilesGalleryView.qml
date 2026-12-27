// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesGalleryView.qml — Large Gallery Showcase + Filmstrip Carousel
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: galleryRoot
    required property var appWin
    required property var viewportArea
    required property bool rubberBandVisible

    property alias galleryStripList: galleryStripList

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
        color: appWin.inputBg
        border.color: appWin.borderSubtle
        border.width: 1

        readonly property var details: typeof bridge !== "undefined" ? bridge.selectedItemDetails : null

        Image {
            id: galleryHeroImg
            anchors.centerIn: parent
            width: Math.max(120, parent.width - 48)
            height: Math.max(120, parent.height - 64)
            fillMode: Image.PreserveAspectFit
            source: (parent.details && parent.details.iconKind === "image" && parent.details.path)
                    ? appWin.fileUrl(parent.details.path)
                    : ""
            visible: parent.details && parent.details.iconKind === "image" && status !== Image.Error
            asynchronous: true
            cache: true
        }

        Column {
            anchors.centerIn: parent
            spacing: 12
            visible: !galleryHeroImg.visible

            FileVectorIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                iconKind: (parent.parent.details && parent.parent.details.iconKind) ? parent.parent.details.iconKind : "file"
                iconName: (parent.parent.details && parent.parent.details.iconName) ? parent.parent.details.iconName : ""
                isDir: parent.parent.details ? (parent.parent.details.isDir === true) : false
                isSymLink: parent.parent.details ? (parent.parent.details.isSymLink === true) : false
                iconSize: 110
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(160, galleryRoot.width - 80)
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                text: (parent.parent.details && parent.parent.details.name) ? parent.parent.details.name : "Select an item"
                color: appWin.textPrimary
                font.pixelSize: 16
                font.bold: true
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: {
                    var d = parent.parent.details;
                    if (!d) return "";
                    var parts = [];
                    if (d.kind) parts.push(d.kind);
                    if (d.sizeStr) parts.push(d.sizeStr);
                    return parts.join(" • ");
                }
                color: appWin.textSecondary
                font.pixelSize: 12
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: Boolean(parent.details && parent.details.path && parent.details.path !== "")
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: appWin.openQuickLook(parent.details.path)
        }
    }

    // Bottom Filmstrip Carousel
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 90
        color: appWin.inspectorBg
        border.color: appWin.borderSubtle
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
                interactive: !galleryRoot.rubberBandVisible
                model: typeof bridge !== "undefined" ? bridge.fileModel : null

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
                            galleryRoot.viewportArea.beginRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.modifiers);
                        }
                    }
                    onPositionChanged: function(mouse) {
                        galleryRoot.viewportArea.updateRubberBand(galleryBgMouse, mouse.x, mouse.y);
                    }
                    onReleased: function(mouse) {
                        galleryRoot.viewportArea.endRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                    }
                }

                delegate: Rectangle {
                    width: 70
                    height: 70
                    radius: 6
                    readonly property bool isSelected: typeof bridge !== "undefined" && (void(bridge.selectedPaths), bridge.isSelected(model.path))
                    color: galDropTarget.activeDragHover
                           ? (galDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.16))
                           : (isSelected ? appWin.selectedBg : (gMouse.containsMouse ? appWin.hoverBg : "transparent"))
                    border.color: galDropTarget.activeDragHover
                                  ? (galDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                                  : (isSelected ? appWin.accentColor : "transparent")
                    border.width: galDropTarget.activeDragHover ? 2 : 1.5

                    FolderDropTarget {
                        id: galDropTarget
                        anchors.fill: parent
                        z: 4
                        enabled: model.isDir === true && typeof bridge !== "undefined" && !bridge.isInTrash
                        appWin: galleryRoot.appWin
                        viewportArea: galleryRoot.viewportArea
                        targetPath: model.path || ""
                        enableSpringLoad: model.isDir === true
                        useSpringOpenItem: true
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 4

                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 32
                            height: 32

                            FileVectorIcon {
                                anchors.centerIn: parent
                                iconKind: model.iconKind
                                iconName: model.iconName ? model.iconName : ""
                                filePath: model.path ? model.path : ""
                                isDir: model.isDir
                                isSymLink: model.isSymLink === true
                                iconSize: 32
                            }

                            ItemProgressRing {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: -2
                                ringSize: 14
                                strokeWidth: 2.0
                                fillColor: appWin.accentColor
                                bgColor: appWin.modalBg
                                trackColor: appWin.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.16)
                                progress: (typeof bridge !== "undefined") ? (void(bridge.itemProgressMap), bridge.itemProgressFor(model.path)) : -1.0
                            }
                        }

                        Text {
                            visible: !galInlineRename.visible
                            text: model.name
                            color: appWin.textPrimary
                            font.pixelSize: 10
                            elide: Text.ElideMiddle
                            width: 60
                            horizontalAlignment: Text.AlignHCenter
                        }

                        InlineRenameField {
                            id: galInlineRename
                            width: 64
                            height: 20
                            appWin: galleryRoot.appWin
                            focusReturnTarget: galleryRoot.viewportArea
                            viewActive: typeof bridge !== "undefined" && bridge.currentViewMode === 3
                            itemPath: model.path || ""
                            itemName: model.name || ""
                            isDir: model.isDir === true
                            horizontalAlign: Text.AlignHCenter
                        }
                    }

                    MouseArea {
                        id: gMouse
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
                            galleryRoot.viewportArea.forceActiveFocus();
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
                            galleryRoot.viewportArea.forceActiveFocus();
                            appWin.handleItemClick(model.path, mouse.button, mouse.modifiers, wasMultiOnPress);
                            if (mouse.button === Qt.RightButton) {
                                var pt = gMouse.mapToItem(appWin.contentItem, mouse.x, mouse.y);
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
}
