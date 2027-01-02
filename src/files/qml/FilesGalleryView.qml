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
    Behavior on opacity { NumberAnimation { duration: appWin.motion.viewMs; easing.type: appWin.motion.ease } }

    // Large Gallery Preview Hero
    Rectangle {
        id: galleryHeroCard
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
            readonly property real dpr: Math.max(1.0, Screen.devicePixelRatio || 1.0)
            sourceSize.width: Math.max(120, Math.ceil(width * dpr))
            sourceSize.height: Math.max(120, Math.ceil(height * dpr))
            fillMode: Image.PreserveAspectFit
            source: (galleryRoot.visible && galleryHeroCard.details && galleryHeroCard.details.iconKind === "image" && galleryHeroCard.details.path)
                    ? appWin.fileUrl(galleryHeroCard.details.path)
                    : ""
            visible: Boolean(galleryHeroCard.details && galleryHeroCard.details.iconKind === "image" && status !== Image.Error)
            asynchronous: true
            cache: false
        }

        Column {
            anchors.centerIn: parent
            spacing: 12
            visible: !galleryHeroImg.visible

            FileVectorIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                iconKind: (galleryHeroCard.details && galleryHeroCard.details.iconKind) ? galleryHeroCard.details.iconKind : "file"
                iconName: (galleryHeroCard.details && galleryHeroCard.details.iconName) ? galleryHeroCard.details.iconName : ""
                filePath: (galleryHeroCard.details && galleryHeroCard.details.path) ? galleryHeroCard.details.path : ""
                isDir: galleryHeroCard.details ? (galleryHeroCard.details.isDir === true) : false
                isSymLink: galleryHeroCard.details ? (galleryHeroCard.details.isSymLink === true) : false
                iconSize: 110
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(160, galleryRoot.width - 80)
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: (galleryHeroCard.details && galleryHeroCard.details.name) ? galleryHeroCard.details.name : "Select an item"
                color: appWin.textPrimary
                font.pixelSize: 16
                font.bold: true
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                textFormat: Text.PlainText
                text: {
                    const d = galleryHeroCard.details;
                    if (!d) return "";
                    const parts = [];
                    if (d.kind) parts.push(d.kind);
                    if (d.sizeStr) parts.push(d.sizeStr);
                    return parts.join(" • ");
                }
                color: appWin.textSecondary
                font.pixelSize: 12
            }
        }

        MouseArea {
            id: heroMouse
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: false
            property bool marqueeActive: false
            property bool wasDragged: false
            cursorShape: (galleryHeroCard.details && galleryHeroCard.details.path && galleryHeroCard.details.path !== "")
                         ? Qt.PointingHandCursor : Qt.ArrowCursor
            onPressed: function(mouse) {
                wasDragged = false;
                if (mouse.source !== Qt.MouseEventNotSynthesized) {
                    mouse.accepted = false;
                    return;
                }
                if (mouse.button === Qt.LeftButton) {
                    marqueeActive = true;
                    galleryRoot.viewportArea.beginRubberBand(heroMouse, mouse.x, mouse.y, mouse.modifiers);
                }
            }
            onPositionChanged: function(mouse) {
                if (marqueeActive && (pressedButtons & Qt.LeftButton)) {
                    galleryRoot.viewportArea.updateRubberBand(heroMouse, mouse.x, mouse.y);
                }
            }
            onReleased: function(mouse) {
                if (marqueeActive) {
                    marqueeActive = false;
                    wasDragged = galleryRoot.viewportArea.endRubberBand(heroMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                }
                if (!wasDragged && mouse.button === Qt.LeftButton &&
                    galleryHeroCard.details && galleryHeroCard.details.path && galleryHeroCard.details.path !== "") {
                    appWin.openQuickLook(galleryHeroCard.details.path);
                } else if (mouse.button === Qt.RightButton) {
                    galleryRoot.viewportArea.endRubberBand(heroMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                }
            }
            onCanceled: {
                if (marqueeActive) {
                    marqueeActive = false;
                    galleryRoot.viewportArea.cancelRubberBand();
                }
            }
            onWheel: function(wheel) {
                if (!galleryRoot.viewportArea.handleRubberWheel(heroMouse, wheel.x, wheel.y, wheel)) {
                    wheel.accepted = false;
                }
            }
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
                objectName: "galleryStripList"
                orientation: ListView.Horizontal
                spacing: 10
                keyNavigationEnabled: false
                interactive: false
                reuseItems: true
                model: typeof bridge !== "undefined" ? bridge.fileModel : null

                WheelHandler {
                    target: null
                    blocking: true
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        if (galleryRoot.viewportArea.handleRubberWheel(galleryStripList, event.x, event.y, event)) {
                            event.accepted = true;
                            return;
                        }
                        event.accepted = galleryRoot.viewportArea.scrollFlickableByWheel(galleryStripList, event, "horizontal");
                    }
                }

                TouchScrollHandler {
                    flickable: galleryStripList
                    viewportArea: galleryRoot.viewportArea
                    orientation: "horizontal"
                }

                MouseArea {
                    id: galleryBgMouse
                    x: 0
                    y: 0
                    width: Math.max(galleryStripList.width, galleryStripList.contentWidth)
                    height: Math.max(galleryStripList.height, galleryStripList.contentHeight)
                    z: -1
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: false
                    onPressed: function(mouse) {
                        if (mouse.source !== Qt.MouseEventNotSynthesized) {
                            mouse.accepted = false;
                            return;
                        }
                        if (mouse.button === Qt.LeftButton) {
                            galleryRoot.viewportArea.beginRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.modifiers);
                        }
                    }
                    onPositionChanged: function(mouse) {
                        if (mouse.source === Qt.MouseEventNotSynthesized) {
                            galleryRoot.viewportArea.updateRubberBand(galleryBgMouse, mouse.x, mouse.y);
                        }
                    }
                    onReleased: function(mouse) {
                        if (mouse.source === Qt.MouseEventNotSynthesized) {
                            galleryRoot.viewportArea.endRubberBand(galleryBgMouse, mouse.x, mouse.y, mouse.button, mouse.modifiers);
                        }
                    }
                    onCanceled: galleryRoot.viewportArea.cancelRubberBand()
                    onWheel: function(wheel) {
                        if (!galleryRoot.viewportArea.handleRubberWheel(galleryBgMouse, wheel.x, wheel.y, wheel)) {
                            wheel.accepted = false;
                        }
                    }
                }

                delegate: Rectangle {
                    id: galDelegate
                    width: 70
                    height: 70
                    radius: 6
                    property bool pooled: false
                    property bool suppressColorAnim: false
                    readonly property bool isSelected: {
                        if (typeof bridge === "undefined") return false;
                        const _sel = bridge.selectedPaths;
                        return bridge.isSelected(model.path);
                    }
                    color: galDropTarget.activeDragHover
                           ? (galDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(1.0, 0.27, 0.23, 0.16))
                           : (isSelected ? appWin.selectedBg : ((!galDelegate.pooled && gMouse.containsMouse) ? appWin.hoverBg : "transparent"))
                    border.color: galDropTarget.activeDragHover
                                  ? (galDropTarget.dropAllowed ? appWin.accentColor : "#FF453A")
                                  : (isSelected ? appWin.accentColor : "transparent")
                    border.width: galDropTarget.activeDragHover ? 2 : 1.5
                    Behavior on color {
                        enabled: !galDelegate.pooled && !galDelegate.suppressColorAnim
                        ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease }
                    }

                    ListView.onPooled: {
                        galDelegate.pooled = true;
                        galDelegate.suppressColorAnim = true;
                        galDelegate.opacity = 1.0;
                        galDelegate.scale = 1.0;
                        galDropTarget.resetForPool();
                        galIcon.pooled = true;
                        galProgRing.pooled = true;
                        galInlineRename.resetForPool();
                        gMouse.dragArmed = false;
                        gMouse.wasMultiOnPress = false;
                    }
                    ListView.onReused: {
                        galDelegate.opacity = 1.0;
                        galDelegate.scale = 1.0;
                        galDropTarget.resetForPool();
                        gMouse.dragArmed = false;
                        gMouse.wasMultiOnPress = false;
                        galIcon.pooled = false;
                        galProgRing.pooled = false;
                        galInlineRename.restoreAfterReuse();
                        galDelegate.pooled = false;
                        Qt.callLater(function() {
                            if (galDelegate && !galDelegate.pooled) {
                                galDelegate.suppressColorAnim = false;
                            }
                        });
                    }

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
                        visible: !galDelegate.pooled
                        anchors.centerIn: parent
                        spacing: 4

                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 32
                            height: 32

                            FileVectorIcon {
                                id: galIcon
                                anchors.centerIn: parent
                                iconKind: model.iconKind
                                iconName: model.iconName ? model.iconName : ""
                                filePath: model.path ? model.path : ""
                                isDir: model.isDir
                                isSymLink: model.isSymLink === true
                                iconSize: 32
                            }

                            ItemProgressRing {
                                id: galProgRing
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: -2
                                ringSize: 14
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
                            visible: !galInlineRename.visible
                            textFormat: Text.PlainText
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
                        preventStealing: false
                        enabled: !galDelegate.pooled && !(typeof bridge !== "undefined" && bridge.inlineRenamePath === model.path)
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.ArrowCursor
                        property real pressX: 0
                        property real pressY: 0
                        property bool dragArmed: false
                        property bool wasMultiOnPress: false
                        onPressed: function(mouse) {
                            galleryRoot.viewportArea.forceActiveFocus();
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
