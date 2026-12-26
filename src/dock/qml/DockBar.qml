// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DockBar.qml — Tinexus RestInTray (Dynamic Minimized Windows Tray)
// Completely hidden (visible: false, exclusiveZone: 0) when minimizedCount == 0.
// Groups multiple minimized instances of the same app under a single app icon
// with a count badge; hovering a grouped icon opens RestInTrayPopup cleanly.
// ============================================================================
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    objectName: "restInTrayWindow"

    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    readonly property int minCount: (typeof bridge !== "undefined" && bridge) ? bridge.minimizedCount : 0
    readonly property bool showTray: minCount > 0
    readonly property bool autoHidden: showTray && typeof bridge !== "undefined" && bridge && bridge.effectiveAutoHide && bridge.autoHideState === 2

    // Design dimensions derived cleanly from bridge preferences
    readonly property real baseSize: (typeof bridge !== "undefined" && bridge) ? bridge.baseSize : 48.0
    readonly property real chipHeight: Math.max(34.0, Math.min(50.0, baseSize * 0.78))
    readonly property real trayHeight: chipHeight + 14.0
    readonly property real trayRadius: Math.round(trayHeight * 0.34)
    readonly property real botMargin: (typeof bridge !== "undefined" && bridge) ? bridge.dockBotMargin : 14.0
    readonly property real trayWidth: (typeof bridge !== "undefined" && bridge)
        ? (bridge.restInTrayWidth > 0 ? bridge.restInTrayWidth : (bridge.minimizedGroupCount > 0 ? Math.min(width - 48.0, bridge.minimizedGroupCount * (chipHeight + 12.0) + 16.0) : 0.0))
        : 0.0
    property real cachedTrayWidth: 0.0
    readonly property real effectiveTrayWidth: trayWidth > 1.0 ? trayWidth : cachedTrayWidth
    readonly property real trayX: Math.round((width - effectiveTrayWidth) * 0.5)
    readonly property real trayY: Math.round(height - trayHeight - botMargin)

    property real trayOpacity: 0.0
    property real traySlideY: 18.0
    property int hoveredChipIndex: -1

    width: Screen.desktopAvailableWidth > 0 ? Screen.desktopAvailableWidth : 1920
    height: trayHeight + botMargin + 56.0
    color: "transparent"
    flags: Qt.FramelessWindowHint

    function syncRegions() {
        if (typeof dockWindow === "undefined" || !dockWindow) return;
        const blurActive = (rootWindow.showTray || rootWindow.trayOpacity > 0.02) &&
                           rootWindow.effectiveTrayWidth > 1.0 &&
                           rootWindow.trayOpacity > 0.02;
        const inputActive = rootWindow.showTray && !rootWindow.autoHidden && blurActive;
        if (!blurActive) {
            dockWindow.updateInputRegion(0, 0, 0, 0);
            if (typeof dockWindow.updateBlurRegion === "function") {
                dockWindow.updateBlurRegion(0, 0, 0, 0, 0.0, false);
            }
            return;
        }
        const rx = Math.max(0, Math.floor(rootWindow.trayX));
        const ry = Math.max(0, Math.floor(rootWindow.trayY + rootWindow.traySlideY));
        const rw = Math.max(1, Math.ceil(rootWindow.effectiveTrayWidth));
        const rh = Math.max(1, Math.ceil(rootWindow.trayHeight));
        if (inputActive) {
            dockWindow.updateInputRegion(rx, ry, rw, rh);
        } else {
            dockWindow.updateInputRegion(0, 0, 0, 0);
        }
        if (typeof dockWindow.updateBlurRegion === "function") {
            dockWindow.updateBlurRegion(rx, ry, rw, rh, rootWindow.trayRadius, true);
        }
    }

    function updateGeometryToBridge() {
        if (typeof bridge !== "undefined" && bridge) {
            bridge.updateLayout(width);
            bridge.updateScreenGeometry(
                width,
                Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight : 1080,
                Screen.virtualX !== undefined ? Screen.virtualX : 0,
                Screen.virtualY !== undefined ? Screen.virtualY : 0
            );
        }
    }

    onWidthChanged: { updateGeometryToBridge(); syncRegions(); }
    onHeightChanged: syncRegions()
    onTrayWidthChanged: {
        if (trayWidth > 1.0) cachedTrayWidth = trayWidth;
        syncRegions();
    }
    onTrayXChanged: syncRegions()
    onTrayYChanged: syncRegions()
    onTraySlideYChanged: syncRegions()
    onTrayOpacityChanged: syncRegions()
    onAutoHiddenChanged: {
        if (autoHidden) {
            hoveredChipIndex = -1;
            showAnim.stop();
            idleHideAnim.restart();
        } else if (showTray) {
            idleHideAnim.stop();
            showAnim.restart();
        }
        syncRegions();
    }
    onShowTrayChanged: {
        if (showTray && !autoHidden) {
            idleHideAnim.stop();
            showAnim.restart();
        } else if (showTray && autoHidden) {
            hoveredChipIndex = -1;
            showAnim.stop();
            idleHideAnim.stop();
            trayOpacity = 0.0;
            traySlideY = rootWindow.trayHeight + rootWindow.botMargin + 12.0;
        } else {
            hoveredChipIndex = -1;
            showAnim.stop();
            if (trayOpacity > 0.01) {
                idleHideAnim.restart();
            } else {
                idleHideAnim.stop();
                trayOpacity = 0.0;
                traySlideY = rootWindow.trayHeight + rootWindow.botMargin + 12.0;
            }
        }
        syncRegions();
    }

    Component.onCompleted: {
        updateGeometryToBridge();
        if (trayWidth > 1.0) cachedTrayWidth = trayWidth;
        if (showTray && !autoHidden) {
            trayOpacity = 1.0;
            traySlideY = 0.0;
        } else {
            trayOpacity = 0.0;
            traySlideY = rootWindow.trayHeight + rootWindow.botMargin + 12.0;
        }
        syncRegions();
    }

    ParallelAnimation {
        id: showAnim
        NumberAnimation {
            target: rootWindow
            property: "trayOpacity"
            to: 1.0
            duration: 180
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: rootWindow
            property: "traySlideY"
            to: 0.0
            duration: 210
            easing.type: Easing.OutCubic
        }
    }

    ParallelAnimation {
        id: idleHideAnim
        NumberAnimation {
            target: rootWindow
            property: "trayOpacity"
            to: 0.0
            duration: 160
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: rootWindow
            property: "traySlideY"
            to: rootWindow.trayHeight + rootWindow.botMargin + 12.0
            duration: 180
            easing.type: Easing.InCubic
        }
    }

    Item {
        id: trayContainer
        x: rootWindow.trayX
        y: rootWindow.trayY + rootWindow.traySlideY
        width: Math.max(1, rootWindow.effectiveTrayWidth)
        height: rootWindow.trayHeight
        opacity: rootWindow.trayOpacity
        visible: opacity > 0.01

        HoverHandler {
            onHoveredChanged: {
                if (typeof bridge !== "undefined" && bridge) {
                    bridge.setTrayContainerHovered(hovered);
                }
            }
        }

        JellyFluid {
            id: trayGlass
            anchors.fill: parent
            materialType: "capsule"
            jellyStyleV1: true
            elevation: 1
            darkMode: rootWindow.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: rootWindow.trayRadius
            shadowEnabled: true
        }

        Row {
            id: trayRow
            anchors.centerIn: parent
            spacing: 8

            Repeater {
                id: groupedRepeater
                model: (typeof bridge !== "undefined" && bridge && bridge.minimizedGroups) ? bridge.minimizedGroups : []

                delegate: Rectangle {
                    id: chip
                    readonly property bool chipHovered: rootWindow.hoveredChipIndex === index
                    readonly property int instCount: (modelData && modelData.count > 0) ? modelData.count : 1
                    readonly property real targetW: (modelData && modelData.slotWidth > 0) ? modelData.slotWidth : (rootWindow.chipHeight + 4.0)
                    readonly property real targetH: (modelData && modelData.slotHeight > 0) ? modelData.slotHeight : rootWindow.chipHeight
                    readonly property real iconDim: (modelData && modelData.iconSize > 0) ? modelData.iconSize : Math.max(22, targetH - 12)
                    readonly property string winTitle: (modelData && modelData.title) ? modelData.title : ((modelData && modelData.displayName) ? modelData.displayName : "Window")
                    readonly property string appName: (modelData && modelData.displayName) ? modelData.displayName : winTitle
                    readonly property string appIconUrl: (modelData && modelData.iconUrl) ? modelData.iconUrl : ""
                    readonly property real primaryHandle: (modelData && modelData.primaryHandleId) ? modelData.primaryHandleId : 0

                    width: targetW
                    height: targetH
                    // Concentric with DockBar capsule (capsuleR - verticalPad)
                    radius: Math.max(4, Math.round(rootWindow.trayRadius - (rootWindow.trayHeight - targetH) * 0.5))
                    anchors.verticalCenter: parent.verticalCenter

                    color: chipMouse.pressed
                        ? rootWindow.pal.pressedFill
                        : (chipHovered ? rootWindow.pal.hoverFill : rootWindow.pal.glassRowBg)
                    border.color: chipHovered ? rootWindow.acc.primary : rootWindow.pal.glassRowBorder
                    border.width: 1
                    scale: chipHovered ? 1.07 : 1.0

                    Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
                    Behavior on border.color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }
                    Behavior on scale { SpringAnimation { spring: 6.0; damping: 0.84; epsilon: 0.002 } }

                    // Subtle inline title tooltip for single-instance hovered icons
                    Rectangle {
                        id: singleTooltip
                        visible: chip.chipHovered && chip.instCount <= 1 && (typeof bridge === "undefined" || !bridge || bridge.showHoverTitle)
                        x: Math.round((parent.width - width) * 0.5)
                        y: -34
                        width: Math.min(200, tooltipText.implicitWidth + 18)
                        height: 24
                        radius: 8
                        color: rootWindow.pal.bgCard
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        z: 10

                        Text {
                            id: tooltipText
                            anchors.centerIn: parent
                            width: Math.min(implicitWidth, 182)
                            text: chip.winTitle
                            color: rootWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                    }

                    Item {
                        width: chip.iconDim
                        height: chip.iconDim
                        anchors.centerIn: parent

                        Image {
                            id: appIcon
                            anchors.fill: parent
                            source: chip.appIconUrl
                            sourceSize.width: Math.round(chip.iconDim * 2)
                            sourceSize.height: Math.round(chip.iconDim * 2)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            visible: source.toString().length > 0 && status === Image.Ready
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: Math.round(chip.iconDim * 0.25)
                            visible: !appIcon.visible
                            color: rootWindow.acc.selected_tint
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: chip.appName.substring(0, 1).toUpperCase()
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: Math.max(12, Math.round(chip.iconDim * 0.48))
                                font.weight: Font.Bold
                            }
                        }
                    }

                    // Multi-instance count badge (tucked neatly inside capsule margin, clear of icon)
                    Rectangle {
                        id: countBadge
                        visible: chip.instCount > 1 && (typeof bridge === "undefined" || !bridge || bridge.showIndicators)
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: -3
                        anchors.rightMargin: -3
                        width: Math.max(16, badgeLabel.implicitWidth + 7)
                        height: 16
                        radius: 8
                        color: rootWindow.acc.primary
                        border.color: rootWindow.isDark ? "#191816" : "#FFFFFF"
                        border.width: 1.5
                        z: 5

                        Text {
                            id: badgeLabel
                            anchors.centerIn: parent
                            text: String(chip.instCount)
                            color: rootWindow.acc.btn_text
                            font.family: "Inter"
                            font.pixelSize: 9
                            font.weight: Font.Bold
                        }
                    }

                    function screenAnchorCenterX() {
                        const pos = chip.mapToItem(null, chip.width * 0.5, 0);
                        return pos.x;
                    }
                    function screenAnchorTopY() {
                        const availH = Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight : 1080;
                        return availH - rootWindow.height + rootWindow.trayY;
                    }

                    MouseArea {
                        id: chipMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        cursorShape: Qt.PointingHandCursor
                        onEntered: {
                            rootWindow.hoveredChipIndex = index;
                            if (typeof bridge !== "undefined" && bridge) {
                                bridge.onTrayGroupHovered(index, chip.screenAnchorCenterX(), chip.screenAnchorTopY());
                            }
                        }
                        onExited: {
                            if (rootWindow.hoveredChipIndex === index) {
                                rootWindow.hoveredChipIndex = -1;
                            }
                            if (typeof bridge !== "undefined" && bridge) {
                                bridge.onTrayHoverExited();
                            }
                        }
                        onClicked: function(mouse) {
                            if (typeof bridge !== "undefined" && bridge) {
                                if (mouse.button === Qt.MiddleButton && chip.instCount === 1 && chip.primaryHandle > 0) {
                                    bridge.closeMinimizedByHandle(chip.primaryHandle);
                                } else {
                                    bridge.onTrayGroupClicked(index, chip.screenAnchorCenterX(), chip.screenAnchorTopY());
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
