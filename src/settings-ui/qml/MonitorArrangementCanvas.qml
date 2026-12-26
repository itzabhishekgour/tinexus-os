// SPDX-License-Identifier: GPL-2.0-or-later
// Interactive drag-to-arrange multi-monitor canvas (1 to N displays, edge snapping)
import QtQuick
import "../../common/qml"

Item {
    id: root
    property var displays: []
    property int selectedIndex: 0
    property bool isDark: true
    property var pal: Theme.palette(isDark)
    property var acc: Theme.accent(isDark, 0)
    property int projectionMode: 0 // 0=Extend, 1=Mirror

    signal displaySelected(int index)
    signal displayMoved(int index, int x, int y)

    implicitHeight: 168

    function logicalSize(d) {
        const parts = (d.resolution || "1920 × 1080").replace("×", "x").split("x");
        let w = parseInt(parts[0]) || 1920;
        let h = parseInt(parts[1]) || 1080;
        const sc = Math.max(0.5, (d.scalePercent || 100) / 100.0);
        w = Math.round(w / sc);
        h = Math.round(h / sc);
        const tr = (d.transform || 0) % 4;
        if (tr === 1 || tr === 3) {
            const tmp = w; w = h; h = tmp;
        }
        return { w: w, h: h };
    }

    function computeBounds() {
        if (!displays || displays.length === 0) {
            return { minX: 0, minY: 0, maxX: 1920, maxY: 1080, scale: 0.1 };
        }
        let minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        for (let i = 0; i < displays.length; ++i) {
            const d = displays[i];
            const sz = logicalSize(d);
            const x = d.x || 0;
            const y = d.y || 0;
            minX = Math.min(minX, x);
            minY = Math.min(minY, y);
            maxX = Math.max(maxX, x + sz.w);
            maxY = Math.max(maxY, y + sz.h);
        }
        const spanW = Math.max(640, maxX - minX);
        const spanH = Math.max(480, maxY - minY);
        const availW = Math.max(120, width - 48);
        const availH = Math.max(90, height - 36);
        const sc = Math.min(availW / spanW, availH / spanH, 0.11);
        return { minX: minX, minY: minY, maxX: maxX, maxY: maxY, spanW: spanW, spanH: spanH, scale: sc };
    }

    readonly property var bounds: computeBounds()
    readonly property real originX: (width - (bounds.spanW || 1920) * bounds.scale) * 0.5 - bounds.minX * bounds.scale
    readonly property real originY: (height - (bounds.spanH || 1080) * bounds.scale) * 0.5 - bounds.minY * bounds.scale

    Rectangle {
        anchors.fill: parent
        radius: 10
        color: root.isDark ? Qt.rgba(10/255, 13/255, 20/255, 0.58) : Qt.rgba(232/255, 236/255, 242/255, 0.72)
        border.color: root.pal.borderHairline
        border.width: 1
        clip: true

        // Subtle alignment grid dots
        Repeater {
            model: root.displays.length > 0 ? root.displays : []

            delegate: Rectangle {
                id: monRect
                readonly property var sz: root.logicalSize(modelData)
                readonly property bool isSel: index === root.selectedIndex
                readonly property bool isOn: modelData.enabled !== false
                property bool dragging: false
                property real dragStartX: 0
                property real dragStartY: 0

                x: dragging ? x : (root.originX + (modelData.x || 0) * root.bounds.scale)
                y: dragging ? y : (root.originY + (modelData.y || 0) * root.bounds.scale)
                width: Math.max(54, Math.round(sz.w * root.bounds.scale))
                height: Math.max(38, Math.round(sz.h * root.bounds.scale))
                radius: 7
                opacity: isOn ? 1.0 : 0.45
                z: dragging ? 20 : (isSel ? 10 : 1)

                color: isSel
                       ? (root.isDark ? Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.28)
                                      : Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.18))
                       : (root.isDark ? Qt.rgba(34/255, 40/255, 52/255, 0.92) : Qt.rgba(1, 1, 1, 0.94))
                border.color: isSel ? root.acc.primary : root.pal.borderHairline
                border.width: isSel ? 2 : 1

                Behavior on x { enabled: !monRect.dragging; NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                Behavior on y { enabled: !monRect.dragging; NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                Column {
                    anchors.centerIn: parent
                    spacing: 2
                    width: parent.width - 8

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: String(index + 1)
                        color: monRect.isSel ? root.acc.primary : root.pal.textPrimary
                        font.pixelSize: Math.max(15, Math.min(24, Math.round(monRect.height * 0.34)))
                        font.weight: Font.Bold
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.connector || ""
                        color: root.pal.textSecondary
                        font.pixelSize: 10
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        visible: !!modelData.isPrimary && monRect.width >= 66
                        anchors.horizontalCenter: parent.horizontalCenter
                        radius: 3
                        color: root.acc.primary
                        implicitWidth: pTag.implicitWidth + 6
                        implicitHeight: 13

                        Text {
                            id: pTag
                            anchors.centerIn: parent
                            text: "Primary"
                            color: root.acc.btn_text
                            font.pixelSize: 8
                            font.weight: Font.DemiBold
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: root.projectionMode === 1 || root.displays.length < 2
                                 ? Qt.PointingHandCursor
                                 : (monRect.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                    drag.target: (root.projectionMode !== 1 && root.displays.length >= 2) ? monRect : undefined
                    drag.axis: Drag.XAndYAxis

                    onPressed: {
                        root.displaySelected(index);
                        monRect.dragStartX = monRect.x;
                        monRect.dragStartY = monRect.y;
                        monRect.dragging = (root.projectionMode !== 1 && root.displays.length >= 2);
                    }
                    onReleased: {
                        if (!monRect.dragging) return;
                        monRect.dragging = false;
                        // Convert visual position back to logical layout coordinates and snap to nearest sibling edge.
                        const sc = root.bounds.scale;
                        let lx = Math.round((monRect.x - root.originX) / sc);
                        let ly = Math.round((monRect.y - root.originY) / sc);
                        const mySz = root.logicalSize(modelData);
                        const snapPx = Math.round(18 / sc);
                        for (let j = 0; j < root.displays.length; ++j) {
                            if (j === index) continue;
                            const o = root.displays[j];
                            if (o.enabled === false) continue;
                            const osz = root.logicalSize(o);
                            const ox = o.x || 0;
                            const oy = o.y || 0;
                            // Horizontal edge snaps
                            if (Math.abs(lx - (ox + osz.w)) <= snapPx) lx = ox + osz.w;
                            else if (Math.abs((lx + mySz.w) - ox) <= snapPx) lx = ox - mySz.w;
                            else if (Math.abs(lx - ox) <= snapPx) lx = ox;
                            // Vertical edge snaps
                            if (Math.abs(ly - (oy + osz.h)) <= snapPx) ly = oy + osz.h;
                            else if (Math.abs((ly + mySz.h) - oy) <= snapPx) ly = oy - mySz.h;
                            else if (Math.abs(ly - oy) <= snapPx) ly = oy;
                        }
                        if (Math.abs(monRect.x - monRect.dragStartX) > 2 || Math.abs(monRect.y - monRect.dragStartY) > 2) {
                            root.displayMoved(index, lx, ly);
                        }
                    }
                }
            }
        }
    }
}
