// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AltTabHudWindow.qml — Dual-Style Window Switcher ("Live grid" & "Jelly stage")
// Supports up to 32 windows (+overflow indicator), live SHM previews with icon
// fallback, single OS hover close control, zero panel wobble, and deterministic
// open/close animation cancellation.
// ============================================================================
import QtQuick
import QtQuick.Window
import QtQuick.Effects
import "../../common/qml"

Window {
    id: hudWindow

    readonly property var entries: (typeof bridge !== "undefined" && bridge && bridge.alttabEntries) ? bridge.alttabEntries : []
    readonly property int itemCount: Math.min(32, entries.length)
    readonly property int totalCount: (typeof bridge !== "undefined" && bridge && bridge.alttabTotalCount > itemCount)
                                      ? bridge.alttabTotalCount : itemCount
    readonly property int overflowCount: Math.max(0, totalCount - itemCount)
    readonly property int activeIndex: (typeof bridge !== "undefined" && bridge && itemCount > 0)
                                       ? Math.max(0, Math.min(itemCount - 1, bridge.alttabIndex)) : 0
    readonly property string activeStyle: (typeof bridge !== "undefined" && bridge && bridge.alttabStyle === "stage")
                                          ? "stage" : "grid"
    readonly property bool isStage: activeStyle === "stage"
    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)
    readonly property bool reducedMotion: (typeof bridge !== "undefined" && bridge && bridge.reducedMotion) ? true : false

    // Allows test harnesses to preview hover close button cleanly without synthetic mouse warp
    property int debugHoverIndex: -1
    property real cardScale: 0.94
    property real cardOffsetY: 10.0

    // ── Grid metrics ────────────────────────────────────────────────────────
    readonly property int tileCaptionGap: 6
    readonly property int tileCaptionH: 18
    readonly property int tileOuterRadius: 14
    readonly property int gridGap: 14
    readonly property int gridPad: 20
    readonly property int headerH: 26
    readonly property int footerH: 30
    readonly property int maxPanelW: Math.max(400, Math.min(width - 64, 1400))
    readonly property int maxPanelH: Math.max(260, Math.min(height - 96, 680))
    readonly property int gridCols: {
        if (itemCount <= 1) return 1;
        if (itemCount <= 4) return itemCount;
        if (itemCount === 5) return (maxPanelW >= 960) ? 5 : 3;
        if (itemCount <= 6) return 3;
        if (itemCount <= 8) return 4;
        if (itemCount <= 9) return 3;
        return 5;
    }
    readonly property int gridRows: Math.max(1, Math.ceil(itemCount / Math.max(1, gridCols)))
    readonly property int gridTileW: {
        const avail = maxPanelW - gridPad * 2 - Math.max(0, gridCols - 1) * gridGap;
        const cap = (gridCols <= 3) ? 248 : ((gridCols === 4) ? 216 : 196);
        return Math.max(136, Math.min(cap, Math.floor(avail / Math.max(1, gridCols))));
    }
    readonly property int gridTileH: Math.round(gridTileW * 0.60) + tileCaptionGap + tileCaptionH
    readonly property int gridContentW: gridCols * gridTileW + Math.max(0, gridCols - 1) * gridGap
    readonly property int gridContentH: gridRows * gridTileH + Math.max(0, gridRows - 1) * gridGap
    readonly property int gridViewportMaxH: maxPanelH - gridPad * 2 - headerH - footerH - 16
    readonly property int gridViewportH: Math.min(gridContentH, Math.max(140, gridViewportMaxH))
    readonly property int gridCardWidth: Math.max(400, Math.min(maxPanelW, gridContentW + gridPad * 2))
    readonly property int gridCardHeight: Math.min(maxPanelH, gridViewportH + gridPad * 2 + headerH + footerH + 16)

    // ── Jelly stage metrics (non-overlapping cards when they fit; clipped whole-tile otherwise) ─
    readonly property int stagePad: 22
    readonly property int stageSideMargin: 14
    readonly property int stagePairGap: 18
    readonly property int stageCardGap: 14
    readonly property real stagePairSideScale: 0.84
    readonly property int stageMaxAreaW: Math.max(240, maxPanelW - stagePad * 2)
    readonly property int stageCenterW: {
        const base = Math.min(344, Math.max(248, Math.floor(maxPanelW * 0.34)));
        if (itemCount === 2) {
            const maxPairCtr = Math.floor((stageMaxAreaW - stageSideMargin * 2 - stagePairGap) / (1.0 + stagePairSideScale));
            return Math.max(140, Math.min(base, maxPairCtr));
        }
        return Math.max(180, Math.min(base, stageMaxAreaW - stageSideMargin * 2));
    }
    readonly property int stageCenterH: Math.round(stageCenterW * 0.58) + tileCaptionGap + tileCaptionH
    readonly property int stageViewportH: stageCenterH + 22
    readonly property int stageStripH: 48
    readonly property real stageStrideNoOverlap1: stageCenterW * (1.0 + 0.78) * 0.5 + stageCardGap
    readonly property real stageStrideNoOverlap2: stageCenterW * (0.78 + 0.56) * 0.5 + stageCardGap
    readonly property int stageMaxSideOff: {
        if (itemCount <= 1) return 0;
        if (itemCount <= 3) return 1;
        // Show ±2 cards only when all 5 fit cleanly with no overlap
        const needFor2 = Math.ceil(2.0 * (stageStrideNoOverlap1 + stageStrideNoOverlap2) + stageCenterW * 0.56 + stageSideMargin * 2);
        return (stageMaxAreaW >= needFor2) ? 2 : 1;
    }
    readonly property real stageStride: {
        if (itemCount <= 2) return 0.0;
        const pref = (stageMaxSideOff >= 2) ? Math.max(stageStrideNoOverlap1, stageStrideNoOverlap2) : stageStrideNoOverlap1;
        const outerScale = Math.max(0.56, 1.0 - stageMaxSideOff * 0.22);
        const maxFit = (stageMaxAreaW - stageSideMargin * 2 - stageCenterW * outerScale) / (2.0 * stageMaxSideOff);
        return Math.max(60.0, Math.min(pref, maxFit));
    }
    readonly property int stageCardWidth: {
        let contentW = stageCenterW;
        if (itemCount === 2) {
            contentW = Math.ceil(stageCenterW * (1.0 + stagePairSideScale) + stagePairGap);
        } else if (itemCount >= 3) {
            const outerScale = Math.max(0.56, 1.0 - stageMaxSideOff * 0.22);
            contentW = Math.ceil(2.0 * stageMaxSideOff * stageStride + stageCenterW * outerScale);
        }
        const desired = contentW + stageSideMargin * 2 + stagePad * 2 + (itemCount <= 1 ? 48 : 16);
        return Math.max(420, Math.min(maxPanelW, desired));
    }
    readonly property int stageCardHeight: Math.min(maxPanelH, stagePad * 2 + stageViewportH + stageStripH + footerH + 12)

    function stageSlotCenterDelta(idx) {
        if (itemCount <= 1) return 0.0;
        if (itemCount === 2) {
            const s0 = (activeIndex === 0) ? 1.0 : stagePairSideScale;
            const s1 = (activeIndex === 1) ? 1.0 : stagePairSideScale;
            const w0 = stageCenterW * s0;
            const w1 = stageCenterW * s1;
            const pairW = w0 + stagePairGap + w1;
            return (idx === 0) ? (-pairW * 0.5 + w0 * 0.5) : (pairW * 0.5 - w1 * 0.5);
        }
        return shortestOffset(idx, activeIndex, itemCount) * stageStride;
    }

    function stageSlotScaleFor(idx) {
        if (itemCount <= 1) return 1.0;
        if (itemCount === 2) return (idx === activeIndex) ? 1.0 : stagePairSideScale;
        const absOff = Math.abs(shortestOffset(idx, activeIndex, itemCount));
        return Math.max(0.56, 1.0 - absOff * 0.22);
    }

    function stageSlotVisibleFor(idx) {
        if (itemCount <= 2) return true;
        return Math.abs(shortestOffset(idx, activeIndex, itemCount)) <= (stageMaxSideOff + 0.05);
    }

    readonly property int cardWidth: isStage ? stageCardWidth : gridCardWidth
    readonly property int cardHeight: isStage ? stageCardHeight : gridCardHeight

    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    readonly property bool hudOpen: typeof bridge !== "undefined" && bridge && bridge.alttabVisible && itemCount > 0
    property real fadeOpacity: 0.0

    visible: fadeOpacity > 0.01 || hudOpen

    function syncBackdropBlur() {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.syncAltTabBlur === "function") {
            const en = hudWindow.visible && (hudWindow.hudOpen || closeAnim.running);
            const bx = Math.max(0, Math.round((hudWindow.width - hudWindow.cardWidth) * 0.5));
            const by = Math.max(0, Math.round((hudWindow.height - hudWindow.cardHeight) * 0.5));
            bridge.syncAltTabBlur(en, bx, by, hudWindow.cardWidth, hudWindow.cardHeight, hudWindow.fadeOpacity);
        }
    }

    function entryAppName(entry) {
        if (!entry) return "";
        if (entry.appName && entry.appName.length > 0) return entry.appName;
        if (!entry.appId || entry.appId.length === 0) return "Window";
        var s = String(entry.appId);
        if (s.toLowerCase().endsWith(".desktop")) s = s.slice(0, -8);
        s = s.replace(/[-_]+/g, " ").trim();
        if (s.length === 0) return "Window";
        return s.replace(/\b\w/g, function(ch) { return ch.toUpperCase(); });
    }

    function activeEntry() {
        if (itemCount <= 0 || activeIndex < 0 || activeIndex >= entries.length) return null;
        return entries[activeIndex];
    }

    function shortestOffset(idx, center, count) {
        if (count <= 1) return 0;
        var diff = idx - center;
        var half = count * 0.5;
        while (diff > half) diff -= count;
        while (diff < -half) diff += count;
        // For even count with diff == +half, keep consistent side
        return diff;
    }

    onVisibleChanged: {
        console.info("[AltTab-QML] visibleChanged visible=" + visible
                     + " hudOpen=" + hudOpen
                     + " fadeOpacity=" + fadeOpacity.toFixed(3)
                     + " itemCount=" + itemCount
                     + " style=" + activeStyle);
        syncBackdropBlur();
    }
    function ensureActiveVisible() {
        if (itemCount <= 0) return;
        if (!isStage && gridFlick.contentHeight > gridFlick.height) {
            const row = Math.floor(activeIndex / Math.max(1, gridCols));
            const top = row * (gridTileH + gridGap);
            const bottom = top + gridTileH;
            if (top < gridFlick.contentY) {
                gridFlick.contentY = Math.max(0, top);
            } else if (bottom > gridFlick.contentY + gridFlick.height) {
                gridFlick.contentY = Math.min(Math.max(0, gridFlick.contentHeight - gridFlick.height), bottom - gridFlick.height);
            }
        } else if (isStage && stripFlick.contentWidth > stripFlick.width) {
            const pitch = 34 + 8;
            const left = 8 + activeIndex * pitch;
            const right = left + 38;
            if (left < stripFlick.contentX) {
                stripFlick.contentX = Math.max(0, left - 8);
            } else if (right > stripFlick.contentX + stripFlick.width) {
                stripFlick.contentX = Math.min(Math.max(0, stripFlick.contentWidth - stripFlick.width), right - stripFlick.width + 8);
            }
        }
    }

    onActiveIndexChanged: Qt.callLater(ensureActiveVisible)

    onWidthChanged: syncBackdropBlur()
    onHeightChanged: syncBackdropBlur()
    onCardWidthChanged: syncBackdropBlur()
    onCardHeightChanged: syncBackdropBlur()

    onHudOpenChanged: {
        console.info("[AltTab-QML] hudOpenChanged hudOpen=" + hudOpen
                     + " visible=" + visible
                     + " fadeOpacity=" + fadeOpacity.toFixed(3)
                     + " itemCount=" + itemCount
                     + " style=" + activeStyle);
        if (hudOpen) {
            closeAnim.stop();
            openAnim.restart();
        } else {
            openAnim.stop();
            if (fadeOpacity > 0.01) {
                closeAnim.restart();
            } else {
                closeAnim.stop();
                fadeOpacity = 0.0;
                cardScale = 0.94;
                cardOffsetY = 10.0;
            }
        }
        syncBackdropBlur();
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 1.0
            duration: hudWindow.reducedMotion ? 1 : 120
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "cardScale"
            to: 1.0
            duration: hudWindow.reducedMotion ? 1 : 140
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "cardOffsetY"
            to: 0.0
            duration: hudWindow.reducedMotion ? 1 : 140
            easing.type: Easing.OutCubic
        }
        onFinished: {
            if (!hudWindow.hudOpen) {
                hudWindow.fadeOpacity = 0.0;
                hudWindow.cardScale = 0.94;
                hudWindow.cardOffsetY = 10.0;
                hudWindow.syncBackdropBlur();
            }
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 0.0
            duration: hudWindow.reducedMotion ? 1 : 95
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "cardScale"
            to: 0.97
            duration: hudWindow.reducedMotion ? 1 : 95
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "cardOffsetY"
            to: 6.0
            duration: hudWindow.reducedMotion ? 1 : 95
            easing.type: Easing.InCubic
        }
        onFinished: {
            console.info("[AltTab-QML] closeAnim.onFinished hudOpen=" + hudWindow.hudOpen
                         + " fadeOpacity=" + hudWindow.fadeOpacity.toFixed(3)
                         + " visible=" + hudWindow.visible);
            if (!hudWindow.hudOpen) {
                hudWindow.fadeOpacity = 0.0;
                hudWindow.cardScale = 0.94;
                hudWindow.cardOffsetY = 10.0;
                hudWindow.syncBackdropBlur();
            }
        }
    }

    // Reusable switcher card: preview fills strictly up to border inner edge
    // (innerRadius = outerRadius - borderW) with title caption centered below the border.
    component SwitcherTile: Item {
        id: tile
        property var entryData: null
        property int tileIndex: 0
        property bool isSelected: false
        property bool showHoverForce: false
        property bool slotModeActive: true
        property int titlePixelSize: 11
        property int previewZOrder: 100
        property real previewClipLeft: 0.0
        property real previewClipRight: 0.0
        property real previewRadiusScale: 1.0
        property bool previewHighRate: false
        property Item previewClipItem: null
        signal tileHovered(int idx)
        signal tileClicked(int idx)
        signal closeClicked(string windowId)

        readonly property string appName: hudWindow.entryAppName(entryData)
        readonly property string cardLabel: (entryData && entryData.title && entryData.title.length > 0)
                                            ? entryData.title
                                            : (appName.length > 0 ? appName : "Window")
        readonly property string winId: (entryData && entryData.windowId) ? entryData.windowId : ""
        readonly property string iconSrc: (entryData && entryData.iconUrl) ? entryData.iconUrl : ""
        readonly property bool isMinimized: !!(entryData && entryData.isMinimized)
        readonly property bool isHovered: showHoverForce || tileMouse.containsMouse || closeMouse.containsMouse

        // Single source of truth shared by preview, hole mask, and border overlay
        readonly property int outerRadius: hudWindow.tileOuterRadius
        readonly property int borderW: isSelected ? 2 : 1
        readonly property real cardInset: borderW
        readonly property real innerRadius: Math.max(0, outerRadius - cardInset)
        readonly property real previewH: Math.max(24, height - hudWindow.tileCaptionGap - hudWindow.tileCaptionH)

        readonly property int liveThumbRev: (typeof bridge !== "undefined" && bridge && bridge.thumbRevs && winId.length > 0)
                                            ? (bridge.thumbRevs[winId] || 0) : 0
        readonly property int liveThumbEpoch: (typeof bridge !== "undefined" && bridge) ? bridge.thumbEpoch : 0

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: tile.tileHovered(tile.tileIndex)
            onClicked: tile.tileClicked(tile.tileIndex)
        }

        // Card preview frame (fills up to border inner edge, zero light gap!)
        Item {
            id: previewFrame
            x: 0
            y: 0
            width: parent.width
            height: tile.previewH
            readonly property bool useLiveGpuHole: (typeof bridge !== "undefined" && bridge && bridge.livePreviewGpuActive) &&
                                                   tile.winId.length > 0 && tile.slotModeActive &&
                                                   hudWindow.hudOpen && !tile.isMinimized

            Rectangle {
                anchors.fill: parent
                radius: tile.outerRadius
                visible: !previewFrame.useLiveGpuHole
                color: {
                    const base = hudWindow.isDark ? Qt.rgba(24/255, 26/255, 32/255, 0.96) : Qt.rgba(240/255, 242/255, 246/255, 0.97);
                    if (tile.isSelected) return Qt.tint(base, Qt.rgba(hudWindow.acc.primary.r, hudWindow.acc.primary.g, hudWindow.acc.primary.b, hudWindow.isDark ? 0.22 : 0.16));
                    if (tile.isHovered) return Qt.tint(base, hudWindow.pal.hoverFill);
                    return base;
                }
            }

            // Live preview slot fills strictly to cardInset with exact innerRadius
            Item {
                id: tileLiveSlot
                anchors.fill: parent
                anchors.margins: tile.cardInset
                visible: previewFrame.useLiveGpuHole

                function syncReg() {
                    if (typeof bridge === "undefined" || !bridge ||
                        typeof bridge.registerPreviewItem !== "function") return;
                    if (previewFrame.useLiveGpuHole && tile.winId.length > 0 && tile.slotModeActive) {
                        bridge.registerPreviewItem(
                            tileLiveSlot,
                            tile.winId,
                            tile.innerRadius * tile.previewRadiusScale,
                            false,
                            tile.previewHighRate || tile.isSelected,
                            tile.previewZOrder,
                            "alttab",
                            tile.previewClipItem,
                            tile.previewClipLeft,
                            tile.previewClipRight);
                    } else {
                        bridge.unregisterPreviewItem(tileLiveSlot);
                    }
                }
                onVisibleChanged: syncReg()
                Connections {
                    target: tile
                    function onPreviewClipLeftChanged() { tileLiveSlot.syncReg(); }
                    function onPreviewClipRightChanged() { tileLiveSlot.syncReg(); }
                    function onPreviewZOrderChanged() { tileLiveSlot.syncReg(); }
                    function onIsSelectedChanged() { tileLiveSlot.syncReg(); }
                    function onSlotModeActiveChanged() { tileLiveSlot.syncReg(); }
                    function onWinIdChanged() { tileLiveSlot.syncReg(); }
                    function onPreviewHighRateChanged() { tileLiveSlot.syncReg(); }
                    function onPreviewClipItemChanged() { tileLiveSlot.syncReg(); }
                    function onInnerRadiusChanged() { tileLiveSlot.syncReg(); }
                    function onPreviewRadiusScaleChanged() { tileLiveSlot.syncReg(); }
                }
                Component.onCompleted: syncReg()
                Component.onDestruction: {
                    if (typeof bridge !== "undefined" && bridge &&
                        typeof bridge.unregisterPreviewItem === "function") {
                        bridge.unregisterPreviewItem(tileLiveSlot);
                    }
                }
            }

            Item {
                id: tileThumbWrap
                anchors.fill: parent
                anchors.margins: tile.cardInset
                clip: true
                visible: !previewFrame.useLiveGpuHole

                Image {
                    id: tileThumb
                    anchors.fill: parent
                    asynchronous: false
                    cache: false
                    smooth: true
                    fillMode: Image.PreserveAspectFit
                    source: (!previewFrame.useLiveGpuHole && hudWindow.visible && tile.slotModeActive &&
                             tile.liveThumbRev > 0 && tile.winId.length > 0)
                            ? ("image://windowthumb/" + tile.winId + "?rev=" + tile.liveThumbRev + "_" + tile.liveThumbEpoch)
                            : ""
                    visible: source.toString().length > 0 && status === Image.Ready && implicitWidth > 4
                }

                Image {
                    id: tileIconFallback
                    anchors.centerIn: parent
                    width: Math.min(48, Math.round(parent.height * 0.44))
                    height: width
                    sourceSize.width: 96
                    sourceSize.height: 96
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    source: tile.iconSrc
                    visible: !tileThumb.visible && source.toString().length > 0 && status === Image.Ready
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(48, Math.round(parent.height * 0.44))
                    height: width
                    radius: Math.round(width * 0.28)
                    visible: !tileThumb.visible && !tileIconFallback.visible
                    color: tile.isSelected ? hudWindow.acc.selected_tint : hudWindow.pal.hoverFill
                    border.color: hudWindow.pal.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: tile.cardLabel.substring(0, 1).toUpperCase()
                        color: hudWindow.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Math.max(14, Math.round(parent.height * 0.42))
                        font.weight: Font.Bold
                    }
                }

                // Corner app icon badge when SHM thumbnail preview is active
                Rectangle {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 5
                    width: 22
                    height: 22
                    radius: 6
                    visible: tileThumb.visible && tile.iconSrc.length > 0
                    color: hudWindow.isDark ? Qt.rgba(16 / 255, 16 / 255, 18 / 255, 0.80) : Qt.rgba(1, 1, 1, 0.88)
                    border.color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12)
                    border.width: 1

                    Image {
                        anchors.fill: parent
                        anchors.margins: 3
                        sourceSize.width: 48
                        sourceSize.height: 48
                        fillMode: Image.PreserveAspectFit
                        source: tile.iconSrc
                    }
                }
            }

            // Crisp border rendered above preview so inner rounded corners never show an AA fringe
            Rectangle {
                anchors.fill: parent
                z: 6
                radius: tile.outerRadius
                color: "transparent"
                border.color: tile.isSelected
                              ? hudWindow.acc.primary
                              : (tile.isHovered
                                 ? (hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.36) : Qt.rgba(0, 0, 0, 0.28))
                                 : (hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.18)))
                border.width: tile.borderW
                Behavior on border.color { ColorAnimation { duration: 90 } }
            }

            // Single OS-style close button (appears on hover only; no minimize or maximize)
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: tile.cardInset + 6
                anchors.rightMargin: tile.cardInset + 6
                width: 22
                height: 22
                radius: 11
                z: 7
                visible: tile.isHovered && tile.winId.length > 0
                color: closeMouse.containsMouse ? "#DC2626" : "#EF4444"
                border.color: Qt.rgba(1, 1, 1, closeMouse.containsMouse ? 0.55 : 0.30)
                border.width: 1

                Canvas {
                    anchors.centerIn: parent
                    width: 10
                    height: 10
                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = "#FFFFFF";
                        ctx.lineWidth = 1.8;
                        ctx.lineCap = "round";
                        ctx.beginPath();
                        ctx.moveTo(2, 2);
                        ctx.lineTo(8, 8);
                        ctx.moveTo(8, 2);
                        ctx.lineTo(2, 8);
                        ctx.stroke();
                    }
                }

                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (tile.winId.length > 0) {
                            tile.closeClicked(tile.winId);
                        }
                    }
                }
            }
        }

        // Window title caption cleanly below the card border, elided strictly within visible width
        Item {
            id: titleRow
            x: Math.max(0, tile.previewClipLeft)
            width: Math.max(0, tile.width - Math.max(0, tile.previewClipLeft) - Math.max(0, tile.previewClipRight))
            y: previewFrame.height + hudWindow.tileCaptionGap
            height: hudWindow.tileCaptionH
            clip: true

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                maximumLineCount: 1
                text: tile.cardLabel
                color: tile.isSelected
                       ? hudWindow.pal.textPrimary
                       : Qt.rgba(Qt.color(hudWindow.pal.textPrimary).r,
                                 Qt.color(hudWindow.pal.textPrimary).g,
                                 Qt.color(hudWindow.pal.textPrimary).b, 0.86)
                font.family: "Inter"
                font.pixelSize: tile.titlePixelSize
                font.weight: tile.isSelected ? Font.DemiBold : Font.Normal
            }
        }
    }

    Item {
        id: hudCard
        objectName: "altTabHudCard"
        anchors.centerIn: parent
        width: hudWindow.cardWidth
        height: hudWindow.cardHeight
        opacity: hudWindow.fadeOpacity
        scale: hudWindow.reducedMotion ? 1.0 : hudWindow.cardScale
        transform: Translate { y: hudWindow.reducedMotion ? 0.0 : hudWindow.cardOffsetY }

        readonly property bool liveGpuOn: (typeof bridge !== "undefined" && bridge && bridge.livePreviewGpuActive === true)

        // Outer soft shadow masked strictly OUTSIDE the HUD panel so it never darkens live preview holes
        Item {
            id: hudOuterShadowClip
            x: -56
            y: -44
            width: parent.width + 112
            height: parent.height + 112
            z: -1
            visible: hudWindow.visible
            layer.enabled: hudWindow.visible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskInverted: true
                maskSource: hudPanelShadowCutout
                maskThresholdMin: 0.5
                maskSpreadAtMin: 0.0
            }

            Item {
                id: hudShadowSrc
                x: 56
                y: 44
                width: hudCard.width
                height: hudCard.height
                visible: false
                layer.enabled: hudWindow.visible
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.jelly.radiusPopup
                    color: "#000000"
                }
            }

            MultiEffect {
                source: hudShadowSrc
                anchors.fill: hudShadowSrc
                shadowEnabled: true
                shadowBlur: 0.85
                shadowHorizontalOffset: 0
                shadowVerticalOffset: 10
                shadowColor: hudWindow.isDark ? Qt.rgba(0, 0, 0, 0.72) : Qt.rgba(28/255, 27/255, 24/255, 0.32)
            }
        }

        Item {
            id: hudPanelShadowCutout
            x: -56
            y: -44
            width: parent.width + 112
            height: parent.height + 112
            visible: false
            layer.enabled: hudWindow.visible
            layer.smooth: true

            Rectangle {
                x: 56
                y: 44
                width: hudCard.width
                height: hudCard.height
                radius: Theme.jelly.radiusPopup
                color: "#FFFFFF"
            }
        }

        // Punch alpha=0 holes in the glass panel strictly behind live preview frames
        Item {
            id: hudHoleMask
            anchors.fill: parent
            visible: false
            layer.enabled: hudCard.liveGpuOn && hudWindow.visible
            layer.smooth: true

            Item {
                x: hudWindow.gridPad
                y: hudWindow.gridPad + hudWindow.headerH + 8
                width: hudCard.width - hudWindow.gridPad * 2
                height: hudWindow.gridViewportH
                clip: true
                visible: hudCard.liveGpuOn && !hudWindow.isStage

                Repeater {
                    model: (hudCard.liveGpuOn && !hudWindow.isStage) ? hudWindow.itemCount : 0
                    delegate: Rectangle {
                        required property int index
                        readonly property int col: index % Math.max(1, hudWindow.gridCols)
                        readonly property int row: Math.floor(index / Math.max(1, hudWindow.gridCols))
                        readonly property bool isSel: hudWindow.activeIndex === index
                        readonly property real bInset: isSel ? 2 : 1
                        readonly property real prevH: Math.max(24, hudWindow.gridTileH - hudWindow.tileCaptionGap - hudWindow.tileCaptionH)
                        x: (hudCard.width - hudWindow.gridPad * 2 - hudWindow.gridContentW) * 0.5 +
                           col * (hudWindow.gridTileW + hudWindow.gridGap) + bInset
                        y: row * (hudWindow.gridTileH + hudWindow.gridGap) + bInset - gridFlick.contentY
                        width: Math.max(4, hudWindow.gridTileW - 2 * bInset)
                        height: Math.max(4, prevH - 2 * bInset)
                        radius: Math.max(2, hudWindow.tileOuterRadius - bInset)
                        color: "#FFFFFF"
                    }
                }
            }
            // Jelly Stage holes (exact shared geometry — matches SwitcherTile preview & border 1:1)
            Repeater {
                model: (hudCard.liveGpuOn && hudWindow.isStage) ? hudWindow.itemCount : 0
                delegate: Rectangle {
                    required property int index
                    readonly property Item slotObj: (index < stageRepeater.count) ? stageRepeater.itemAt(index) : null
                    readonly property real off: (hudWindow.itemCount <= 2) ? 0.0 : (slotObj ? slotObj.animOffset : hudWindow.shortestOffset(index, hudWindow.activeIndex, hudWindow.itemCount))
                    readonly property bool isSel: hudWindow.activeIndex === index
                    readonly property real bInset: isSel ? 2 : 1
                    readonly property real sc: slotObj ? slotObj.slotScale : hudWindow.stageSlotScaleFor(index)
                    readonly property real tileW: hudWindow.stageCenterW * sc
                    readonly property real tileH: hudWindow.stageCenterH * sc
                    readonly property real prevH: Math.max(24, hudWindow.stageCenterH - hudWindow.tileCaptionGap - hudWindow.tileCaptionH) * sc
                    readonly property real cx: hudCard.width * 0.5 + (slotObj ? (slotObj.x + slotObj.width * 0.5 - stageArea.width * 0.5) : hudWindow.stageSlotCenterDelta(index))
                    readonly property real cy: hudWindow.stagePad + hudWindow.stageViewportH * 0.5
                    readonly property real clipL: slotObj ? (slotObj.localClipLeft * sc) : 0.0
                    readonly property real clipR: slotObj ? (slotObj.localClipRight * sc) : 0.0
                    readonly property real insetPx: bInset * sc
                    visible: slotObj ? (slotObj.visible && slotObj.wrapFade > 0.05) : hudWindow.stageSlotVisibleFor(index)
                    x: Math.round(cx - tileW * 0.5 + insetPx + clipL)
                    y: Math.round(cy - tileH * 0.5 + insetPx)
                    width: Math.max(0, Math.round(tileW - 2 * insetPx - clipL - clipR))
                    height: Math.max(4, Math.round(prevH - 2 * insetPx))
                    radius: Math.max(2, Math.round((hudWindow.tileOuterRadius - bInset) * sc))
                    color: "#FFFFFF"
                }
            }
        }

        // Stable JellyFluid material — panel itself never wobbles or distorts
        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            usePanelOpacity: true
            jellyEnabled: false
            elevation: 3
            darkMode: hudWindow.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            layer.enabled: hudCard.liveGpuOn && hudWindow.visible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskInverted: true
                maskSource: hudHoleMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 0.0
            }
            cornerRadius: Theme.jelly.radiusPopup
            shadowEnabled: false
            traceLabel: "AltTabHudWindow"
        }

        // Crisp hairline panel border visible over pure white and pure black backgrounds
        Rectangle {
            anchors.fill: parent
            z: 20
            color: "transparent"
            radius: Theme.jelly.radiusPopup
            border.width: 1
            border.color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.16)
        }

        // ── Style 1: Live grid (default) ────────────────────────────────────
        Column {
            visible: !hudWindow.isStage
            anchors.fill: parent
            anchors.margins: hudWindow.gridPad
            spacing: 8

            Item {
                width: parent.width
                height: hudWindow.headerH

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: hudWindow.totalCount + (hudWindow.totalCount === 1 ? " open window" : " open windows")
                    color: hudWindow.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: hudWindow.overflowCount > 0
                    height: 20
                    width: overflowTxt.implicitWidth + 14
                    radius: 10
                    color: hudWindow.acc.selected_tint
                    border.color: hudWindow.acc.primary
                    border.width: 1

                    Text {
                        id: overflowTxt
                        anchors.centerIn: parent
                        text: "+" + hudWindow.overflowCount + " more"
                        color: hudWindow.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }
            }

            Flickable {
                id: gridFlick
                width: parent.width
                height: hudWindow.gridViewportH
                contentWidth: width
                contentHeight: hudWindow.gridContentH
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height

                Grid {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: hudWindow.gridContentW
                    columns: hudWindow.gridCols
                    spacing: hudWindow.gridGap

                    Repeater {
                        model: !hudWindow.isStage ? hudWindow.entries : []

                        delegate: SwitcherTile {
                            required property var modelData
                            required property int index
                            width: hudWindow.gridTileW
                            height: hudWindow.gridTileH
                            entryData: modelData
                            tileIndex: index
                            isSelected: hudWindow.activeIndex === index
                            slotModeActive: !hudWindow.isStage
                            showHoverForce: hudWindow.debugHoverIndex === index
                            previewClipItem: gridFlick
                            z: isSelected ? 4 : 1
                            transformOrigin: Item.Top
                            scale: (isSelected && !hudWindow.reducedMotion) ? 1.035 : 1.0
                            Behavior on scale {
                                enabled: !hudWindow.reducedMotion
                                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                            }
                            onTileHovered: (idx) => {
                                if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                    bridge.selectAltTabIndex(idx, false);
                                }
                            }
                            onTileClicked: (idx) => {
                                if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                    bridge.selectAltTabIndex(idx, true);
                                }
                            }
                            onCloseClicked: (wid) => {
                                if (typeof bridge !== "undefined" && bridge && typeof bridge.closeWindow === "function") {
                                    bridge.closeWindow(wid);
                                }
                            }
                        }
                    }
                }

                // Shared gliding accent focus ring across Grid mode tiles
                Rectangle {
                    id: gridFocusFrame
                    readonly property int cols: Math.max(1, hudWindow.gridCols)
                    readonly property int col: hudWindow.activeIndex % cols
                    readonly property int row: Math.floor(hudWindow.activeIndex / cols)
                    readonly property real originX: Math.round((gridFlick.width - hudWindow.gridContentW) * 0.5)
                    visible: !hudWindow.isStage && hudWindow.itemCount > 1
                    z: 10
                    x: originX + col * (hudWindow.gridTileW + hudWindow.gridGap)
                    y: row * (hudWindow.gridTileH + hudWindow.gridGap)
                    width: hudWindow.gridTileW
                    height: Math.max(16, hudWindow.gridTileH - hudWindow.tileCaptionGap - hudWindow.tileCaptionH)
                    radius: hudWindow.tileOuterRadius
                    color: "transparent"
                    border.width: 2
                    border.color: hudWindow.acc.primary
                    transformOrigin: Item.Top
                    scale: hudWindow.reducedMotion ? 1.0 : 1.035
                    Behavior on x { enabled: !hudWindow.reducedMotion; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: !hudWindow.reducedMotion; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                }
            }

            // Bottom details + key hints
            Item {
                width: parent.width
                height: hudWindow.footerH

                Row {
                    anchors.left: parent.left
                    anchors.right: gridKeyHints.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Rectangle {
                        id: gridAppPill
                        height: 22
                        width: gridAppTxt.implicitWidth + 16
                        radius: 7
                        anchors.verticalCenter: parent.verticalCenter
                        visible: gridAppTxt.text.length > 0
                        color: hudWindow.acc.selected_tint
                        border.color: hudWindow.acc.primary
                        border.width: 1

                        Text {
                            id: gridAppTxt
                            anchors.centerIn: parent
                            text: hudWindow.entryAppName(hudWindow.activeEntry())
                            color: hudWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }
                }

                Row {
                    id: gridKeyHints
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Repeater {
                        model: ["← →", "Tab", "Esc"]
                        delegate: Rectangle {
                            required property string modelData
                            height: 20
                            width: gHintTxt.implicitWidth + 10
                            radius: 5
                            color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
                            border.color: hudWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                id: gHintTxt
                                anchors.centerIn: parent
                                text: modelData
                                color: hudWindow.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }

        // ── Style 2: Jelly stage ────────────────────────────────────────────
        Column {
            visible: hudWindow.isStage
            anchors.fill: parent
            anchors.margins: hudWindow.stagePad
            spacing: 6

            // Stage carousel (tiles NEVER shift on hover; wrap-around avoids cross-panel fly)
            Item {
                id: stageArea
                width: parent.width
                height: hudWindow.stageViewportH
                clip: true

                Repeater {
                    id: stageRepeater
                    model: hudWindow.isStage ? hudWindow.entries : []

                    delegate: Item {
                        id: stageSlot
                        required property var modelData
                        required property int index

                        readonly property bool isPair: hudWindow.itemCount === 2
                        readonly property real rawOffset: isPair ? 0.0 : hudWindow.shortestOffset(index, hudWindow.activeIndex, hudWindow.itemCount)
                        readonly property real clampedOffset: Math.max(-2.6, Math.min(2.6, rawOffset))
                        property real animOffset: 0.0
                        property real lastTargetOffset: 0.0
                        property bool offsetInitialized: false
                        property real wrapFade: 1.0

                        Component.onCompleted: {
                            animOffset = clampedOffset;
                            lastTargetOffset = clampedOffset;
                            offsetInitialized = true;
                        }

                        onClampedOffsetChanged: {
                            if (!offsetInitialized) {
                                animOffset = clampedOffset;
                                lastTargetOffset = clampedOffset;
                                return;
                            }
                            const delta = Math.abs(clampedOffset - lastTargetOffset);
                            lastTargetOffset = clampedOffset;
                            // Prevent tiles from flying across the panel on wrap-around; fade in cleanly
                            if (hudWindow.reducedMotion || isPair) {
                                offsetAnim.stop();
                                wrapFadeAnim.stop();
                                animOffset = clampedOffset;
                                wrapFade = 1.0;
                            } else if (delta > 1.5) {
                                offsetAnim.stop();
                                wrapFadeAnim.stop();
                                animOffset = clampedOffset;
                                wrapFade = 0.0;
                                wrapFadeAnim.start();
                            } else {
                                offsetAnim.stop();
                                offsetAnim.from = animOffset;
                                offsetAnim.to = clampedOffset;
                                offsetAnim.start();
                            }
                        }

                        NumberAnimation {
                            id: offsetAnim
                            target: stageSlot
                            property: "animOffset"
                            duration: 150
                            easing.type: Easing.OutCubic
                        }

                        SequentialAnimation {
                            id: wrapFadeAnim
                            PauseAnimation { duration: 75 }
                            NumberAnimation {
                                target: stageSlot
                                property: "wrapFade"
                                from: 0.0
                                to: 1.0
                                duration: 95
                                easing.type: Easing.OutCubic
                            }
                        }

                        readonly property real targetDeltaX: hudWindow.stageSlotCenterDelta(index)
                        readonly property real absOff: isPair ? (hudWindow.activeIndex === index ? 0.0 : 1.0) : Math.abs(animOffset)
                        readonly property real slotScale: isPair
                            ? hudWindow.stageSlotScaleFor(index)
                            : Math.max(0.56, 1.0 - absOff * 0.22)
                        readonly property real baseOpacity: isPair
                            ? (hudWindow.activeIndex === index ? 1.0 : 0.92)
                            : ((absOff > hudWindow.stageMaxSideOff + 0.15) ? 0.0 : Math.max(0.0, 1.0 - absOff * 0.14))
                        readonly property real slotOpacity: baseOpacity * wrapFade

                        // Dynamic whole-tile clip against the actual moving focused card edges
                        // (only activates when narrow screens force stageStride to overlap)
                        readonly property Item focusSlotItem: (!isPair && hudWindow.activeIndex >= 0 && hudWindow.activeIndex < stageRepeater.count)
                            ? stageRepeater.itemAt(hudWindow.activeIndex) : null
                        readonly property real myCenterX: stageArea.width * 0.5 + (isPair ? targetDeltaX : (animOffset * hudWindow.stageStride))
                        readonly property real myLeftInStage: myCenterX - (width * slotScale) * 0.5
                        readonly property real myRightInStage: myCenterX + (width * slotScale) * 0.5
                        readonly property real focusLeftInStage: focusSlotItem
                            ? (focusSlotItem.myLeftInStage - 2.0)
                            : (stageArea.width * 0.5 - hudWindow.stageCenterW * 0.5 - 2.0)
                        readonly property real focusRightInStage: focusSlotItem
                            ? (focusSlotItem.myRightInStage + 2.0)
                            : (stageArea.width * 0.5 + hudWindow.stageCenterW * 0.5 + 2.0)
                        readonly property bool needsOverlapClip: !isPair && hudWindow.activeIndex !== index && absOff > 0.05 &&
                                                                 hudWindow.stageStride < (hudWindow.stageStrideNoOverlap1 - 0.5)
                        readonly property real localClipRight: (needsOverlapClip && myCenterX < (focusSlotItem ? focusSlotItem.myCenterX : stageArea.width * 0.5) && myRightInStage > focusLeftInStage)
                            ? Math.max(0.0, (myRightInStage - focusLeftInStage) / Math.max(0.01, slotScale)) : 0.0
                        readonly property real localClipLeft: (needsOverlapClip && myCenterX > (focusSlotItem ? focusSlotItem.myCenterX : stageArea.width * 0.5) && myLeftInStage < focusRightInStage)
                            ? Math.max(0.0, (focusRightInStage - myLeftInStage) / Math.max(0.01, slotScale)) : 0.0

                        width: hudWindow.stageCenterW
                        height: hudWindow.stageCenterH
                        x: (stageArea.width - width) * 0.5 + (isPair ? targetDeltaX : (animOffset * hudWindow.stageStride))
                        y: (stageArea.height - height) * 0.5
                        z: 100 - Math.round(absOff * 20)
                        scale: slotScale
                        opacity: slotOpacity
                        visible: opacity > 0.01 && (localClipLeft + localClipRight) < (width - 8)

                        Behavior on x { enabled: stageSlot.isPair && !hudWindow.reducedMotion; NumberAnimation { duration: 165; easing.type: Easing.OutCubic } }
                        Behavior on scale { enabled: stageSlot.isPair && !hudWindow.reducedMotion; NumberAnimation { duration: 165; easing.type: Easing.OutCubic } }

                        // Clips the entire side-card tile (border, preview, caption) outside the focused card
                        Item {
                            id: stageTileClipWrap
                            x: stageSlot.localClipLeft
                            y: 0
                            width: Math.max(0, stageSlot.width - stageSlot.localClipLeft - stageSlot.localClipRight)
                            height: stageSlot.height
                            clip: (stageSlot.localClipLeft > 0.5 || stageSlot.localClipRight > 0.5)

                            SwitcherTile {
                                x: -stageSlot.localClipLeft
                                y: 0
                                width: stageSlot.width
                                height: stageSlot.height
                                entryData: stageSlot.modelData
                                tileIndex: stageSlot.index
                                isSelected: hudWindow.activeIndex === stageSlot.index
                                slotModeActive: hudWindow.isStage
                                showHoverForce: hudWindow.debugHoverIndex === stageSlot.index
                                titlePixelSize: 12
                                previewZOrder: 100 - Math.round(stageSlot.absOff * 20)
                                previewHighRate: stageSlot.absOff < 0.05
                                previewClipItem: stageArea
                                previewClipRight: stageSlot.localClipRight * stageSlot.slotScale
                                previewClipLeft: stageSlot.localClipLeft * stageSlot.slotScale
                                previewRadiusScale: stageSlot.slotScale
                                onTileHovered: (_) => {
                                    // Hover ONLY highlights — never moves or changes centered tile
                                }
                                onTileClicked: (idx) => {
                                    if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                        // Side tile centers it; center tile activates it
                                        const commit = (idx === hudWindow.activeIndex);
                                        bridge.selectAltTabIndex(idx, commit);
                                    }
                                }
                                onCloseClicked: (wid) => {
                                    if (typeof bridge !== "undefined" && bridge && typeof bridge.closeWindow === "function") {
                                        bridge.closeWindow(wid);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Icon strip showing ALL open windows
            Item {
                width: parent.width
                height: hudWindow.stageStripH

                Flickable {
                    id: stripFlick
                    anchors.centerIn: parent
                    width: Math.min(parent.width, stripRow.implicitWidth + 16)
                    height: 40
                    contentWidth: stripRow.implicitWidth + 16
                    contentHeight: height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentWidth > width

                    Row {
                        id: stripRow
                        anchors.centerIn: parent
                        spacing: 8

                        Repeater {
                            model: hudWindow.entries

                            delegate: Rectangle {
                                id: stripDot
                                required property var modelData
                                required property int index
                                readonly property bool isCur: hudWindow.activeIndex === index
                                readonly property string label: (modelData.title && modelData.title.length > 0)
                                                                ? modelData.title : (modelData.appId || "W")

                                width: isCur ? 38 : 34
                                height: isCur ? 38 : 34
                                radius: 11
                                color: isCur
                                       ? hudWindow.acc.selected_tint
                                       : (stripMouse.containsMouse
                                          ? hudWindow.pal.hoverFill
                                          : (hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)))
                                border.color: isCur ? hudWindow.acc.primary : hudWindow.pal.borderHairline
                                border.width: isCur ? 2 : 1

                                Image {
                                    id: sIcon
                                    anchors.centerIn: parent
                                    width: 22
                                    height: 22
                                    sourceSize.width: 48
                                    sourceSize.height: 48
                                    fillMode: Image.PreserveAspectFit
                                    source: (stripDot.modelData.iconUrl && stripDot.modelData.iconUrl.length > 0)
                                            ? stripDot.modelData.iconUrl : ""
                                    visible: source.toString().length > 0 && status === Image.Ready
                                }

                                Text {
                                    anchors.centerIn: parent
                                    visible: !sIcon.visible
                                    text: stripDot.label.substring(0, 1).toUpperCase()
                                    color: hudWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.Bold
                                }

                                MouseArea {
                                    id: stripMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                            bridge.selectAltTabIndex(stripDot.index, false);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Stage bottom details + overflow + hints
            Item {
                width: parent.width
                height: hudWindow.footerH

                Row {
                    anchors.left: parent.left
                    anchors.right: stageHints.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Rectangle {
                        id: stageAppPill
                        height: 22
                        width: stageAppTxt.implicitWidth + 16
                        radius: 7
                        anchors.verticalCenter: parent.verticalCenter
                        visible: stageAppTxt.text.length > 0
                        color: hudWindow.acc.selected_tint
                        border.color: hudWindow.acc.primary
                        border.width: 1

                        Text {
                            id: stageAppTxt
                            anchors.centerIn: parent
                            text: hudWindow.entryAppName(hudWindow.activeEntry())
                            color: hudWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }
                }

                Row {
                    id: stageHints
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Rectangle {
                        visible: hudWindow.overflowCount > 0
                        height: 20
                        width: stOverTxt.implicitWidth + 12
                        radius: 10
                        color: hudWindow.acc.selected_tint
                        border.color: hudWindow.acc.primary
                        border.width: 1

                        Text {
                            id: stOverTxt
                            anchors.centerIn: parent
                            text: "+" + hudWindow.overflowCount + " more"
                            color: hudWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }

                    Repeater {
                        model: ["← →", "Tab", "Esc"]
                        delegate: Rectangle {
                            required property string modelData
                            height: 20
                            width: sHintTxt.implicitWidth + 10
                            radius: 5
                            color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
                            border.color: hudWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                id: sHintTxt
                                anchors.centerIn: parent
                                text: modelData
                                color: hudWindow.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }
    }
}
