// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AppGridOverview.qml — Full-Screen Stage-Zoom Cylindrical Workspace Carousel
//                       & 2-Row Horizontal JellyFluid App Strip
// Triggered from TopBar "Apps" pill, 4-finger Swipe Up, or Single Super Tap
// (Alt+Space remains wired to Tinexus Command Palette Launcher)
// ============================================================================
import QtQuick
import QtQuick.Layouts
import QtQuick.Effects
import QtQuick.Shapes
import "../../common/qml"

Item {
    id: root
    objectName: "appGridOverview"

    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    property string searchText: ""
    property var activeFolder: null
    property bool folderOpen: activeFolder !== null
    property int stageIndex: 0
    property real topBarBottomOffset: 32
    property real enterProgress: 0.0
    property real bgEnterOpacity: 1.0
    property bool dragMorphActive: false
    property bool exiting: false
    property bool stageNavActive: false
    property int spacesRev: 0
    property bool diagLoggedForOpen: false
    signal exitCompleted()
    readonly property real dockSlideProgress: Math.max(0.0, Math.min(1.0, (enterProgress - 0.08) / 0.92))

    readonly property bool isSearchActive: searchText.trim().length > 0
    readonly property var flatApps: (typeof bridge !== "undefined" && bridge && bridge.applicationsList)
                                    ? bridge.applicationsList : []
    readonly property var rootModel: (typeof bridge !== "undefined" && bridge && bridge.appGridModel)
                                     ? bridge.appGridModel : []

    readonly property var filteredApps: {
        var q = searchText.trim().toLowerCase();
        if (q.length === 0) return [];
        var prefix = [];
        var substr = [];
        for (var i = 0; i < flatApps.length; ++i) {
            var item = flatApps[i];
            var nm = (item.name || "").toLowerCase();
            var cm = (item.comment || "").toLowerCase();
            var ex = (item.exec || "").toLowerCase();
            if (nm.indexOf(q) === 0) {
                prefix.push(item);
            } else if (nm.indexOf(q) !== -1 || cm.indexOf(q) !== -1 || ex.indexOf(q) !== -1) {
                substr.push(item);
            }
        }
        return prefix.concat(substr);
    }

    readonly property var activeSourceList: isSearchActive ? filteredApps : rootModel

    readonly property var workspaceCards: (typeof bridge !== "undefined" && bridge && bridge.workspaceCardsModel && bridge.workspaceCardsModel.length > 0)
                                          ? bridge.workspaceCardsModel
                                          : [
                                                { wsId: 1, label: "Desktop 1", isCurrent: true, windows: [], windowCount: 0 },
                                                { wsId: 2, label: "Desktop 2", isCurrent: false, windows: [], windowCount: 0 },
                                                { wsId: 3, label: "Desktop 3", isCurrent: false, windows: [], windowCount: 0 },
                                                { wsId: 4, label: "Desktop 4", isCurrent: false, windows: [], windowCount: 0 }
                                            ]
    readonly property int currentWorkspaceId: (typeof bridge !== "undefined" && bridge) ? bridge.activeWorkspaceId : 1
    readonly property string wallpaperSource: (typeof bridge !== "undefined" && bridge && bridge.wallpaperPath && bridge.wallpaperPath.length > 0)
                                            ? ("file://" + bridge.wallpaperPath) : ""

    // Unified Drag-and-Drop State (App -> Workspace Card, App -> App/Folder, or Mini-Window -> Workspace/Trash)
    property string dragKind: ""
    property string dragLabel: ""
    property string dragIcon: ""
    property string dragExec: ""
    property string dragDesktopId: ""
    property string dragFromFolder: ""
    property string dragWindowId: ""
    property int dragSourceWsId: 0
    property int hoveredDropWsId: -1
    property bool hoveredDropTrash: false
    property string hoveredDropAppId: ""
    property string hoveredDropAppType: ""
    property string hoveredDropFolderName: ""
    property bool hoveredDropOutOfFolder: false
    property string hoveredReorderKey: ""
    property bool hoveredReorderAfter: false
    property bool hoveredReorderInFolder: false
    property var pendingLaunchByWs: ({})
    property bool folderRenameMode: false
    property bool trashDropping: false
    property string pendingCloseWinId: ""
    property real trashSwallowScale: 1.0
    property real trashSwallowOpacity: 1.0
    property real trashSwallowRotation: 0.0
    property real trashPulseScale: 1.0
    property real dragGhostX: 0
    property real dragGhostY: 0
    property bool appTileMenuOpen: false
    property string appTileMenuDesktopId: ""
    property real appTileMenuX: 0
    property real appTileMenuY: 0

    function windowCountForWs(wsId) {
        for (var i = 0; i < workspaceCards.length; ++i) {
            if (workspaceCards[i] && workspaceCards[i].wsId === wsId) {
                return workspaceCards[i].windowCount !== undefined
                    ? workspaceCards[i].windowCount
                    : (workspaceCards[i].windows ? workspaceCards[i].windows.length : 0);
            }
        }
        return 0;
    }

    function reconcilePendingLaunches() {
        var keys = Object.keys(pendingLaunchByWs);
        if (keys.length === 0) return;
        var now = Date.now();
        var next = {};
        var changed = false;
        for (var i = 0; i < keys.length; ++i) {
            var k = keys[i];
            var entry = pendingLaunchByWs[k];
            if (!entry) { changed = true; continue; }
            var wsId = parseInt(k, 10);
            var curCount = windowCountForWs(wsId);
            if (curCount > entry.countBefore || (now - entry.ts) > 12000) {
                changed = true;
            } else {
                next[k] = entry;
            }
        }
        if (changed) {
            pendingLaunchByWs = next;
        }
    }

    function syncActiveFolderFromModel() {
        if (!activeFolder || !activeFolder.name) return;
        var targetName = activeFolder.name;
        for (var i = 0; i < rootModel.length; ++i) {
            var it = rootModel[i];
            if (it && it.type === "folder" && it.name === targetName) {
                activeFolder = it;
                return;
            }
        }
        folderRenameMode = false;
        activeFolder = null;
    }

    onRootModelChanged: syncActiveFolderFromModel()
    onFolderOpenChanged: {
        if (!folderOpen) folderRenameMode = false;
        appTileMenuOpen = false;
    }

    Timer {
        id: pendingLaunchTimer
        interval: 800
        repeat: true
        running: Object.keys(root.pendingLaunchByWs).length > 0
        onTriggered: root.reconcilePendingLaunches()
    }

    function flushPendingClose() {
        if (pendingCloseWinId.length > 0 && typeof bridge !== "undefined" && bridge) {
            const closeId = pendingCloseWinId;
            pendingCloseWinId = "";
            bridge.closeWindow(closeId);
        }
    }

    function startAppDrag(name, icon, exec, gx, gy, desktopId, fromFolder) {
        flushPendingClose();
        trashSwallowAnim.stop();
        trashDropping = false;
        hoveredDropTrash = false;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        hoveredReorderKey = "";
        hoveredReorderAfter = false;
        hoveredReorderInFolder = false;
        trashSwallowScale = 1.0;
        trashSwallowOpacity = 1.0;
        trashSwallowRotation = 0.0;
        dragKind = "app";
        dragLabel = name || "";
        dragIcon = icon || "application-x-executable";
        dragExec = exec || "";
        dragDesktopId = desktopId || "";
        dragFromFolder = fromFolder || "";
        dragWindowId = "";
        dragSourceWsId = 0;
        updateDragPosition(gx, gy);
    }

    function startFolderDrag(name, icon, gx, gy) {
        flushPendingClose();
        trashSwallowAnim.stop();
        trashDropping = false;
        hoveredDropTrash = false;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        hoveredReorderKey = "";
        hoveredReorderAfter = false;
        hoveredReorderInFolder = false;
        trashSwallowScale = 1.0;
        trashSwallowOpacity = 1.0;
        trashSwallowRotation = 0.0;
        dragKind = "folder";
        dragLabel = name || "Folder";
        dragIcon = icon || "folder";
        dragExec = "";
        dragDesktopId = "folder:" + (name || "");
        dragFromFolder = "";
        dragWindowId = "";
        dragSourceWsId = 0;
        updateDragPosition(gx, gy);
    }

    function startWindowDrag(windowId, title, icon, srcWsId, gx, gy) {
        flushPendingClose();
        trashSwallowAnim.stop();
        trashDropping = false;
        hoveredDropTrash = false;
        trashSwallowScale = 1.0;
        trashSwallowOpacity = 1.0;
        trashSwallowRotation = 0.0;
        dragKind = "window";
        dragLabel = title || "";
        dragIcon = icon || "application-x-executable";
        dragExec = "";
        dragDesktopId = "";
        dragFromFolder = "";
        dragWindowId = windowId || "";
        dragSourceWsId = srcWsId || 0;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        dragMorphActive = false;
        updateDragPosition(gx, gy);
        dragMorphTimer.restart();
    }

    function updateDragPosition(gx, gy) {
        dragGhostX = gx;
        dragGhostY = gy;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        hoveredReorderKey = "";
        hoveredReorderAfter = false;
        hoveredReorderInFolder = false;

        if (dragKind === "window" && trashDropZone.visible) {
            var tPt = trashDropZone.mapFromItem(root, gx, gy);
            if (tPt.x >= -14 && tPt.x <= trashDropZone.width + 14 &&
                tPt.y >= -14 && tPt.y <= trashDropZone.height + 14) {
                hoveredDropTrash = true;
                hoveredDropWsId = -1;
                return;
            }
        }
        hoveredDropTrash = false;

        if (dragKind !== "folder") {
            var hitWs = -1;
            var bestZ = -1e9;
            for (var i = 0; i < spacesRepeater.count; ++i) {
                var item = spacesRepeater.itemAt(i);
                if (!item || !item.visible) continue;
                var local = item.mapFromItem(root, gx, gy);
                if (local.x >= -8 && local.x <= item.width + 8 &&
                    local.y >= -8 && local.y <= item.height + 8 &&
                    !item.isFullscreenSpace &&
                    item.z > bestZ) {
                    bestZ = item.z;
                    hitWs = item.wsId;
                }
            }
            hoveredDropWsId = hitWs;
            if (hitWs > 0) return;
        } else {
            hoveredDropWsId = -1;
        }

        if (dragKind !== "app" && dragKind !== "folder") {
            return;
        }

        if (root.folderOpen && dragKind === "app" && dragFromFolder.length > 0) {
            var fPt = folderCard.mapFromItem(root, gx, gy);
            if (fPt.x < -12 || fPt.x > folderCard.width + 12 ||
                fPt.y < -12 || fPt.y > folderCard.height + 12) {
                hoveredDropOutOfFolder = true;
                return;
            }
            for (var k = 0; k < folderRepeater.count; ++k) {
                var fTile = folderRepeater.itemAt(k);
                if (!fTile || !fTile.visible || !fTile.modelData) continue;
                var ftPt = fTile.mapFromItem(root, gx, gy);
                if (ftPt.x >= 0 && ftPt.x <= fTile.width && ftPt.y >= 0 && ftPt.y <= fTile.height) {
                    var fid = fTile.modelData.desktopId || "";
                    if (fid.length > 0 && fid !== dragDesktopId) {
                        hoveredReorderKey = fid;
                        hoveredReorderAfter = (ftPt.x >= fTile.width * 0.5);
                        hoveredReorderInFolder = true;
                    }
                    break;
                }
            }
            return;
        }

        if (!root.folderOpen && root.searchText.trim().length === 0 && dragDesktopId.length > 0) {
            for (var j = 0; j < appsRepeater.count; ++j) {
                var tile = appsRepeater.itemAt(j);
                if (!tile || !tile.visible || !tile.modelData) continue;
                var aPt = tile.mapFromItem(root, gx, gy);
                if (aPt.x >= 0 && aPt.x <= tile.width && aPt.y >= 0 && aPt.y <= tile.height) {
                    var tKey = tile.tileDropKey || "";
                    if (tKey.length === 0 || tKey === dragDesktopId) break;
                    var fracX = tile.width > 0 ? (aPt.x / tile.width) : 0.5;
                    var edgeZone = (dragKind === "folder") || (fracX < 0.28 || fracX > 0.72);
                    if (edgeZone) {
                        hoveredReorderKey = tKey;
                        hoveredReorderAfter = (fracX >= 0.5);
                        hoveredReorderInFolder = false;
                    } else if (tile.isFolder) {
                        hoveredDropAppType = "folder";
                        hoveredDropFolderName = tile.modelData.name || "";
                        hoveredDropAppId = "folder:" + hoveredDropFolderName;
                    } else {
                        hoveredDropAppType = "app";
                        hoveredDropAppId = tile.modelData.desktopId || "";
                        hoveredDropFolderName = "";
                    }
                    break;
                }
            }
        }
    }

    function finishDrag() {
        var kind = dragKind;
        var label = dragLabel;
        var targetWs = hoveredDropWsId;
        var droppedOnTrash = hoveredDropTrash;
        var execCmd = dragExec;
        var srcDesktopId = dragDesktopId;
        var fromFolder = dragFromFolder;
        var dropType = hoveredDropAppType;
        var dropAppId = hoveredDropAppId;
        var dropFolder = hoveredDropFolderName;
        var outOfFolder = hoveredDropOutOfFolder;
        var reorderKey = hoveredReorderKey;
        var reorderAfter = hoveredReorderAfter;
        var reorderInFolder = hoveredReorderInFolder;
        var winId = dragWindowId;
        var srcWs = dragSourceWsId;
        dragMorphTimer.stop();

        if (kind === "window" && droppedOnTrash && winId.length > 0) {
            var targetPt = trashDropZone.mapToItem(root, trashDropZone.width / 2, trashDropZone.height / 2);
            pendingCloseWinId = winId;
            hoveredDropTrash = false;
            hoveredDropWsId = -1;
            dragExec = "";
            dragDesktopId = "";
            dragFromFolder = "";
            dragSourceWsId = 0;
            hoveredReorderKey = "";
            hoveredReorderAfter = false;
            hoveredReorderInFolder = false;
            trashDropping = true;
            trashSwallowToX.to = targetPt.x;
            trashSwallowToY.to = targetPt.y;
            trashSwallowAnim.restart();
            trashPulseAnim.restart();
            return;
        }

        dragMorphActive = false;
        dragKind = "";
        dragLabel = "";
        dragIcon = "";
        dragExec = "";
        dragDesktopId = "";
        dragFromFolder = "";
        dragWindowId = "";
        dragSourceWsId = 0;
        hoveredDropWsId = -1;
        hoveredDropTrash = false;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        hoveredReorderKey = "";
        hoveredReorderAfter = false;
        hoveredReorderInFolder = false;

        if (typeof bridge === "undefined" || !bridge) return;

        if (targetWs > 0) {
            if (kind === "app" && execCmd.length > 0) {
                var nextPending = Object.assign({}, pendingLaunchByWs);
                nextPending[String(targetWs)] = {
                    name: label,
                    countBefore: windowCountForWs(targetWs),
                    ts: Date.now()
                };
                pendingLaunchByWs = nextPending;
                if (typeof bridge.launchAppInWorkspaceWithId === "function") {
                    bridge.launchAppInWorkspaceWithId(execCmd, srcDesktopId, targetWs);
                } else {
                    bridge.launchAppInWorkspace(execCmd, targetWs);
                }
            } else if (kind === "window" && winId.length > 0 && targetWs !== srcWs) {
                bridge.moveWindowToWorkspace(winId, targetWs);
            }
            return;
        }

        if ((kind === "app" || kind === "folder") && srcDesktopId.length > 0) {
            if (reorderKey.length > 0) {
                if (reorderInFolder && fromFolder.length > 0 &&
                    typeof bridge.reorderFolderApp === "function") {
                    bridge.reorderFolderApp(fromFolder, srcDesktopId, reorderKey, reorderAfter);
                } else if (!reorderInFolder && typeof bridge.reorderAppGridItem === "function") {
                    bridge.reorderAppGridItem(srcDesktopId, reorderKey, reorderAfter);
                }
            } else if (kind === "app" && dropType === "folder" && dropFolder.length > 0 &&
                       typeof bridge.moveAppIntoFolder === "function") {
                bridge.moveAppIntoFolder(srcDesktopId, dropFolder);
            } else if (kind === "app" && dropType === "app" && dropAppId.length > 0 &&
                       typeof bridge.createFolderFromApps === "function") {
                bridge.createFolderFromApps(srcDesktopId, dropAppId);
            } else if (kind === "app" && fromFolder.length > 0 && outOfFolder &&
                       typeof bridge.removeAppFromFolder === "function") {
                bridge.removeAppFromFolder(srcDesktopId);
            }
        }
    }

    function cancelDrag() {
        flushPendingClose();
        dragMorphTimer.stop();
        trashSwallowAnim.stop();
        dragMorphActive = false;
        dragKind = "";
        dragLabel = "";
        dragIcon = "";
        dragExec = "";
        dragDesktopId = "";
        dragFromFolder = "";
        dragWindowId = "";
        dragSourceWsId = 0;
        hoveredDropWsId = -1;
        hoveredDropTrash = false;
        hoveredDropAppId = "";
        hoveredDropAppType = "";
        hoveredDropFolderName = "";
        hoveredDropOutOfFolder = false;
        hoveredReorderKey = "";
        hoveredReorderAfter = false;
        hoveredReorderInFolder = false;
        trashDropping = false;
        pendingCloseWinId = "";
        trashSwallowScale = 1.0;
        trashSwallowOpacity = 1.0;
        trashSwallowRotation = 0.0;
    }

    function syncStageToWorkspace() {
        for (var i = 0; i < workspaceCards.length; ++i) {
            if (workspaceCards[i] && workspaceCards[i].wsId === currentWorkspaceId) {
                stageIndex = i;
                return;
            }
        }
        stageIndex = Math.max(0, Math.min(workspaceCards.length - 1, stageIndex));
    }

    function selectCarouselWorkspace(index, viaKeyboard) {
        var clamped = Math.max(0, Math.min(workspaceCards.length - 1, index));
        stageIndex = clamped;
        if (viaKeyboard === true) {
            stageNavActive = true;
        }
    }

    function activateSelectedStageWorkspace() {
        if (stageIndex >= 0 && stageIndex < workspaceCards.length && typeof bridge !== "undefined" && bridge) {
            var card = workspaceCards[stageIndex];
            if (card && card.wsId > 0) {
                bridge.switchWorkspace(card.wsId);
                bridge.closeAllFlyouts();
                return true;
            }
        }
        return false;
    }

    function stepStripHorizontal(deltaCols) {
        const maxX = Math.max(0, appsFlickable.contentWidth - appsFlickable.width);
        if (maxX <= 0 || deltaCols === 0) return;
        const mag = Math.max(126 * Math.abs(deltaCols), Math.round(appsFlickable.width * 0.65));
        const step = deltaCols > 0 ? mag : -mag;
        const nextX = Math.max(0, Math.min(maxX, appsFlickable.contentX + step));
        stripScrollAnim.to = nextX;
        stripScrollAnim.restart();
    }

    function handleSearchActivate() {
        if (root.folderOpen) return;
        const card = (root.stageIndex >= 0 && root.stageIndex < root.workspaceCards.length)
            ? root.workspaceCards[root.stageIndex] : null;
        const onDifferentSpace = !!card && card.wsId !== root.currentWorkspaceId;
        if (!root.isSearchActive && (root.stageNavActive || onDifferentSpace)) {
            root.activateSelectedStageWorkspace();
        } else if (root.filteredApps.length > 0 && typeof bridge !== "undefined" && bridge) {
            bridge.launchAppWithId(root.filteredApps[0].exec, root.filteredApps[0].desktopId || "");
            bridge.closeAllFlyouts();
        } else if (!root.isSearchActive && root.activeSourceList.length > 0 &&
                   root.activeSourceList[0].type !== "folder" &&
                   typeof bridge !== "undefined" && bridge) {
            bridge.launchAppWithId(root.activeSourceList[0].exec, root.activeSourceList[0].desktopId || "");
            bridge.closeAllFlyouts();
        }
    }

    function resetAndFocus() {
        if (stageEnterAnim.running && !exiting) return;
        searchText = "";
        activeFolder = null;
        appTileMenuOpen = false;
        cancelDrag();
        syncStageToWorkspace();
        appsFlickable.contentX = 0;
        exiting = false;
        stageNavActive = false;
        diagLoggedForOpen = false;
        stageExitAnim.stop();
        enterProgress = 0.0;
        bgEnterOpacity = 0.0;
        stageEnterAnim.restart();
        Qt.callLater(function() {
            searchInput.forceActiveFocus();
        });
    }

    onCurrentWorkspaceIdChanged: syncStageToWorkspace()
    onWorkspaceCardsChanged: {
        reconcilePendingLaunches();
        spacesRev += 1;
        if (workspaceCards.length === 0) {
            stageIndex = 0;
        } else if (stageIndex >= workspaceCards.length) {
            stageIndex = workspaceCards.length - 1;
        } else if (stageIndex < 0) {
            stageIndex = 0;
        }
    }

    onSearchTextChanged: {
        appsFlickable.contentX = 0;
        if (searchText.trim().length > 0) {
            stageNavActive = false;
            if (activeFolder !== null) {
                activeFolder = null;
            }
        }
    }

    Component.onCompleted: {
        syncStageToWorkspace();
        exiting = false;
        enterProgress = 0.0;
        bgEnterOpacity = 0.0;
        if (typeof bridge !== "undefined" && bridge && bridge.appGridOpen) {
            resetAndFocus();
        }
    }

    onBgEnterOpacityChanged: {
        if (typeof bridge !== "undefined" && typeof bridge.syncAppGridBlurOpacity === "function") {
            var isOpenNow = (typeof bridge.appGridOpen !== "undefined") ? bridge.appGridOpen : false;
            var active = (isOpenNow || exiting) && bgEnterOpacity > 0.02;
            bridge.syncAppGridBlurOpacity(active ? bgEnterOpacity : 0.0, active);
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onFlyoutStateChanged() {
            if (!bridge.appGridOpen && !root.exiting) {
                root.activeFolder = null;
                root.cancelDrag();
                if (root.enterProgress > 0.005 || stageEnterAnim.running) {
                    root.exiting = true;
                    stageEnterAnim.stop();
                    stageExitAnim.restart();
                } else if (root.bgEnterOpacity > 0.005 || stageExitAnim.running) {
                    root.bgEnterOpacity = 0.0;
                    root.enterProgress = 0.0;
                    if (typeof bridge.syncAppGridBlurOpacity === "function") {
                        bridge.syncAppGridBlurOpacity(0.0, false);
                    }
                    root.exitCompleted();
                }
            }
        }
        function onAppGridGestureStep(delta) {
            if (bridge.appGridOpen && !root.exiting) {
                root.selectCarouselWorkspace(root.stageIndex + delta);
            }
        }
    }

    Timer {
        id: dragMorphTimer
        interval: 16
        repeat: false
        onTriggered: {
            if (root.dragKind === "window") {
                root.dragMorphActive = true;
            }
        }
    }

    // Smooth swallow-into-dustbin drop animation for closed windows
    ParallelAnimation {
        id: trashSwallowAnim
        NumberAnimation {
            id: trashSwallowToX
            target: root
            property: "dragGhostX"
            duration: 210
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            id: trashSwallowToY
            target: root
            property: "dragGhostY"
            duration: 210
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: root
            property: "trashSwallowScale"
            from: 1.0
            to: 0.14
            duration: 210
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: root
            property: "trashSwallowOpacity"
            from: 1.0
            to: 0.0
            duration: 200
            easing.type: Easing.InQuad
        }
        NumberAnimation {
            target: root
            property: "trashSwallowRotation"
            from: 0.0
            to: 14.0
            duration: 210
            easing.type: Easing.InQuad
        }
        onFinished: {
            var closeId = root.pendingCloseWinId;
            root.pendingCloseWinId = "";
            root.dragMorphActive = false;
            root.dragKind = "";
            root.dragLabel = "";
            root.dragIcon = "";
            root.dragWindowId = "";
            root.trashDropping = false;
            root.trashSwallowScale = 1.0;
            root.trashSwallowOpacity = 1.0;
            root.trashSwallowRotation = 0.0;
            if (closeId.length > 0 && typeof bridge !== "undefined" && bridge) {
                bridge.closeWindow(closeId);
            }
        }
    }

    SequentialAnimation {
        id: trashPulseAnim
        NumberAnimation {
            target: root
            property: "trashPulseScale"
            to: 1.18
            duration: 110
            easing.type: Easing.OutBack
        }
        NumberAnimation {
            target: root
            property: "trashPulseScale"
            to: 1.0
            duration: 180
            easing.type: Easing.OutCubic
        }
    }

    // 240ms Synchronized Stage-Zoom Entrance Animation (single smooth curve)
    ParallelAnimation {
        id: stageEnterAnim
        NumberAnimation {
            target: root
            property: "enterProgress"
            from: 0.0
            to: 1.0
            duration: 240
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "bgEnterOpacity"
            from: 0.0
            to: 1.0
            duration: 200
            easing.type: Easing.OutCubic
        }
    }

    // 200ms Unified Smooth Exit Animation (dissolves backdrop + cards cleanly with zero wallpaper flash)
    ParallelAnimation {
        id: stageExitAnim
        NumberAnimation {
            target: root
            property: "enterProgress"
            to: 0.0
            duration: 200
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "bgEnterOpacity"
            to: 0.0
            // Fade backdrop in lockstep with cards; compositor suppresses full-screen
            // blur whenever appgrid blur is inactive or opacity <= 0.001.
            duration: 190
            easing.type: Easing.OutCubic
        }
        onFinished: {
            if (root.exiting) {
                // Keep root.exiting = true until exitCompleted() hides the host so
                // cards never snap back to the 1.75x fullscreen entrance branch for 1 frame.
                root.bgEnterOpacity = 0.0;
                root.enterProgress = 0.0;
                if (typeof bridge !== "undefined" && typeof bridge.syncAppGridBlurOpacity === "function") {
                    bridge.syncAppGridBlurOpacity(0.0, false);
                }
                root.exitCompleted();
            }
        }
    }

    // Live preview hole cutout geometry (zero-shader scanline decomposition so overviewBg
    // is literally never painted over any live preview on any GPU, driver, or scale factor)
    readonly property bool liveGpuPreviewOn: (typeof bridge !== "undefined" && bridge && bridge.livePreviewGpuActive === true)
    readonly property color overviewScrimBaseColor: root.isDark
        ? Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, 0.56)
        : Qt.rgba(244 / 255.0, 243 / 255.0, 239 / 255.0, 0.62)

    function computeOverviewHoleRects() {
        var holes = [];
        if (!root.liveGpuPreviewOn || root.width <= 0 || root.height <= 0) {
            return holes;
        }
        var cards = root.workspaceCards || [];
        var cnt = Math.min(cards.length, spacesRepeater.count);
        for (var i = 0; i < cnt; ++i) {
            var cItem = spacesRepeater.itemAt(i);
            var cData = cards[i];
            if (!cItem || !cItem.visible || !cData) continue;
            var wins = cData.windows || [];
            if (wins.length === 0) continue;

            var pad = stageHost.previewPad;
            var cw = Math.max(1, cItem.width - 2 * pad);
            var ch = Math.max(1, stageHost.cardH - 2 * pad);
            var hRatio = (cData.spreadHeightRatio > 1.0) ? cData.spreadHeightRatio : 1.0;
            var contentH = Math.round(ch * hRatio);
            var cScale = cItem.scale;
            var cCx = contentArea.x + stageHost.x + cItem.x + cItem.width * 0.5;
            var cCy = contentArea.y + stageHost.y + cItem.y + cItem.height * 0.5;
            var viewTop = contentArea.y + stageHost.y + cItem.y + stageHost.headerBandH + 6 + pad;
            var viewBot = viewTop + ch;
            var cardLeft = contentArea.x + stageHost.x + cItem.x + pad;
            var scrollY = (cItem.spreadScrollY !== undefined) ? cItem.spreadScrollY : 0;

            for (var j = 0; j < wins.length; ++j) {
                var w = wins[j];
                if (!w || !w.windowId || w.isMinimized === true) continue;

                var winX = Math.round((w.normX || 0.04) * cw);
                var winY = Math.round((w.normY || 0.06) * contentH);
                var winW = Math.max(48, Math.round((w.normW || 0.44) * cw));
                var winH = Math.max(40, Math.round((w.normH || 0.50) * contentH));
                var bInset = (w.borderW !== undefined) ? w.borderW : ((w.isFocused === true) ? 2 : 1);
                var fullTitleH = (w.titleBarH !== undefined) ? w.titleBarH : Math.min(26, Math.max(22, Math.round(winH * 0.13)));

                var ux = cardLeft + winX + bInset;
                var uw = Math.max(0, winW - 2 * bInset);
                var rawY0 = viewTop + winY - scrollY + fullTitleH;
                var rawY1 = viewTop + winY - scrollY + winH - bInset;
                var cy0 = Math.max(viewTop, rawY0);
                var cy1 = Math.min(viewBot, rawY1);
                if (uw <= 1 || cy1 <= cy0 + 1) continue;

                var sx0 = cCx + (ux - cCx) * cScale;
                var sy0 = cCy + (cy0 - cCy) * cScale;
                var sw = uw * cScale;
                var sh = (cy1 - cy0) * cScale;
                var rBot = Math.max(0, 10 - bInset) * cScale;
                holes.push({
                    wid: String(w.windowId),
                    x: sx0,
                    y: sy0,
                    w: sw,
                    h: sh,
                    rTop: 0.0,
                    rBot: rBot,
                    r: rBot
                });
            }
        }
        return holes;
    }

    function buildScrimSvgPath(totalW, totalH, holes) {
        if (totalW <= 0 || totalH <= 0) return "";
        var clamped = [];
        for (var i = 0; i < holes.length; ++i) {
            var h = holes[i];
            var x0 = Math.max(0, h.x);
            var y0 = Math.max(0, h.y);
            var x1 = Math.min(totalW, h.x + h.w);
            var y1 = Math.min(totalH, h.y + h.h);
            if (x1 - x0 <= 0.5 || y1 - y0 <= 0.5) continue;
            var maxR = Math.min(h.w, h.h) * 0.5;
            var rTop = Math.max(0, Math.min((h.rTop !== undefined ? h.rTop : (h.r || 0)), maxR));
            var rBot = Math.max(0, Math.min((h.rBot !== undefined ? h.rBot : (h.r || 0)), maxR));
            clamped.push({
                ox0: h.x, oy0: h.y, ox1: h.x + h.w, oy1: h.y + h.h,
                x0: x0, y0: y0, x1: x1, y1: y1, rTop: rTop, rBot: rBot
            });
        }
        if (clamped.length === 0) {
            return "M0 0L" + totalW + " 0L" + totalW + " " + totalH + "L0 " + totalH + "Z";
        }

        // Collect horizontal scanline breakpoints (extra angular slices on rounded corner caps)
        var ys = [0, totalH];
        var segs = 6;
        for (var k = 0; k < clamped.length; ++k) {
            var c = clamped[k];
            ys.push(c.y0);
            ys.push(c.y1);
            if (c.rTop > 0.5) {
                for (var st = 1; st < segs; ++st) {
                    var angT = (Math.PI * 0.5) * (st / segs);
                    var ty = c.oy0 + c.rTop * (1.0 - Math.cos(angT));
                    if (ty > c.y0 + 0.1 && ty < c.y1 - 0.1) ys.push(ty);
                }
            }
            if (c.rBot > 0.5) {
                for (var sb = 1; sb < segs; ++sb) {
                    var angB = (Math.PI * 0.5) * (sb / segs);
                    var by = c.oy1 - c.rBot * (1.0 - Math.cos(angB));
                    if (by > c.y0 + 0.1 && by < c.y1 - 0.1) ys.push(by);
                }
            }
        }
        ys.sort(function(a, b) { return a - b; });

        var uniqY = [ys[0]];
        for (var yi = 1; yi < ys.length; ++yi) {
            if (ys[yi] - uniqY[uniqY.length - 1] > 0.1) uniqY.push(ys[yi]);
        }

        var parts = [];
        for (var si = 0; si + 1 < uniqY.length; ++si) {
            var sy0 = uniqY[si];
            var sy1 = uniqY[si + 1];
            var ym = 0.5 * (sy0 + sy1);
            var excl = [];

            for (var hi = 0; hi < clamped.length; ++hi) {
                var hc = clamped[hi];
                if (ym <= hc.oy0 || ym >= hc.oy1) continue;
                var inset = 0;
                if (hc.rTop > 0.5 && ym < hc.oy0 + hc.rTop) {
                    var dyT = (hc.oy0 + hc.rTop) - ym;
                    inset = Math.max(0, hc.rTop - Math.sqrt(Math.max(0, hc.rTop * hc.rTop - dyT * dyT)));
                } else if (hc.rBot > 0.5 && ym > hc.oy1 - hc.rBot) {
                    var dyB = ym - (hc.oy1 - hc.rBot);
                    inset = Math.max(0, hc.rBot - Math.sqrt(Math.max(0, hc.rBot * hc.rBot - dyB * dyB)));
                }
                var ex0 = Math.max(0, hc.ox0 + inset);
                var ex1 = Math.min(totalW, hc.ox1 - inset);
                if (ex1 > ex0 + 0.1) excl.push([ex0, ex1]);
            }

            if (excl.length === 0) {
                parts.push("M0 " + sy0.toFixed(2) + "L" + totalW.toFixed(2) + " " + sy0.toFixed(2) +
                           "L" + totalW.toFixed(2) + " " + sy1.toFixed(2) + "L0 " + sy1.toFixed(2) + "Z");
                continue;
            }

            excl.sort(function(a, b) { return a[0] - b[0]; });
            var cur = 0;
            for (var ei = 0; ei < excl.length; ++ei) {
                var a0 = excl[ei][0];
                var a1 = excl[ei][1];
                if (a0 > cur + 0.1) {
                    parts.push("M" + cur.toFixed(2) + " " + sy0.toFixed(2) +
                               "L" + a0.toFixed(2) + " " + sy0.toFixed(2) +
                               "L" + a0.toFixed(2) + " " + sy1.toFixed(2) +
                               "L" + cur.toFixed(2) + " " + sy1.toFixed(2) + "Z");
                }
                if (a1 > cur) cur = a1;
            }
            if (cur < totalW - 0.1) {
                parts.push("M" + cur.toFixed(2) + " " + sy0.toFixed(2) +
                           "L" + totalW.toFixed(2) + " " + sy0.toFixed(2) +
                           "L" + totalW.toFixed(2) + " " + sy1.toFixed(2) +
                           "L" + cur.toFixed(2) + " " + sy1.toFixed(2) + "Z");
            }
        }
        return parts.join("");
    }

    function logOverviewMaskDiag() {
        var holes = root.computeOverviewHoleRects();
        var dpr = (root.Window.window && root.Window.window.devicePixelRatio) ? root.Window.window.devicePixelRatio : 1.0;
        console.log("[OverviewMaskDiag] qml liveGpu=" + root.liveGpuPreviewOn +
                    " size=" + root.width + "x" + root.height +
                    " dpr=" + dpr.toFixed(2) +
                    " cards=" + spacesRepeater.count +
                    " holes=" + holes.length +
                    " bgAlpha=" + (root.overviewScrimBaseColor.a * root.bgEnterOpacity).toFixed(3));
        for (var i = 0; i < holes.length && i < 12; ++i) {
            var h = holes[i];
            console.log("[OverviewMaskDiag]   hole[" + i + "] wid=" + h.wid +
                        " rect=(" + h.x.toFixed(1) + "," + h.y.toFixed(1) + " " +
                        h.w.toFixed(1) + "x" + h.h.toFixed(1) + ") r=" + h.r.toFixed(1));
        }
    }

    onEnterProgressChanged: {
        if (enterProgress >= 0.999 && !exiting && !diagLoggedForOpen && visible) {
            diagLoggedForOpen = true;
            Qt.callLater(root.logOverviewMaskDiag);
        }
    }

    // Full-screen plain blur scrim built from disjoint solid triangles excluding live preview holes
    Shape {
        id: overviewBg
        objectName: "overviewBgScrim"
        anchors.fill: parent
        preferredRendererType: Shape.GeometryRenderer
        visible: root.bgEnterOpacity > 0.005

        readonly property int _animDeps: root.spacesRev + (root.liveGpuPreviewOn ? 1000 : 0) +
                                         (root.dragKind === "window" ? 100 : 0)
        readonly property string _scrollDeps: {
            var _ = _animDeps;
            var s = "";
            for (var i = 0; i < spacesRepeater.count; ++i) {
                var c = spacesRepeater.itemAt(i);
                if (c) s += Math.round(c.spreadScrollY || 0) + ":" + (c.scale || 1).toFixed(3) + ":" + Math.round(c.x || 0) + ",";
            }
            return s;
        }
        readonly property var cutoutHoles: {
            var _dep1 = root.spacesRev;
            var _dep2 = root.liveGpuPreviewOn;
            var _dep3 = root.enterProgress;
            var _dep4 = stageHost.animStageIndex;
            var _dep5 = root.width;
            var _dep6 = root.height;
            var _dep7 = root.dragWindowId;
            var _dep8 = root.dragKind;
            var _dep9 = _scrollDeps;
            var _dep10 = root.workspaceCards;
            if (!_dep2) return [];
            return root.computeOverviewHoleRects();
        }
        readonly property string cutoutSvg: root.buildScrimSvgPath(width, height, cutoutHoles)

        ShapePath {
            strokeWidth: -1
            strokeColor: "transparent"
            fillRule: ShapePath.WindingFill
            fillColor: Qt.rgba(root.overviewScrimBaseColor.r,
                               root.overviewScrimBaseColor.g,
                               root.overviewScrimBaseColor.b,
                               root.overviewScrimBaseColor.a * root.bgEnterOpacity)

            PathSvg {
                path: overviewBg.cutoutSvg
            }
        }
    }

    // Empty backdrop click dismisses folder popover or closes overview
    MouseArea {
        anchors.fill: parent
        z: 0
        onClicked: {
            if (root.folderOpen) {
                root.activeFolder = null;
                searchInput.forceActiveFocus();
            } else if (typeof bridge !== "undefined" && bridge) {
                bridge.closeAllFlyouts();
            }
        }
    }

    Timer {
        id: carouselWheelDebounce
        interval: 170
        repeat: false
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Escape) {
            if (root.dragKind.length > 0) {
                root.cancelDrag();
            } else if (root.folderOpen) {
                root.activeFolder = null;
                searchInput.forceActiveFocus();
            } else if (root.searchText.length > 0) {
                root.searchText = "";
            } else if (typeof bridge !== "undefined" && bridge) {
                bridge.closeAllFlyouts();
            }
            event.accepted = true;
        } else if (event.key === Qt.Key_Left && !root.folderOpen && (!searchInput.activeFocus || root.searchText.length === 0)) {
            if (root.stageIndex > 0) root.selectCarouselWorkspace(root.stageIndex - 1, true);
            event.accepted = true;
        } else if (event.key === Qt.Key_Right && !root.folderOpen && (!searchInput.activeFocus || root.searchText.length === 0)) {
            if (root.stageIndex < root.workspaceCards.length - 1) root.selectCarouselWorkspace(root.stageIndex + 1, true);
            event.accepted = true;
        } else if ((event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) && !root.folderOpen && root.searchText.length === 0) {
            var step = (event.key === Qt.Key_Backtab || (event.modifiers & Qt.ShiftModifier)) ? -1 : 1;
            var nextIdx = (root.stageIndex + step + root.workspaceCards.length) % Math.max(1, root.workspaceCards.length);
            root.selectCarouselWorkspace(nextIdx, true);
            event.accepted = true;
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !root.folderOpen && root.searchText.trim().length === 0 &&
                   (root.stageNavActive ||
                    (root.stageIndex >= 0 && root.stageIndex < root.workspaceCards.length &&
                     root.workspaceCards[root.stageIndex].wsId !== root.currentWorkspaceId))) {
            root.activateSelectedStageWorkspace();
            event.accepted = true;
        }
    }

    // ── Main Content Stage + Search Pill + 2-Row App Strip ────────
    Item {
        id: contentArea
        anchors.fill: parent
        anchors.topMargin: Math.round(root.topBarBottomOffset + 10)
        anchors.bottomMargin: 16
        z: 1

        // Responsive vertical tiers: shrink to 1 compact row, then collapse the app strip
        // before ever squeezing the desktop preview stage at small logical heights (e.g.
        // 960x540, 910x512, or 1280x720 @ 200%).
        readonly property bool stripCollapsed: (height < 430) && !root.isSearchActive
        readonly property bool stripCompact: (height < 590) && !stripCollapsed
        readonly property int stripRows: stripCompact ? 1 : 2
        readonly property int stripColsPerView: Math.max(4, Math.min(9, Math.floor((width - 130) / (stripCompact ? 98 : 124))))
        readonly property int tileW: stripCompact ? 84 : 108
        readonly property int tileH: stripCompact ? 72 : 94
        readonly property int squircleSize: stripCompact ? 46 : 62
        readonly property int appIconSize: stripCompact ? 30 : 42
        readonly property int tileLabelPx: stripCompact ? 10 : 11
        readonly property int stripColSpacing: stripCompact ? 12 : 16
        readonly property int stripRowSpacing: stripCompact ? 6 : 10
        readonly property int stripHeight: stripCollapsed ? 0 : ((tileH * stripRows) + (stripRows - 1) * stripRowSpacing + 4)
        readonly property int verticalGap: stripCollapsed ? 8 : (stripCompact ? 10 : 16)
        readonly property int searchPillH: (stripCollapsed || stripCompact) ? 34 : 40

        // ── 1. Cylindrical Horizontal Workspace Stage Carousel ───
        Item {
            id: stageHost
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: searchBarHost.top
            anchors.bottomMargin: contentArea.verticalGap
            clip: root.enterProgress >= 0.999

            property real animStageIndex: root.stageIndex
            Behavior on animStageIndex {
                NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
            }

            readonly property int headerBandH: 26
            readonly property int previewPad: 6
            readonly property int cardMaxW: Math.round(width * 0.64)
            readonly property int cardMaxH: Math.max(48, height - headerBandH - 22)
            readonly property int cardW: Math.min(cardMaxW, Math.round(cardMaxH * 1.6))
            readonly property int cardH: Math.round(cardW * 0.625)
            readonly property int cardStride: Math.round(cardW * 0.94)
            readonly property real fullScreenCardScale: (cardW > 0 && cardH > 0)
                                                        ? Math.max(root.width / cardW, root.height / cardH) : 1.75

            function pushCardMetrics() {
                if (typeof bridge !== "undefined" && bridge &&
                    typeof bridge.setOverviewCardMetrics === "function" &&
                    cardW > 160 && cardH > 100) {
                    bridge.setOverviewCardMetrics(cardW - 2 * previewPad, cardH - 2 * previewPad);
                }
            }
            onCardWChanged: pushCardMetrics()
            onCardHChanged: pushCardMetrics()
            Component.onCompleted: pushCardMetrics()

            // Horizontal wheel / trackpad swipe switches workspaces in carousel
            MouseArea {
                anchors.fill: parent
                z: 0
                onClicked: {
                    if (root.folderOpen) {
                        root.activeFolder = null;
                    } else if (typeof bridge !== "undefined" && bridge) {
                        bridge.closeAllFlyouts();
                    }
                }
                onWheel: (wheel) => {
                    if (carouselWheelDebounce.running) return;
                    var delta = Math.abs(wheel.angleDelta.x) >= Math.abs(wheel.angleDelta.y)
                              ? wheel.angleDelta.x : wheel.angleDelta.y;
                    if (delta < -15 && root.stageIndex < root.workspaceCards.length - 1) {
                        root.selectCarouselWorkspace(root.stageIndex + 1);
                        carouselWheelDebounce.restart();
                    } else if (delta > 15 && root.stageIndex > 0) {
                        root.selectCarouselWorkspace(root.stageIndex - 1);
                        carouselWheelDebounce.restart();
                    }
                }
            }

            Repeater {
                id: spacesRepeater
                model: root.workspaceCards.length
                onItemAdded: root.spacesRev += 1
                onItemRemoved: root.spacesRev += 1
                onCountChanged: root.spacesRev += 1

                delegate: Item {
                    id: spaceCard
                    required property int index
                    readonly property var modelData: (index >= 0 && index < root.workspaceCards.length) ? root.workspaceCards[index] : ({})
                    readonly property int wsId: modelData.wsId || (index + 1)
                    readonly property bool isCentered: index === root.stageIndex
                    readonly property bool isCurrent: root.currentWorkspaceId === wsId
                    readonly property real spreadScrollY: spreadFlick.contentY
                    readonly property bool isFullscreenSpace: modelData.isFullscreen === true
                    readonly property bool isDropTarget: root.dragKind.length > 0 && root.hoveredDropWsId === wsId
                    readonly property bool dropValid: isDropTarget && !isFullscreenSpace && !(root.dragKind === "window" && root.dragSourceWsId === wsId)
                    readonly property var wsWindows: modelData.windows || []

                    readonly property real delta: index - stageHost.animStageIndex
                    readonly property real absDelta: Math.abs(delta)
                    readonly property real cylindricalScale: Math.max(0.76, 1.0 - absDelta * 0.14)
                    readonly property real enterPrimaryScale: root.exiting
                        ? (isCentered ? (0.94 + 0.06 * root.enterProgress) : cylindricalScale * (0.94 + 0.06 * root.enterProgress))
                        : (isCentered
                           ? (1.0 + (1.0 - root.enterProgress) * (stageHost.fullScreenCardScale - 1.0))
                           : cylindricalScale)
                    readonly property real sideEnterOpacity: root.exiting
                        ? root.enterProgress
                        : (isCentered ? 1.0 : Math.max(0.0, (root.enterProgress - 0.18) / 0.82))
                    readonly property real sideEnterShiftX: (isCentered || root.exiting)
                        ? 0.0 : ((1.0 - root.enterProgress) * (delta > 0 ? 110 : -110))
                    readonly property real baseY: Math.round((stageHost.height - height) / 2 + Math.min(2.0, absDelta) * absDelta * 12)
                    readonly property real thumbCenterInRootY: contentArea.y + stageHost.y + baseY + stageHost.headerBandH + 6 + stageHost.cardH / 2
                    readonly property real primaryEnterShiftY: (isCentered && !root.exiting)
                        ? ((1.0 - root.enterProgress) * ((root.height / 2) - thumbCenterInRootY))
                        : 0.0
                    readonly property string stageTitle: {
                        if (isFullscreenSpace) {
                            return modelData.label || "Fullscreen";
                        }
                        var activeTitle = "";
                        for (var i = 0; i < wsWindows.length; ++i) {
                            var w = wsWindows[i];
                            if (w.isFocused) {
                                activeTitle = w.title || w.appId || "";
                                break;
                            }
                            if (activeTitle.length === 0 && !w.isMinimized) {
                                activeTitle = w.title || w.appId || "";
                            }
                        }
                        var wsName = modelData.label || ("Desktop " + wsId);
                        return activeTitle.length > 0 ? (activeTitle + "  —  " + wsName) : wsName;
                    }

                    width: stageHost.cardW
                    height: stageHost.cardH + stageHost.headerBandH + 6
                    x: Math.round((stageHost.width - width) / 2 + delta * stageHost.cardStride + sideEnterShiftX)
                    y: Math.round(baseY + primaryEnterShiftY)
                    z: 100 - Math.round(absDelta * 10)
                    visible: absDelta < 2.2 && opacity > 0.01
                    transformOrigin: Item.Center
                    scale: dropValid ? (enterPrimaryScale * 1.03) : enterPrimaryScale
                    opacity: Math.max(0.0, 1.0 - absDelta * 0.22) * sideEnterOpacity

                    Behavior on scale {
                        enabled: root.enterProgress >= 0.99 && !root.exiting
                        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                    }

                    // Clean window/workspace title above top-left of card
                    Item {
                        id: cardHeaderRow
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: stageHost.headerBandH
                        opacity: spaceCard.isCentered ? Math.max(0.0, (root.enterProgress - 0.35) / 0.65) : 1.0

                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 4
                                anchors.verticalCenter: parent.verticalCenter
                                visible: spaceCard.isCurrent
                                color: root.acc.primary
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, stageHost.cardW - 96)
                                text: spaceCard.stageTitle
                                color: spaceCard.isCentered ? root.pal.textPrimary : root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: spaceCard.isCentered ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                            }
                        }

                        // Subtle open-windows count badge on top-right
                        Rectangle {
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            visible: spaceCard.wsWindows.length > 0
                            height: 20
                            width: winCountTxt.implicitWidth + 14
                            radius: 10
                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08)

                            Text {
                                id: winCountTxt
                                anchors.centerIn: parent
                                text: spaceCard.isFullscreenSpace
                                      ? "Fullscreen"
                                      : (spaceCard.wsWindows.length + (spaceCard.wsWindows.length === 1 ? " window" : " windows"))
                                color: root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                        }
                    }

                    // 16:10 Workspace Preview Stage Frame (radius: 0 -> 16 on entrance shrink)
                    Rectangle {
                        id: thumbFrame
                        anchors.top: cardHeaderRow.bottom
                        anchors.topMargin: 6
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: stageHost.cardH
                        radius: (spaceCard.isCentered && !root.exiting)
                                ? Math.round(16 * Math.min(1.0, root.enterProgress * 1.35))
                                : 16
                        readonly property int borderW: (!root.exiting && spaceCard.isCentered && root.enterProgress < 0.25) ? 0
                                                       : ((spaceCard.dropValid || spaceCard.isCurrent) ? 2 : 1)
                        readonly property color borderColor: spaceCard.dropValid
                                                             ? root.acc.primary
                                                             : (spaceCard.isCurrent
                                                                ? root.acc.primary
                                                                : (cardMouse.containsMouse ? root.pal.glassTextSecondary : root.pal.borderHairline))
                        // Single source of truth: wallpaper, outer rounded mask, hole mask, and drop overlay
                        // all fill strictly to the inner edge of the card border with innerRadius = radius - borderW.
                        readonly property real cardInset: borderW
                        readonly property real innerRadius: Math.max(0, radius - cardInset)
                        color: (root.liveGpuPreviewOn && spaceCard.wsWindows.length > 0)
                               ? "transparent"
                               : (root.isDark ? Qt.rgba(30/255, 31/255, 36/255, 0.90) : Qt.rgba(232/255, 234/255, 240/255, 0.92))
                        border.width: 0

                        // Rounded inner-corner mask sized identically to thumbBackdropOuter
                        Item {
                            id: cardOuterMask
                            anchors.fill: thumbBackdropOuter
                            visible: false
                            layer.enabled: thumbFrame.innerRadius > 0
                            layer.smooth: true

                            Rectangle {
                                anchors.fill: parent
                                radius: thumbFrame.innerRadius
                                color: "#FFFFFF"
                            }
                        }

                        // Per-card hole mask sized identically to thumbBackdropOuter so MultiEffect UVs align 1:1
                        Item {
                            id: cardHoleMask
                            anchors.fill: thumbBackdropOuter
                            visible: false
                            layer.enabled: root.liveGpuPreviewOn && spaceCard.wsWindows.length > 0
                            layer.smooth: true

                            readonly property real padDelta: stageHost.previewPad - thumbFrame.cardInset

                            Repeater {
                                model: (root.liveGpuPreviewOn && spaceCard.wsWindows.length > 0) ? spaceCard.wsWindows : []
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool isMin: modelData.isMinimized === true
                                    readonly property real bInset: (modelData.borderW !== undefined) ? modelData.borderW : ((modelData.isFocused === true) ? 2 : 1)
                                    readonly property real rawW: Math.max(48, Math.round((modelData.normW || 0.44) * spreadFlick.contentWidth))
                                    readonly property real rawH: Math.max(40, Math.round((modelData.normH || 0.50) * spreadFlick.contentHeight))
                                    readonly property real titleH: (modelData.titleBarH !== undefined) ? modelData.titleBarH : Math.min(26, Math.max(22, Math.round(rawH * 0.13)))
                                    readonly property real relTop: Math.round((modelData.normY || 0.06) * spreadFlick.contentHeight) - spreadFlick.contentY + titleH
                                    readonly property real relBot: Math.round((modelData.normY || 0.06) * spreadFlick.contentHeight) - spreadFlick.contentY + rawH - bInset
                                    readonly property real cy0: Math.max(0, relTop)
                                    readonly property real cy1: Math.min(spreadFlick.height, relBot)
                                    visible: !isMin && !!modelData.windowId && cy1 > cy0
                                    color: "#FFFFFF"
                                    topLeftRadius: 0
                                    topRightRadius: 0
                                    bottomLeftRadius: Math.max(0, 10 - bInset)
                                    bottomRightRadius: Math.max(0, 10 - bInset)
                                    x: Math.round(cardHoleMask.padDelta + (modelData.normX || 0.04) * spreadFlick.contentWidth + bInset)
                                    y: Math.round(cardHoleMask.padDelta + cy0)
                                    width: Math.max(8, rawW - 2 * bInset)
                                    height: Math.max(0, Math.round(cy1 - cy0))
                                }
                            }
                        }

                        // Outer wrapper rounds wallpaper corners to exact innerRadius = radius - borderW
                        Item {
                            id: thumbBackdropOuter
                            anchors.fill: parent
                            anchors.margins: thumbFrame.cardInset
                            layer.enabled: thumbFrame.innerRadius > 0
                            layer.effect: MultiEffect {
                                maskEnabled: true
                                maskSource: cardOuterMask
                                maskThresholdMin: 0.5
                                maskSpreadAtMin: 0.0
                            }

                            // Theme-aware Live Wallpaper Backdrop (punches alpha=0 holes for live preview windows)
                            Item {
                                id: thumbBackdropGroup
                                anchors.fill: parent
                                layer.enabled: root.liveGpuPreviewOn && spaceCard.wsWindows.length > 0
                                layer.effect: MultiEffect {
                                    maskEnabled: true
                                    maskInverted: true
                                    maskSource: cardHoleMask
                                    maskThresholdMin: 0.5
                                    maskSpreadAtMin: 0.0
                                }

                                Image {
                                    id: thumbBgImg
                                    anchors.fill: parent
                                    source: root.wallpaperSource
                                    sourceSize.width: 1280
                                    sourceSize.height: 800
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: false
                                    cache: true
                                    visible: status === Image.Ready
                                }

                                // Gradient fallback if image unavailable
                                Rectangle {
                                    anchors.fill: parent
                                    visible: thumbBgImg.status !== Image.Ready
                                    gradient: Gradient {
                                        GradientStop { position: 0.0; color: root.isDark ? "#232936" : "#DCE5F2" }
                                        GradientStop { position: 1.0; color: root.isDark ? "#171A21" : "#EAE6DC" }
                                    }
                                }
                            }
                        }

                        // Subtle inner specular highlight along flat top span (never pokes past rounded corners)
                        Rectangle {
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.topMargin: thumbFrame.cardInset
                            anchors.leftMargin: thumbFrame.cardInset + thumbFrame.innerRadius
                            anchors.rightMargin: thumbFrame.cardInset + thumbFrame.innerRadius
                            height: 1
                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.48)
                        }

                        // Non-Overlapping Spread Live Mini-Windows inside Workspace (scrollable for 10+)
                        Flickable {
                            id: spreadFlick
                            anchors.fill: parent
                            anchors.margins: stageHost.previewPad
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            contentWidth: width
                            readonly property real heightRatio: (spaceCard.modelData && spaceCard.modelData.spreadHeightRatio > 1.0)
                                                                ? spaceCard.modelData.spreadHeightRatio : 1.0
                            contentHeight: Math.round(height * heightRatio)
                            interactive: contentHeight > height + 1

                            Repeater {
                                model: spaceCard.wsWindows

                                delegate: Rectangle {
                                    id: miniWin
                                    required property var modelData
                                    readonly property bool isFocusedWin: modelData.isFocused === true
                                    readonly property bool isMinimizedWin: modelData.isMinimized === true
                                    readonly property bool beingDragged: root.dragKind === "window" && root.dragWindowId === modelData.windowId
                                    readonly property bool isHoveredWin: miniWinMouse.containsMouse || miniCloseBtn.containsCloseHover

                                    x: Math.round((modelData.normX || 0.04) * spreadFlick.contentWidth)
                                    y: Math.round((modelData.normY || 0.06) * spreadFlick.contentHeight)
                                    width: Math.max(48, Math.round((modelData.normW || 0.44) * spreadFlick.contentWidth))
                                    height: Math.max(40, Math.round((modelData.normH || 0.50) * spreadFlick.contentHeight))
                                    radius: 10
                                    clip: true
                                    opacity: beingDragged ? 0.30 : (isMinimizedWin ? 0.88 : 1.0)
                                    color: miniWin.useLiveGpuHole
                                           ? "transparent"
                                           : (root.isDark ? Qt.rgba(28/255, 27/255, 24/255, 0.92) : Qt.rgba(252/255, 251/255, 248/255, 0.95))
                                    border.color: isFocusedWin
                                                  ? root.acc.primary
                                                  : (isHoveredWin
                                                     ? (root.isDark ? Qt.rgba(1, 1, 1, 0.42) : Qt.rgba(0, 0, 0, 0.30))
                                                     : (root.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.16)))
                                    border.width: (modelData.borderW !== undefined) ? modelData.borderW : (isFocusedWin ? 2 : 1)

                                    // Mini Window Titlebar Chrome (one unified card: rounded top, straight bottom seam)
                                    Rectangle {
                                        id: miniTitleBar
                                        readonly property real bInset: miniWin.border.width
                                        readonly property real fullTitleH: (miniWin.modelData.titleBarH !== undefined)
                                                                           ? miniWin.modelData.titleBarH
                                                                           : Math.min(26, Math.max(22, Math.round(parent.height * 0.13)))
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.topMargin: bInset
                                        anchors.leftMargin: bInset
                                        anchors.rightMargin: bInset
                                        height: Math.max(14, fullTitleH - bInset)
                                        topLeftRadius: Math.max(0, 10 - bInset)
                                        topRightRadius: Math.max(0, 10 - bInset)
                                        bottomLeftRadius: 0
                                        bottomRightRadius: 0
                                        z: 2
                                        color: {
                                            var br = root.isDark ? 28 / 255.0 : 252 / 255.0;
                                            var bg = root.isDark ? 27 / 255.0 : 251 / 255.0;
                                            var bb = root.isDark ? 24 / 255.0 : 248 / 255.0;
                                            var ba = root.isDark ? 0.92 : 0.94;
                                            if (!isFocusedWin) return Qt.rgba(br, bg, bb, ba);
                                            var ac = Qt.color(root.acc.primary);
                                            var t = root.isDark ? 0.24 : 0.16;
                                            return Qt.rgba(br * (1.0 - t) + ac.r * t,
                                                           bg * (1.0 - t) + ac.g * t,
                                                           bb * (1.0 - t) + ac.b * t,
                                                           ba);
                                        }

                                        Text {
                                            anchors.fill: parent
                                            anchors.leftMargin: 9
                                            anchors.rightMargin: miniCloseBtn.visible ? (miniCloseBtn.width + miniCloseBtn.anchors.rightMargin + 6) : 9
                                            verticalAlignment: Text.AlignVCenter
                                            text: (miniWin.modelData.title || miniWin.modelData.appId || "") +
                                                  (miniWin.isMinimizedWin ? " (Minimized)" : "")
                                            color: root.pal.textPrimary
                                            font.family: "Inter"
                                            font.pixelSize: 10
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                            visible: miniWin.width >= 90 && miniTitleBar.height >= 14
                                        }

                                        // Reuse canonical Tinexus window close button (vertically centered, even right padding)
                                        WindowControls {
                                            id: miniCloseBtn
                                            objectName: "miniCloseBtn_" + (miniWin.modelData.windowId || "")
                                            anchors.right: parent.right
                                            anchors.rightMargin: Math.max(2, Math.round((parent.height - height) * 0.5))
                                            anchors.verticalCenter: parent.verticalCenter
                                            z: 6
                                            showMaximize: false
                                            showMinimize: false
                                            emitCloseSignal: true
                                            isDark: root.isDark
                                            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                                            visible: miniWin.isHoveredWin && !miniWin.beingDragged && !!miniWin.modelData.windowId && miniWin.width >= 60
                                            onCloseRequested: {
                                                if (typeof bridge !== "undefined" && bridge && miniWin.modelData.windowId) {
                                                    bridge.closeWindow(miniWin.modelData.windowId);
                                                }
                                            }
                                        }
                                    }

                                    readonly property int liveThumbRev: (typeof bridge !== "undefined" && bridge && bridge.thumbRevs && miniWin.modelData.windowId)
                                                                        ? (bridge.thumbRevs[miniWin.modelData.windowId] || 0) : 0
                                    readonly property int liveThumbEpoch: (typeof bridge !== "undefined" && bridge) ? bridge.thumbEpoch : 0
                                    readonly property bool useLiveGpuHole: (typeof bridge !== "undefined" && bridge && bridge.livePreviewGpuActive) &&
                                                                           !miniWin.isMinimizedWin &&
                                                                           !!miniWin.modelData.windowId && spaceCard.visible

                                    // Zero-drift Design (b) compositor live texture slot (straight top seam, rounded bottom)
                                    Item {
                                        id: livePreviewSlot
                                        anchors.top: miniTitleBar.bottom
                                        anchors.topMargin: 0
                                        anchors.left: parent.left
                                        anchors.leftMargin: miniWin.border.width
                                        anchors.right: parent.right
                                        anchors.rightMargin: miniWin.border.width
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: miniWin.border.width
                                        z: 1
                                        visible: miniWin.useLiveGpuHole

                                        function syncRegistration() {
                                            if (typeof bridge === "undefined" || !bridge ||
                                                typeof bridge.registerPreviewItem !== "function") return;
                                            if (miniWin.useLiveGpuHole && miniWin.modelData.windowId) {
                                                bridge.registerPreviewItem(
                                                    livePreviewSlot,
                                                    String(miniWin.modelData.windowId),
                                                    Math.max(0, 10.0 - miniWin.border.width),
                                                    false,
                                                    spaceCard.isCentered,
                                                    100 - Math.round(spaceCard.absDelta * 10),
                                                    "overview",
                                                    spreadFlick,
                                                    0.0,
                                                    0.0);
                                            } else {
                                                bridge.unregisterPreviewItem(livePreviewSlot);
                                            }
                                        }

                                        onVisibleChanged: syncRegistration()
                                        readonly property int previewZOrder: 100 - Math.round(spaceCard.absDelta * 10)
                                        readonly property bool previewIsCentered: spaceCard.isCentered
                                        readonly property string previewWinId: miniWin.modelData.windowId ? String(miniWin.modelData.windowId) : ""
                                        readonly property real previewBorderW: miniWin.border.width
                                        onPreviewZOrderChanged: if (visible) syncRegistration()
                                        onPreviewIsCenteredChanged: if (visible) syncRegistration()
                                        onPreviewWinIdChanged: if (visible) syncRegistration()
                                        onPreviewBorderWChanged: if (visible) syncRegistration()
                                        Component.onCompleted: syncRegistration()
                                        Component.onDestruction: {
                                            if (typeof bridge !== "undefined" && bridge &&
                                                typeof bridge.unregisterPreviewItem === "function") {
                                                bridge.unregisterPreviewItem(livePreviewSlot);
                                            }
                                        }
                                    }

                                    // Fallback SHM Thumbnail (used for minimized windows, software GPU, or fallback)
                                    Image {
                                        id: miniThumbImg
                                        anchors.top: miniTitleBar.bottom
                                        anchors.topMargin: 0
                                        anchors.left: parent.left
                                        anchors.leftMargin: miniWin.border.width
                                        anchors.right: parent.right
                                        anchors.rightMargin: miniWin.border.width
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: miniWin.border.width
                                        z: 1
                                        asynchronous: false
                                        cache: false
                                        smooth: true
                                        fillMode: Image.PreserveAspectCrop
                                        source: (miniWin.liveThumbRev > 0 && miniWin.modelData.windowId)
                                                ? ("image://windowthumb/" + miniWin.modelData.windowId + "?rev=" + miniWin.liveThumbRev + "_" + miniWin.liveThumbEpoch)
                                                : ""
                                        visible: !miniWin.useLiveGpuHole && source.toString().length > 0 && status === Image.Ready && implicitWidth > 4
                                    }

                                    // Fallback Centered App Icon (when thumbnail unavailable)
                                    Image {
                                        anchors.centerIn: parent
                                        anchors.verticalCenterOffset: 6
                                        width: Math.max(20, Math.min(48, Math.round(Math.min(parent.width, parent.height) * 0.34)))
                                        height: width
                                        sourceSize.width: 96
                                        sourceSize.height: 96
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://icon/" + (miniWin.modelData.iconName || "application-x-executable")
                                        visible: !miniWin.useLiveGpuHole && !miniThumbImg.visible
                                    }

                                    // Corner App Badge over Live Preview
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 6
                                        width: Math.max(18, Math.min(26, Math.round(Math.min(parent.width, parent.height) * 0.18)))
                                        height: width
                                        radius: 6
                                        z: 3
                                        visible: miniThumbImg.visible && miniWin.width >= 72
                                        color: root.isDark ? Qt.rgba(16/255, 16/255, 18/255, 0.78) : Qt.rgba(1, 1, 1, 0.84)
                                        border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12)
                                        border.width: 1

                                        Image {
                                            anchors.fill: parent
                                            anchors.margins: 3
                                            sourceSize.width: 48
                                            sourceSize.height: 48
                                            fillMode: Image.PreserveAspectFit
                                            source: "image://icon/" + (miniWin.modelData.iconName || "application-x-executable")
                                        }
                                    }

                                    // Mini-Window Drag Handle across Workspace Cards
                                    MouseArea {
                                        id: miniWinMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        preventStealing: true
                                        cursorShape: root.dragKind === "window" ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                        property real pressRootX: 0
                                        property real pressRootY: 0
                                        property bool draggingWin: false
                                        property bool dragCanceledThisPress: false

                                        onPressed: (mouse) => {
                                            mouse.accepted = true;
                                            var pt = miniWinMouse.mapToItem(root, mouse.x, mouse.y);
                                            pressRootX = pt.x;
                                            pressRootY = pt.y;
                                            draggingWin = false;
                                            dragCanceledThisPress = false;
                                        }
                                        onPositionChanged: (mouse) => {
                                            if (dragCanceledThisPress) return;
                                            if (!(mouse.buttons & Qt.LeftButton)) return;
                                            var pt = miniWinMouse.mapToItem(root, mouse.x, mouse.y);
                                            if (!draggingWin && (Math.abs(pt.x - pressRootX) > 6 || Math.abs(pt.y - pressRootY) > 6)) {
                                                draggingWin = true;
                                                root.startWindowDrag(miniWin.modelData.windowId,
                                                                     miniWin.modelData.title,
                                                                     miniWin.modelData.iconName,
                                                                     spaceCard.wsId,
                                                                     pt.x, pt.y);
                                            } else if (draggingWin) {
                                                root.updateDragPosition(pt.x, pt.y);
                                            }
                                        }
                                        onReleased: {
                                            if (dragCanceledThisPress) {
                                                dragCanceledThisPress = false;
                                                return;
                                            }
                                            if (draggingWin) {
                                                draggingWin = false;
                                                root.finishDrag();
                                            } else if (typeof bridge !== "undefined" && bridge) {
                                                if (spaceCard.isCentered) {
                                                    if (miniWin.modelData.windowId && typeof bridge.focusWindow === "function") {
                                                        bridge.focusWindow(String(miniWin.modelData.windowId));
                                                    } else {
                                                        bridge.switchWorkspace(spaceCard.wsId);
                                                    }
                                                    bridge.closeAllFlyouts();
                                                } else {
                                                    root.selectCarouselWorkspace(spaceCard.index);
                                                }
                                            }
                                        }
                                        onCanceled: {
                                            draggingWin = false;
                                            root.cancelDrag();
                                        }
                                        Connections {
                                            target: root
                                            function onDragKindChanged() {
                                                if (root.dragKind.length === 0 && miniWinMouse.draggingWin) {
                                                    miniWinMouse.draggingWin = false;
                                                    miniWinMouse.dragCanceledThisPress = true;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Pending app launch badge (stays inside Overview until window maps)
                        Rectangle {
                            readonly property var launchInfo: root.pendingLaunchByWs[String(spaceCard.wsId)]
                            visible: launchInfo !== undefined && !spaceCard.dropValid
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: thumbFrame.cardInset + 12
                            height: 28
                            width: Math.min(parent.width - 28, pendingLaunchTxt.implicitWidth + 24)
                            radius: 14
                            color: root.isDark ? Qt.rgba(24/255, 24/255, 27/255, 0.88) : Qt.rgba(255/255, 255/255, 255/255, 0.92)
                            border.color: root.acc.primary
                            border.width: 1
                            z: 5

                            Text {
                                id: pendingLaunchTxt
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - 18)
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: parent.launchInfo ? (qsTr("Opening %1…").arg(parent.launchInfo.name)) : ""
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }

                        // Drop Highlight Overlay when Dragging App or Mini-Window
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: thumbFrame.cardInset
                            radius: thumbFrame.innerRadius
                            visible: spaceCard.dropValid
                            color: root.acc.selected_tint
                            z: 5

                            Rectangle {
                                anchors.centerIn: parent
                                height: 32
                                width: dropBadgeTxt.implicitWidth + 24
                                radius: 16
                                color: root.acc.primary

                                Text {
                                    id: dropBadgeTxt
                                    anchors.centerIn: parent
                                    text: root.dragKind === "app" ? ("Launch on Desktop " + spaceCard.wsId)
                                                                  : ("Move to Desktop " + spaceCard.wsId)
                                    color: root.acc.btn_text
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        // Crisp border drawn above the rounded wallpaper so inner arc never shows an AA fringe
                        Rectangle {
                            id: thumbFrameBorder
                            anchors.fill: parent
                            z: 6
                            color: "transparent"
                            radius: thumbFrame.radius
                            border.color: thumbFrame.borderColor
                            border.width: thumbFrame.borderW
                        }

                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            z: -1
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (spaceCard.isCentered) {
                                    if (typeof bridge !== "undefined" && bridge) {
                                        bridge.switchWorkspace(spaceCard.wsId);
                                        bridge.closeAllFlyouts();
                                    }
                                } else {
                                    root.selectCarouselWorkspace(spaceCard.index);
                                }
                            }
                        }
                    }
                }
            }

            // Carousel Left Chevron Arrow
            Rectangle {
                visible: root.stageIndex > 0 && opacity > 0.01
                opacity: root.enterProgress
                anchors.left: parent.left
                anchors.leftMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 10
                width: 38
                height: 38
                radius: 19
                z: 150
                color: stagePrevMouse.pressed
                       ? root.pal.pressedFill
                       : (stagePrevMouse.containsMouse ? root.pal.hoverFill : (root.isDark ? Qt.rgba(25/255, 25/255, 28/255, 0.72) : Qt.rgba(255, 255, 255, 0.78)))
                border.color: stagePrevMouse.containsMouse ? root.acc.primary : root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "‹"
                    color: root.pal.textPrimary
                    font.pixelSize: 22
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: stagePrevMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.selectCarouselWorkspace(root.stageIndex - 1)
                }
            }

            // Carousel Right Chevron Arrow
            Rectangle {
                visible: root.stageIndex < root.workspaceCards.length - 1 && opacity > 0.01
                opacity: root.enterProgress
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 10
                width: 38
                height: 38
                radius: 19
                z: 150
                color: stageNextMouse.pressed
                       ? root.pal.pressedFill
                       : (stageNextMouse.containsMouse ? root.pal.hoverFill : (root.isDark ? Qt.rgba(25/255, 25/255, 28/255, 0.72) : Qt.rgba(255, 255, 255, 0.78)))
                border.color: stageNextMouse.containsMouse ? root.acc.primary : root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: root.pal.textPrimary
                    font.pixelSize: 22
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: stageNextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.selectCarouselWorkspace(root.stageIndex + 1)
                }
            }
        }

        // ── 2. Centered Frosted JellyFluid Search Pill (rises from bottom) ─
        Item {
            id: searchBarHost
            anchors.bottom: appsStripHost.top
            anchors.bottomMargin: contentArea.stripCollapsed ? 0 : contentArea.verticalGap
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(360, parent.width - 72)
            height: contentArea.searchPillH
            opacity: root.dockSlideProgress
            transform: Translate {
                y: Math.round((1.0 - root.dockSlideProgress) * 72)
            }

            JellyFluid {
                anchors.fill: parent
                materialType: "capsule"
                jellyStyleV1: true
                elevation: 2
                darkMode: root.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: 20
                shadowEnabled: true
                traceLabel: "AppGridSearchPill"
            }

            Rectangle {
                anchors.fill: parent
                radius: 20
                color: "transparent"
                border.color: searchInput.activeFocus ? root.acc.primary : root.pal.borderHairline
                border.width: searchInput.activeFocus ? 1.5 : 1
            }

            MouseArea {
                anchors.fill: parent
                onClicked: searchInput.forceActiveFocus()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 15
                anchors.rightMargin: 12
                spacing: 9

                Image {
                    Layout.preferredWidth: 15
                    Layout.preferredHeight: 15
                    sourceSize.width: 30
                    sourceSize.height: 30
                    source: "image://icon/edit-find-symbolic?color=" +
                            encodeURIComponent(searchInput.activeFocus ? root.acc.primary : root.pal.glassTextSecondary)
                    fillMode: Image.PreserveAspectFit
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        text: "Search"
                        color: root.pal.glassTextSecondary
                        font.family: "Inter"
                        font.pixelSize: 14
                        visible: searchInput.text.length === 0
                    }

                    TextInput {
                        id: searchInput
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        text: root.searchText
                        color: root.pal.textPrimary
                        selectionColor: root.acc.primary
                        selectedTextColor: root.acc.btn_text
                        font.family: "Inter"
                        font.pixelSize: 14
                        clip: true
                        focus: true
                        onTextEdited: root.searchText = text

                        Keys.onReturnPressed: (event) => {
                            root.handleSearchActivate();
                            event.accepted = true;
                        }
                        Keys.onEnterPressed: (event) => {
                            root.handleSearchActivate();
                            event.accepted = true;
                        }
                        Keys.onEscapePressed: (event) => {
                            if (root.dragKind.length > 0) {
                                root.cancelDrag();
                            } else if (root.folderOpen) {
                                root.activeFolder = null;
                            } else if (root.searchText.length > 0) {
                                root.searchText = "";
                            } else if (typeof bridge !== "undefined" && bridge) {
                                bridge.closeAllFlyouts();
                            }
                            event.accepted = true;
                        }
                        Keys.onLeftPressed: (event) => {
                            if (!root.folderOpen && text.length === 0 && root.stageIndex > 0) {
                                root.selectCarouselWorkspace(root.stageIndex - 1, true);
                                event.accepted = true;
                            }
                        }
                        Keys.onRightPressed: (event) => {
                            if (!root.folderOpen && text.length === 0 && root.stageIndex < root.workspaceCards.length - 1) {
                                root.selectCarouselWorkspace(root.stageIndex + 1, true);
                                event.accepted = true;
                            }
                        }
                        Keys.onTabPressed: (event) => {
                            if (!root.folderOpen && text.length === 0 && root.workspaceCards.length > 0) {
                                const dir = (event.modifiers & Qt.ShiftModifier) ? -1 : 1;
                                const nxt = (root.stageIndex + dir + root.workspaceCards.length) % root.workspaceCards.length;
                                root.selectCarouselWorkspace(nxt, true);
                                event.accepted = true;
                            }
                        }
                        Keys.onBacktabPressed: (event) => {
                            if (!root.folderOpen && text.length === 0 && root.workspaceCards.length > 0) {
                                const prv = (root.stageIndex - 1 + root.workspaceCards.length) % root.workspaceCards.length;
                                root.selectCarouselWorkspace(prv, true);
                                event.accepted = true;
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    radius: 10
                    visible: root.searchText.length > 0
                    color: clearMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: "✕"
                        color: root.pal.glassTextSecondary
                        font.pixelSize: 10
                        font.weight: Font.Bold
                    }

                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.searchText = "";
                            searchInput.forceActiveFocus();
                        }
                    }
                }
            }
        }

        // ── 3. Bottom 2-Row Horizontally Scrolling (X) App Strip (staggered bottom rise) ─
        Item {
            id: appsStripHost
            visible: !contentArea.stripCollapsed
            anchors.bottom: stripPaginationBar.top
            anchors.bottomMargin: contentArea.stripCollapsed ? 0 : (contentArea.stripCompact ? 4 : 8)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - (contentArea.stripCompact ? 228 : 210),
                            contentArea.stripColsPerView * contentArea.tileW +
                            Math.max(0, contentArea.stripColsPerView - 1) * contentArea.stripColSpacing + 16)
            height: contentArea.stripHeight
            opacity: root.dockSlideProgress
            transform: Translate {
                y: Math.round((1.0 - root.dockSlideProgress) * 96)
            }

            NumberAnimation {
                id: stripScrollAnim
                target: appsFlickable
                property: "contentX"
                duration: 210
                easing.type: Easing.OutCubic
            }

            // Empty search result feedback
            Row {
                anchors.centerIn: parent
                spacing: 10
                visible: root.activeSourceList.length === 0

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28
                    height: 28
                    source: "image://icon/edit-find-symbolic?color=" + encodeURIComponent(root.pal.glassTextSecondary)
                    opacity: 0.75
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.isSearchActive ? ("No apps matching \"" + root.searchText + "\"") : "No applications found"
                    color: root.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 13
                }
            }

            Flickable {
                id: appsFlickable
                anchors.fill: parent
                visible: root.activeSourceList.length > 0
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: Math.max(width, stripGrid.implicitWidth + 16)
                contentHeight: height

                Grid {
                    id: stripGrid
                    x: Math.max(8, Math.round((appsFlickable.width - width) / 2))
                    anchors.verticalCenter: parent.verticalCenter
                    rows: contentArea.stripRows
                    flow: Grid.TopToBottom
                    columnSpacing: contentArea.stripColSpacing
                    rowSpacing: contentArea.stripRowSpacing

                    Repeater {
                        id: appsRepeater
                        model: root.activeSourceList

                        delegate: Item {
                            id: tileRoot
                            required property var modelData
                            required property int index
                            readonly property bool isFolder: modelData.type === "folder"
                            readonly property string tileDropKey: isFolder
                                ? ("folder:" + (modelData.name || ""))
                                : (modelData.desktopId || "")
                            readonly property bool isDropTarget: root.dragKind === "app" &&
                                root.hoveredDropAppId.length > 0 &&
                                root.hoveredDropAppId === tileDropKey

                            width: contentArea.tileW
                            height: contentArea.tileH

                            MouseArea {
                                id: tileMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                property real pressRootX: 0
                                property real pressRootY: 0
                                property bool draggingApp: false

                                onPressed: (mouse) => {
                                    var pt = tileMouse.mapToItem(root, mouse.x, mouse.y);
                                    if (mouse.button === Qt.RightButton) {
                                        draggingApp = false;
                                        if (!tileRoot.isFolder && typeof bridge !== "undefined" && bridge) {
                                            var did = tileRoot.modelData.desktopId || "";
                                            if (did.length > 0 && bridge.hasNewWindowAction(did)) {
                                                root.appTileMenuDesktopId = did;
                                                root.appTileMenuX = pt.x;
                                                root.appTileMenuY = pt.y;
                                                root.appTileMenuOpen = true;
                                            }
                                        }
                                        return;
                                    }
                                    root.appTileMenuOpen = false;
                                    pressRootX = pt.x;
                                    pressRootY = pt.y;
                                    draggingApp = false;
                                }
                                onPositionChanged: (mouse) => {
                                    if (!(mouse.buttons & Qt.LeftButton)) return;
                                    var pt = tileMouse.mapToItem(root, mouse.x, mouse.y);
                                    if (!draggingApp && (Math.abs(pt.x - pressRootX) > 8 || Math.abs(pt.y - pressRootY) > 8)) {
                                        draggingApp = true;
                                        if (tileRoot.isFolder) {
                                            root.startFolderDrag(tileRoot.modelData.name, "folder", pt.x, pt.y);
                                        } else {
                                            root.startAppDrag(tileRoot.modelData.name,
                                                              tileRoot.modelData.icon,
                                                              tileRoot.modelData.exec,
                                                              pt.x, pt.y,
                                                              tileRoot.modelData.desktopId || "",
                                                              "");
                                        }
                                    } else if (draggingApp) {
                                        root.updateDragPosition(pt.x, pt.y);
                                    }
                                }
                                onReleased: (mouse) => {
                                    if (mouse.button !== Qt.LeftButton) return;
                                    if (draggingApp) {
                                        draggingApp = false;
                                        root.finishDrag();
                                    } else {
                                        if (tileRoot.isFolder) {
                                            root.activeFolder = tileRoot.modelData;
                                        } else if (typeof bridge !== "undefined" && bridge) {
                                            bridge.launchAppWithId(tileRoot.modelData.exec, tileRoot.modelData.desktopId || "");
                                            bridge.closeAllFlyouts();
                                        }
                                    }
                                }
                                onCanceled: {
                                    draggingApp = false;
                                    root.cancelDrag();
                                }
                            }

                            // Vertical insertion line for edge reorder
                            Rectangle {
                                readonly property bool showHere: (root.dragKind === "app" || root.dragKind === "folder") &&
                                    !root.hoveredReorderInFolder &&
                                    root.hoveredReorderKey.length > 0 &&
                                    root.hoveredReorderKey === tileRoot.tileDropKey
                                visible: showHere
                                x: root.hoveredReorderAfter ? (parent.width - 2) : -1
                                y: 8
                                width: 3
                                height: Math.max(24, contentArea.squircleSize + 4)
                                radius: 1.5
                                color: root.acc.primary
                                z: 12
                            }

                            Column {
                                anchors.centerIn: parent
                                width: parent.width
                                spacing: 6

                                // Squircle Tile Icon Container (radius: 16)
                                Rectangle {
                                    id: squircle
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: contentArea.squircleSize
                                    height: contentArea.squircleSize
                                    radius: contentArea.stripCompact ? 13 : 16
                                    scale: tileRoot.isDropTarget
                                           ? 1.12
                                           : (tileMouse.pressed ? 0.94 : (tileMouse.containsMouse ? 1.07 : 1.0))
                                    color: tileRoot.isDropTarget
                                           ? root.acc.selected_tint
                                           : (tileRoot.isFolder
                                              ? (root.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(255, 255, 255, 0.72))
                                              : (tileMouse.containsMouse
                                                 ? (root.isDark ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(255, 255, 255, 0.84))
                                                 : (root.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(255, 255, 255, 0.48))))
                                    border.color: (tileRoot.isDropTarget || tileMouse.containsMouse)
                                                  ? root.acc.primary : root.pal.borderHairline
                                    border.width: tileRoot.isDropTarget ? 2.5 : (tileMouse.containsMouse ? 1.5 : 1)

                                    Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
                                    Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                                    // Single App Icon
                                    Image {
                                        visible: !tileRoot.isFolder
                                        anchors.centerIn: parent
                                        width: contentArea.appIconSize
                                        height: contentArea.appIconSize
                                        sourceSize.width: 84
                                        sourceSize.height: 84
                                        fillMode: Image.PreserveAspectFit
                                        source: !tileRoot.isFolder
                                                ? ("image://icon/" + ((tileRoot.modelData.icon && tileRoot.modelData.icon.length > 0)
                                                                      ? tileRoot.modelData.icon
                                                                      : "application-x-executable"))
                                                : ""
                                    }

                                    // 2x2 Mini-Icon Folder Preview
                                    Grid {
                                        visible: tileRoot.isFolder
                                        anchors.centerIn: parent
                                        columns: 2
                                        rows: 2
                                        spacing: contentArea.stripCompact ? 3 : 4

                                        Repeater {
                                            model: tileRoot.isFolder && tileRoot.modelData.previewIcons
                                                   ? tileRoot.modelData.previewIcons : []

                                            delegate: Image {
                                                required property string modelData
                                                width: contentArea.stripCompact ? 15 : 20
                                                height: contentArea.stripCompact ? 15 : 20
                                                sourceSize.width: 40
                                                sourceSize.height: 40
                                                fillMode: Image.PreserveAspectFit
                                                source: "image://icon/" + (modelData.length > 0 ? modelData : "application-x-executable")
                                            }
                                        }
                                    }
                                }

                                Text {
                                    width: parent.width - 4
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: tileRoot.modelData.name || ""
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: contentArea.tileLabelPx
                                    font.weight: tileMouse.containsMouse ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideRight
                                    maximumLineCount: 1
                                }
                            }
                        }
                    }
                }

                // Vertical/horizontal mouse wheel translates cleanly into horizontal X scrolling
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: (wheel) => {
                        var maxX = Math.max(0, appsFlickable.contentWidth - appsFlickable.width);
                        if (maxX <= 0) return;
                        var delta = Math.abs(wheel.angleDelta.x) >= Math.abs(wheel.angleDelta.y)
                                  ? wheel.angleDelta.x : wheel.angleDelta.y;
                        appsFlickable.contentX = Math.max(0, Math.min(maxX, appsFlickable.contentX - delta));
                    }
                }
            }

            // Left App Strip Scroll Arrow
            Rectangle {
                visible: appsFlickable.contentX > 4
                anchors.right: appsStripHost.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 34
                height: 34
                radius: 17
                color: stripPrevMouse.pressed
                       ? root.pal.pressedFill
                       : (stripPrevMouse.containsMouse ? root.pal.hoverFill : (root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)))
                border.color: stripPrevMouse.containsMouse ? root.acc.primary : root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "‹"
                    color: root.pal.textPrimary
                    font.pixelSize: 20
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: stripPrevMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepStripHorizontal(-4)
                }
            }

            // Right App Strip Scroll Arrow
            Rectangle {
                visible: appsFlickable.contentWidth > appsFlickable.width + 4 &&
                         appsFlickable.contentX < (appsFlickable.contentWidth - appsFlickable.width - 4)
                anchors.left: appsStripHost.right
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 34
                height: 34
                radius: 17
                color: stripNextMouse.pressed
                       ? root.pal.pressedFill
                       : (stripNextMouse.containsMouse ? root.pal.hoverFill : (root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)))
                border.color: stripNextMouse.containsMouse ? root.acc.primary : root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: root.pal.textPrimary
                    font.pixelSize: 20
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: stripNextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepStripHorizontal(4)
                }
            }
        }

        // ── 4. Horizontal Scroll Page Dots Indicator ─────────────
        Row {
            id: stripPaginationBar
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            height: contentArea.stripCollapsed ? 0 : 14
            spacing: 7
            opacity: root.dockSlideProgress
            transform: Translate {
                y: Math.round((1.0 - root.dockSlideProgress) * 104)
            }
            readonly property int scrollPages: appsFlickable.width > 0
                                               ? Math.max(1, Math.ceil(appsFlickable.contentWidth / appsFlickable.width))
                                               : 1
            readonly property int activeScrollPage: {
                var maxX = Math.max(1, appsFlickable.contentWidth - appsFlickable.width);
                if (scrollPages <= 1) return 0;
                return Math.min(scrollPages - 1, Math.round((appsFlickable.contentX / maxX) * (scrollPages - 1)));
            }
            visible: !contentArea.stripCollapsed && scrollPages > 1

            Repeater {
                model: stripPaginationBar.scrollPages

                delegate: Rectangle {
                    required property int index
                    readonly property bool activeDot: index === stripPaginationBar.activeScrollPage
                    width: activeDot ? 18 : 7
                    height: 7
                    radius: 3.5
                    anchors.verticalCenter: parent.verticalCenter
                    color: activeDot
                           ? root.acc.primary
                           : (dotMouse.containsMouse ? root.pal.glassTextSecondary : root.pal.borderSubtle)
                    Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    MouseArea {
                        id: dotMouse
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var maxX = Math.max(0, appsFlickable.contentWidth - appsFlickable.width);
                            var target = stripPaginationBar.scrollPages > 1
                                       ? Math.round((index / (stripPaginationBar.scrollPages - 1)) * maxX) : 0;
                            stripScrollAnim.to = target;
                            stripScrollAnim.restart();
                        }
                    }
                }
            }
        }
    }

    // ── Centered JellyFluid App Folder Popover ───────────────────
    Item {
        id: folderOverlay
        anchors.fill: parent
        visible: root.folderOpen
        z: 10

        Rectangle {
            anchors.fill: parent
            color: root.isDark ? Qt.rgba(0, 0, 0, 0.42) : Qt.rgba(0, 0, 0, 0.22)

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    root.activeFolder = null;
                    searchInput.forceActiveFocus();
                }
            }
        }

        Item {
            id: folderCard
            readonly property var folderApps: (root.activeFolder && root.activeFolder.apps) ? root.activeFolder.apps : []
            readonly property int fCols: Math.max(2, Math.min(4, folderApps.length))
            readonly property int fRows: Math.max(1, Math.ceil(folderApps.length / fCols))
            width: Math.min(root.width - 64, Math.max(320, fCols * 124 + 56))
            height: Math.min(root.height - 120, fRows * 116 + 86)
            anchors.centerIn: parent
            opacity: root.folderOpen ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            JellyFluid {
                anchors.fill: parent
                materialType: "popover"
                jellyStyleV1: true
                jellyEnabled: true
                jellyOpen: root.folderOpen
                openEdge: "center"
                elevation: 3
                darkMode: root.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: Theme.jelly.radiusPopup
                shadowEnabled: true
                traceLabel: "AppGridFolderPopover"
            }

            Column {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 14

                // Folder Header (click name to rename)
                Item {
                    width: parent.width
                    height: 28

                    Rectangle {
                        id: folderTitlePill
                        visible: !root.folderRenameMode
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        height: 28
                        width: Math.min(parent.width - 36, folderTitleRow.implicitWidth + 16)
                        radius: 8
                        color: folderTitleMouse.containsMouse ? root.pal.hoverFill : "transparent"

                        Row {
                            id: folderTitleRow
                            anchors.left: parent.left
                            anchors.leftMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Text {
                                id: folderTitleLbl
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, Math.max(40, folderTitlePill.parent.width - 78))
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: (root.activeFolder && root.activeFolder.name) ? root.activeFolder.name : "Folder"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "✎"
                                color: folderTitleMouse.containsMouse ? root.acc.primary : root.pal.glassTextSecondary
                                opacity: folderTitleMouse.containsMouse ? 1.0 : 0.6
                                font.pixelSize: 13
                            }
                        }

                        MouseArea {
                            id: folderTitleMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Rename folder")
                            onClicked: {
                                folderRenameInput.text = folderTitleLbl.text;
                                root.folderRenameMode = true;
                                folderRenameInput.forceActiveFocus();
                                folderRenameInput.selectAll();
                            }
                        }
                    }

                    TextInput {
                        id: folderRenameInput
                        visible: root.folderRenameMode
                        anchors.left: parent.left
                        anchors.right: fCloseBtn.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.pal.textPrimary
                        selectionColor: root.acc.primary
                        selectedTextColor: root.acc.btn_text
                        font.family: "Inter"
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        maximumLength: 40
                        clip: true
                        onAccepted: {
                            var oldName = (root.activeFolder && root.activeFolder.name) ? root.activeFolder.name : "";
                            var nextName = text.trim();
                            root.folderRenameMode = false;
                            if (oldName.length > 0 && nextName.length > 0 && nextName !== oldName &&
                                typeof bridge !== "undefined" && typeof bridge.renameAppGridFolder === "function") {
                                if (bridge.renameAppGridFolder(oldName, nextName)) {
                                    root.activeFolder = Object.assign({}, root.activeFolder, { name: nextName });
                                    root.syncActiveFolderFromModel();
                                }
                            }
                            searchInput.forceActiveFocus();
                        }
                        Keys.onEscapePressed: {
                            root.folderRenameMode = false;
                            searchInput.forceActiveFocus();
                        }
                    }

                    Rectangle {
                        id: fCloseBtn
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        radius: 13
                        color: fCloseMouse.containsMouse ? root.pal.hoverFill : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            color: root.pal.glassTextSecondary
                            font.pixelSize: 12
                            font.weight: Font.Bold
                        }

                        MouseArea {
                            id: fCloseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.folderRenameMode = false;
                                root.activeFolder = null;
                                searchInput.forceActiveFocus();
                            }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: root.pal.borderSubtle
                }

                Flickable {
                    width: parent.width
                    height: Math.max(0, parent.height - 57)
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    contentWidth: width
                    contentHeight: folderGrid.implicitHeight
                    interactive: contentHeight > height

                    Grid {
                        id: folderGrid
                        anchors.horizontalCenter: parent.horizontalCenter
                        columns: folderCard.fCols
                        columnSpacing: 14
                        rowSpacing: 14

                        Repeater {
                        id: folderRepeater
                        model: folderCard.folderApps

                        delegate: Item {
                            id: fAppTile
                            required property var modelData
                            width: 108
                            height: 98

                            Rectangle {
                                readonly property bool showHere: root.dragKind === "app" &&
                                    root.hoveredReorderInFolder &&
                                    root.hoveredReorderKey.length > 0 &&
                                    root.hoveredReorderKey === (fAppTile.modelData.desktopId || "")
                                visible: showHere
                                x: root.hoveredReorderAfter ? (parent.width + 5) : -8
                                y: 8
                                width: 3
                                height: 58
                                radius: 1.5
                                color: root.acc.primary
                                z: 12
                            }

                            MouseArea {
                                id: fAppMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                property real pressRootX: 0
                                property real pressRootY: 0
                                property bool draggingApp: false

                                onPressed: (mouse) => {
                                    var pt = fAppMouse.mapToItem(root, mouse.x, mouse.y);
                                    if (mouse.button === Qt.RightButton) {
                                        draggingApp = false;
                                        if (typeof bridge !== "undefined" && bridge) {
                                            var did = fAppTile.modelData.desktopId || "";
                                            if (did.length > 0 && bridge.hasNewWindowAction(did)) {
                                                root.appTileMenuDesktopId = did;
                                                root.appTileMenuX = pt.x;
                                                root.appTileMenuY = pt.y;
                                                root.appTileMenuOpen = true;
                                            }
                                        }
                                        return;
                                    }
                                    root.appTileMenuOpen = false;
                                    pressRootX = pt.x;
                                    pressRootY = pt.y;
                                    draggingApp = false;
                                }
                                onPositionChanged: (mouse) => {
                                    if (!(mouse.buttons & Qt.LeftButton)) return;
                                    var pt = fAppMouse.mapToItem(root, mouse.x, mouse.y);
                                    if (!draggingApp && (Math.abs(pt.x - pressRootX) > 8 || Math.abs(pt.y - pressRootY) > 8)) {
                                        draggingApp = true;
                                        root.startAppDrag(fAppTile.modelData.name,
                                                          fAppTile.modelData.icon,
                                                          fAppTile.modelData.exec,
                                                          pt.x, pt.y,
                                                          fAppTile.modelData.desktopId || "",
                                                          (root.activeFolder && root.activeFolder.name) ? root.activeFolder.name : "");
                                    } else if (draggingApp) {
                                        root.updateDragPosition(pt.x, pt.y);
                                    }
                                }
                                onReleased: (mouse) => {
                                    if (mouse.button !== Qt.LeftButton) return;
                                    if (draggingApp) {
                                        draggingApp = false;
                                        root.finishDrag();
                                    } else if (typeof bridge !== "undefined" && bridge) {
                                        bridge.launchAppWithId(fAppTile.modelData.exec, fAppTile.modelData.desktopId || "");
                                        bridge.closeAllFlyouts();
                                    }
                                }
                                onCanceled: {
                                    draggingApp = false;
                                    root.cancelDrag();
                                }
                            }

                            // Vertical insertion line for edge reorder
                            Rectangle {
                                readonly property bool showHere: (root.dragKind === "app" || root.dragKind === "folder") &&
                                    !root.hoveredReorderInFolder &&
                                    root.hoveredReorderKey.length > 0 &&
                                    root.hoveredReorderKey === tileRoot.tileDropKey
                                visible: showHere
                                x: root.hoveredReorderAfter ? (parent.width - 2) : -1
                                y: 8
                                width: 3
                                height: Math.max(24, contentArea.squircleSize + 4)
                                radius: 1.5
                                color: root.acc.primary
                                z: 12
                            }

                            Column {
                                anchors.centerIn: parent
                                width: parent.width
                                spacing: 6

                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 58
                                    height: 58
                                    radius: 16
                                    scale: fAppMouse.pressed ? 0.94 : (fAppMouse.containsMouse ? 1.07 : 1.0)
                                    color: fAppMouse.containsMouse
                                           ? (root.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(255, 255, 255, 0.85))
                                           : (root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(255, 255, 255, 0.48))
                                    border.color: fAppMouse.containsMouse ? root.acc.primary : root.pal.borderHairline
                                    border.width: fAppMouse.containsMouse ? 1.5 : 1
                                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                    Image {
                                        anchors.centerIn: parent
                                        width: 38
                                        height: 38
                                        sourceSize.width: 76
                                        sourceSize.height: 76
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://icon/" + ((fAppTile.modelData.icon && fAppTile.modelData.icon.length > 0)
                                                                   ? fAppTile.modelData.icon
                                                                   : "application-x-executable")
                                    }
                                }

                                Text {
                                    width: parent.width - 4
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    horizontalAlignment: Text.AlignHCenter
                                    text: fAppTile.modelData.name || ""
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: contentArea.tileLabelPx
                                    font.weight: fAppMouse.containsMouse ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideRight
                                    maximumLineCount: 2
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                    }
                }
            }
        }
    }

    // ── Bottom-Right Animated Dustbin Drop Zone (Close Dragged Window) ────
    Item {
        id: trashDropZone
        readonly property bool isWindowDrag: root.dragKind === "window"
        readonly property bool isActiveHot: root.hoveredDropTrash || root.trashDropping
        readonly property color dangerRed: "#EF4444"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: contentArea.stripCompact ? 18 : 26
        anchors.bottomMargin: contentArea.stripCompact ? 14 : 22
        width: contentArea.stripCompact ? 56 : 72
        height: contentArea.stripCompact ? 56 : 72
        z: 190
        visible: !contentArea.stripCollapsed || isWindowDrag || root.trashDropping
        opacity: root.dockSlideProgress * (root.dragKind === "app" ? 0.35 : 1.0)
        scale: (isActiveHot ? 1.14 : (isWindowDrag ? 1.04 : 1.0)) * root.trashPulseScale
        transform: Translate {
            y: Math.round((1.0 - root.dockSlideProgress) * 96)
        }
        Behavior on scale { enabled: !trashPulseAnim.running; NumberAnimation { duration: 155; easing.type: Easing.OutBack; easing.overshoot: 1.35 } }
        Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

        // Flat translucent trash drop zone (no JellyFluid)
        Rectangle {
            anchors.fill: parent
            radius: 22
            color: trashDropZone.isActiveHot
                   ? Qt.rgba(239/255, 68/255, 68/255, root.isDark ? 0.34 : 0.24)
                   : (trashDropZone.isWindowDrag ? Qt.rgba(239/255, 68/255, 68/255, 0.12) : root.pal.glassRowBg)
            border.color: trashDropZone.isActiveHot
                          ? trashDropZone.dangerRed
                          : (trashDropZone.isWindowDrag ? Qt.rgba(239/255, 68/255, 68/255, 0.56) : root.pal.glassRowBorder)
            border.width: trashDropZone.isActiveHot ? 2 : 1
            Behavior on color { ColorAnimation { duration: 140 } }
            Behavior on border.color { ColorAnimation { duration: 140 } }
        }

        // Vector 2-Part Dustbin with Animated Hinged Lid
        Item {
            id: trashIconBox
            anchors.centerIn: parent
            width: 34
            height: 36

            readonly property color inkColor: trashDropZone.isActiveHot
                                            ? (root.isDark ? "#FCA5A5" : "#DC2626")
                                            : (trashDropZone.isWindowDrag
                                               ? root.pal.textPrimary
                                               : root.pal.glassTextSecondary)

            // Hinged Lid Assembly
            Item {
                id: trashLid
                width: 30
                height: 9
                anchors.horizontalCenter: parent.horizontalCenter
                y: trashDropZone.isActiveHot ? 0 : 4
                Behavior on y { NumberAnimation { duration: 165; easing.type: Easing.OutCubic } }

                transform: Rotation {
                    origin.x: 2
                    origin.y: 8
                    angle: trashDropZone.isActiveHot ? -38 : 0
                    Behavior on angle { NumberAnimation { duration: 195; easing.type: Easing.OutBack; easing.overshoot: 1.5 } }
                }

                // Lid Top Handle
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 0
                    width: 10
                    height: 3.5
                    radius: 1.75
                    color: trashIconBox.inkColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                }

                // Lid Rim Bar
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 4
                    width: 28
                    height: 3.5
                    radius: 1.75
                    color: trashIconBox.inkColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                }
            }

            // Bin Body
            Rectangle {
                id: trashBody
                anchors.horizontalCenter: parent.horizontalCenter
                y: 12
                width: 22
                height: 22
                radius: 5
                color: trashDropZone.isActiveHot
                       ? Qt.rgba(239/255, 68/255, 68/255, 0.16)
                       : "transparent"
                border.color: trashIconBox.inkColor
                border.width: 2.2
                Behavior on border.color { ColorAnimation { duration: 140 } }
                Behavior on color { ColorAnimation { duration: 140 } }

                Row {
                    anchors.centerIn: parent
                    spacing: 3.5

                    Repeater {
                        model: 3
                        Rectangle {
                            width: 2
                            height: 11
                            radius: 1
                            color: trashIconBox.inkColor
                            Behavior on color { ColorAnimation { duration: 140 } }
                        }
                    }
                }
            }
        }

        // Hover Tooltip Badge ("Drop to Close")
        Rectangle {
            visible: trashDropZone.isActiveHot
            anchors.bottom: parent.top
            anchors.bottomMargin: 8
            anchors.horizontalCenter: parent.horizontalCenter
            height: 24
            width: trashHintTxt.implicitWidth + 16
            radius: 12
            color: trashDropZone.dangerRed

            Text {
                id: trashHintTxt
                anchors.centerIn: parent
                text: "Close Window"
                color: "#FFFFFF"
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }
    }

    // ── Floating Drag-and-Drop Ghost Overlay (Apps & Morphing Mini-Windows) ──
    Item {
        id: dragGhostOverlay
        readonly property bool isWindowDrag: root.dragKind === "window"
        readonly property bool showAsSquircle: root.dragKind === "app" || root.dragKind === "folder" || (isWindowDrag && root.dragMorphActive)
        visible: root.dragKind.length > 0
        x: Math.round(root.dragGhostX - width / 2)
        y: Math.round(root.dragGhostY - height / 2)
        width: showAsSquircle ? 72 : 138
        height: showAsSquircle ? 72 : 66
        z: 200
        scale: (showAsSquircle ? 1.0 : 0.98) * root.trashSwallowScale
        opacity: root.trashSwallowOpacity
        rotation: root.trashSwallowRotation

        Behavior on width { enabled: !root.trashDropping; NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on height { enabled: !root.trashDropping; NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on scale { enabled: !root.trashDropping; NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

        Rectangle {
            id: dragGhostSurface
            anchors.fill: parent
            radius: dragGhostOverlay.showAsSquircle ? 18 : 12
            color: root.isDark ? Qt.rgba(28/255, 27/255, 24/255, 0.92) : Qt.rgba(255/255, 255/255, 255/255, 0.94)
            border.color: root.acc.primary
            border.width: 1.5
            Behavior on radius { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

            Row {
                anchors.centerIn: parent
                spacing: 6
                opacity: dragGhostOverlay.isWindowDrag && !dragGhostOverlay.showAsSquircle ? 1.0 : 0.0
                visible: opacity > 0.01
                Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

                Image {
                    width: 24
                    height: 24
                    sourceSize.width: 48
                    sourceSize.height: 48
                    anchors.verticalCenter: parent.verticalCenter
                    fillMode: Image.PreserveAspectFit
                    source: "image://icon/" + (root.dragIcon.length > 0 ? root.dragIcon : "application-x-executable")
                }

                Text {
                    width: 86
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.dragLabel
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
            }

            Image {
                anchors.centerIn: parent
                width: 44
                height: 44
                sourceSize.width: 88
                sourceSize.height: 88
                fillMode: Image.PreserveAspectFit
                opacity: dragGhostOverlay.showAsSquircle ? 1.0 : 0.0
                visible: opacity > 0.01
                Behavior on opacity { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
                source: "image://icon/" + (root.dragIcon.length > 0 ? root.dragIcon : "application-x-executable")
            }
        }

        // Action hint pill under drag ghost (New folder / Add to folder / Move out)
        Rectangle {
            readonly property string hintText: root.hoveredDropAppType === "folder"
                ? qsTr("Add to %1").arg(root.hoveredDropFolderName)
                : (root.hoveredDropAppType === "app"
                   ? qsTr("New folder")
                   : (root.hoveredDropOutOfFolder ? qsTr("Move out") : ""))
            visible: root.dragKind === "app" && hintText.length > 0
            anchors.top: parent.bottom
            anchors.topMargin: 6
            anchors.horizontalCenter: parent.horizontalCenter
            height: 22
            width: dragHintTxt.implicitWidth + 16
            radius: 11
            color: root.acc.primary

            Text {
                id: dragHintTxt
                anchors.centerIn: parent
                text: parent.hintText
                textFormat: Text.PlainText
                color: root.acc.btn_text
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }
    }

    // App Tile Right-Click Context Menu (New Window only when declared in .desktop)
    TinexusContextMenu {
        id: appTileMenu
        z: 100
        menuOpen: root.appTileMenuOpen
        anchorX: root.appTileMenuX
        anchorY: root.appTileMenuY
        darkMode: root.isDark
        accentColor: root.acc.primary
        accentBtnText: root.acc.btn_text
        compositorBlurActive: false
        onCloseRequested: root.appTileMenuOpen = false
        items: (root.appTileMenuOpen && root.appTileMenuDesktopId.length > 0)
            ? [{ id: "new_window", label: qsTr("New Window") }]
            : []
        onItemTriggered: function(itemId) {
            if (itemId === "new_window" && typeof bridge !== "undefined" && bridge) {
                bridge.launchNewWindow(root.appTileMenuDesktopId);
                bridge.closeAllFlyouts();
            }
        }
    }
}
