// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FolderDropTarget.qml — Unified DropArea, Spring-Loaded Folder Timer & Edge Scroll
// ============================================================================
import QtQuick

DropArea {
    id: dropRoot
    required property var appWin
    property var viewportArea: null
    property string targetPath: ""
    property bool enableSpringLoad: true
    property bool useSpringOpenItem: false
    property int springDelayMs: 750
    property bool activeDragHover: false
    property bool dropAllowed: false
    property bool springArmed: false
    property bool openTargetOnSpring: true

    signal springTriggered(string path)

    function resetForPool() {
        springTimer.stop();
        activeDragHover = false;
        dropAllowed = false;
        springArmed = false;
        if (appWin && targetPath && appWin.dndHoverTarget === targetPath) {
            appWin.clearDndHover();
        }
    }

    Timer {
        id: springTimer
        objectName: "springTimer"
        interval: dropRoot.springDelayMs
        repeat: false
        onTriggered: {
            dropRoot.springArmed = false;
            if (!dropRoot.enableSpringLoad || !dropRoot.targetPath || typeof bridge === "undefined") return;
            if (bridge.currentPath === dropRoot.targetPath) return;
            if (dropRoot.openTargetOnSpring) {
                if (dropRoot.useSpringOpenItem) {
                    bridge.openItem(dropRoot.targetPath, true);
                } else {
                    bridge.cd(dropRoot.targetPath);
                }
            }
            dropRoot.springTriggered(dropRoot.targetPath);
        }
    }

    function evaluateDrag(dragObj) {
        if (typeof bridge === "undefined" || !targetPath) {
            dragObj.accepted = false;
            activeDragHover = false;
            dropAllowed = false;
            springArmed = false;
            springTimer.stop();
            if (appWin && appWin.dndHoverTarget === targetPath) appWin.clearDndHover();
            return false;
        }
        if (viewportArea && appWin && typeof appWin.updateDragAutoScroll === "function") {
            var pt = dropRoot.mapToItem(viewportArea, dragObj.x, dragObj.y);
            appWin.updateDragAutoScroll(pt.y);
        }
        var paths = appWin ? appWin.extractDropPaths(dragObj) : [];
        if (!paths || paths.length === 0) {
            dragObj.accepted = false;
            activeDragHover = false;
            dropAllowed = false;
            springArmed = false;
            springTimer.stop();
            if (appWin && appWin.dndHoverTarget === targetPath) appWin.clearDndHover();
            return false;
        }
        // Dragging a desktop folder around the desktop passes over its own tile first;
        // ignore self-hover silently so it never flashes red or blocks repositioning.
        if (appWin && typeof appWin.isDesktopOriginDrag === "function" &&
            appWin.isDesktopOriginDrag(dragObj) && paths.indexOf(targetPath) >= 0) {
            dragObj.accepted = false;
            activeDragHover = false;
            dropAllowed = false;
            springArmed = false;
            springTimer.stop();
            if (appWin.dndHoverTarget === targetPath) {
                appWin.clearDndHover();
            }
            return false;
        }
        var allowed = bridge.canDropPaths(paths, targetPath, -1);
        activeDragHover = true;
        dropAllowed = allowed;
        if (appWin) {
            appWin.dndHoverTarget = targetPath;
            appWin.dndDropAllowed = allowed;
            appWin.dndActionHint = allowed
                ? bridge.dropActionLabel(paths, targetPath, -1)
                : "Cannot drop here";
        }
        dragObj.accepted = allowed;
        if (allowed && enableSpringLoad && !springTimer.running && bridge.currentPath !== targetPath) {
            springArmed = true;
            springTimer.start();
        } else if (!allowed) {
            springTimer.stop();
            springArmed = false;
        }
        return allowed;
    }

    onEntered: function(drag) {
        evaluateDrag(drag);
    }

    onPositionChanged: function(drag) {
        evaluateDrag(drag);
    }

    onExited: {
        activeDragHover = false;
        dropAllowed = false;
        springArmed = false;
        springTimer.stop();
        if (appWin && appWin.dndHoverTarget === targetPath) {
            appWin.clearDndHover();
        }
    }

    onDropped: function(drop) {
        activeDragHover = false;
        dropAllowed = false;
        springArmed = false;
        springTimer.stop();
        var paths = appWin ? appWin.extractDropPaths(drop) : [];
        if (appWin) appWin.clearDndHover();
        if (typeof bridge !== "undefined" && targetPath && paths && paths.length > 0 &&
            bridge.performDropPaths(paths, targetPath, -1)) {
            drop.acceptProposedAction();
        } else {
            drop.accepted = false;
        }
    }
}
