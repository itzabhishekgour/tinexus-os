// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

DragHandler {
    id: touchDrag
    property Item flickable: null
    property Item viewportArea: null
    property string orientation: "vertical" // "vertical" | "horizontal"
    property real startContentX: 0
    property real startContentY: 0

    target: null
    acceptedDevices: PointerDevice.TouchScreen
    grabPermissions: PointerHandler.CanTakeOverFromAnything
    dragThreshold: 8
    xAxis.enabled: orientation === "horizontal"
    yAxis.enabled: orientation === "vertical"

    function clampContentX(value) {
        if (!flickable) return 0;
        const originX = (flickable.originX !== undefined) ? flickable.originX : 0;
        const maxX = originX + Math.max(0, flickable.contentWidth - flickable.width);
        return Math.max(originX, Math.min(maxX, value));
    }

    function clampContentY(value) {
        if (!flickable) return 0;
        const originY = (flickable.originY !== undefined) ? flickable.originY : 0;
        const maxY = originY + Math.max(0, flickable.contentHeight - flickable.height);
        return Math.max(originY, Math.min(maxY, value));
    }

    property NumberAnimation momentumAnimX: NumberAnimation {
        target: touchDrag.flickable
        property: "contentX"
        easing.type: Easing.OutCubic
    }

    property NumberAnimation momentumAnimY: NumberAnimation {
        target: touchDrag.flickable
        property: "contentY"
        easing.type: Easing.OutCubic
    }

    onActiveChanged: {
        if (!flickable) return;
        if (active) {
            momentumAnimX.stop();
            momentumAnimY.stop();
            if (viewportArea && typeof viewportArea.cancelRubberBand === "function") {
                viewportArea.cancelRubberBand();
            }
            startContentX = flickable.contentX;
            startContentY = flickable.contentY;
        } else if (orientation === "horizontal") {
            const vx = centroid.velocity.x;
            if (Math.abs(vx) > 80) {
                const durX = Math.max(180, Math.min(700, Math.abs(vx) * 0.25));
                momentumAnimX.duration = durX;
                momentumAnimX.from = flickable.contentX;
                momentumAnimX.to = clampContentX(flickable.contentX - vx * (durX / 2000.0));
                momentumAnimX.start();
            }
        } else {
            const vy = centroid.velocity.y;
            if (Math.abs(vy) > 80) {
                const durY = Math.max(180, Math.min(700, Math.abs(vy) * 0.25));
                momentumAnimY.duration = durY;
                momentumAnimY.from = flickable.contentY;
                momentumAnimY.to = clampContentY(flickable.contentY - vy * (durY / 2000.0));
                momentumAnimY.start();
            }
        }
    }

    onTranslationChanged: {
        if (!active || !flickable) return;
        if (orientation === "horizontal") {
            flickable.contentX = clampContentX(startContentX - translation.x);
        } else {
            flickable.contentY = clampContentY(startContentY - translation.y);
        }
    }
}
