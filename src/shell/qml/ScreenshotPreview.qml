// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ScreenshotPreview.qml — Shutter Flash + Mini Fluid Diffusion Preview Card
// ============================================================================
import QtQuick
import QtQuick.Effects
import "../../common/qml"

Item {
    id: root
    anchors.fill: parent

    property bool wantVisible: typeof bridge !== "undefined" && bridge.screenshotPreviewVisible
    property string previewUrl: typeof bridge !== "undefined" ? bridge.screenshotPreviewUrl : ""
    property int captureX: typeof bridge !== "undefined" ? bridge.screenshotCaptureX : 0
    property int captureY: typeof bridge !== "undefined" ? bridge.screenshotCaptureY : 0
    property int captureW: typeof bridge !== "undefined" ? bridge.screenshotCaptureW : width
    property int captureH: typeof bridge !== "undefined" ? bridge.screenshotCaptureH : height
    property bool isArea: typeof bridge !== "undefined" && bridge.screenshotIsArea
    property bool copied: typeof bridge !== "undefined" && bridge.screenshotCopied
    property int previewSeq: typeof bridge !== "undefined" ? bridge.screenshotPreviewSeq : 0

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property int cardWidth: 300
    readonly property int cardHeight: 204
    readonly property int cardMarginRight: 18
    readonly property int cardMarginBottom: 28
    readonly property int cardRadius: Theme.jelly.radiusPopup
    readonly property int cardX: Math.max(12, width - cardWidth - cardMarginRight)
    readonly property int cardY: Math.max(40, height - cardHeight - cardMarginBottom)
    readonly property int thumbPad: 10
    readonly property int thumbW: cardWidth - thumbPad * 2
    readonly property int thumbH: 142
    readonly property int thumbX: cardX + thumbPad
    readonly property int thumbY: cardY + thumbPad
    readonly property int thumbRadius: Math.max(12, cardRadius - thumbPad)

    readonly property int stripCount: 72
    readonly property real resolvedCapX: isArea ? Math.max(0, captureX) : 0
    readonly property real resolvedCapY: isArea ? Math.max(0, captureY) : 0
    readonly property real resolvedCapW: (isArea && captureW > 0) ? Math.min(width - resolvedCapX, captureW) : Math.max(1, width)
    readonly property real resolvedCapH: (isArea && captureH > 0) ? Math.min(height - resolvedCapY, captureH) : Math.max(1, height)

    // Animation state (0..1)
    property real flashAlpha: 0.0
    property real flightProgress: 1.0
    property bool flightActive: false
    property real cardOpacity: 0.0
    property real cardScale: 0.96
    property real exitSlideX: 0.0
    property real swipeX: 0.0
    property bool _maskAboveThreshold: false

    signal dismissAnimationFinished()

    function smoothstep(v) {
        const c = Math.max(0.0, Math.min(1.0, v));
        return c * c * (3.0 - 2.0 * c);
    }

    function lerp(a, b, t) {
        return a + (b - a) * t;
    }

    function syncMaskIfNeeded() {
        const above = cardOpacity > 0.005 || wantVisible;
        if (above !== _maskAboveThreshold) {
            _maskAboveThreshold = above;
            if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                bridge.syncOverlayGeometry();
            }
        }
    }

    onCardOpacityChanged: syncMaskIfNeeded()

    function startCaptureSequence() {
        exitAnim.stop();
        swipeBackAnim.stop();
        swipeX = 0.0;
        exitSlideX = 0.0;
        flashAlpha = isArea ? 0.55 : 0.45;
        flightProgress = 0.0;
        flightActive = previewUrl.length > 0;
        cardOpacity = 0.0;
        cardScale = 0.92;
        enterSeqAnim.restart();
        syncMaskIfNeeded();
    }

    function startExitSequence() {
        enterSeqAnim.stop();
        flightActive = false;
        flightProgress = 1.0;
        if (cardOpacity > 0.01) {
            exitAnim.restart();
        } else {
            dismissAnimationFinished();
        }
    }

    function setTestFrame(flash, flightP, cardOp) {
        enterSeqAnim.stop();
        exitAnim.stop();
        flashAlpha = flash;
        flightProgress = flightP;
        flightActive = (flightP < 0.999);
        cardOpacity = cardOp;
        cardScale = (cardOp >= 0.99) ? 1.0 : 0.94;
    }

    ParallelAnimation {
        id: enterSeqAnim

        // Crisp shutter flash fading out quickly right after capture
        SequentialAnimation {
            NumberAnimation {
                target: root
                property: "flashAlpha"
                to: 0.0
                duration: 165
                easing.type: Easing.OutQuad
            }
        }

        // Mini Fluid Diffusion curved flight from captured rect into bottom-right card
        NumberAnimation {
            target: root
            property: "flightProgress"
            from: 0.0
            to: 1.0
            duration: 280
            easing.type: Easing.OutCubic
        }

        // Cross-fade into the settled JellyFluid card during the final 90 ms of flight
        SequentialAnimation {
            PauseAnimation { duration: 190 }
            ParallelAnimation {
                NumberAnimation {
                    target: root
                    property: "cardOpacity"
                    to: 1.0
                    duration: 110
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: root
                    property: "cardScale"
                    to: 1.0
                    duration: 120
                    easing.type: Easing.OutCubic
                }
            }
        }

        onFinished: {
            root.flightActive = false;
            root.flightProgress = 1.0;
            if (root.wantVisible) {
                root.cardOpacity = 1.0;
                root.cardScale = 1.0;
            }
        }
    }

    ParallelAnimation {
        id: exitAnim
        NumberAnimation {
            target: root
            property: "cardOpacity"
            to: 0.0
            duration: 185
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: root
            property: "exitSlideX"
            to: 36.0
            duration: 185
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: root
            property: "cardScale"
            to: 0.96
            duration: 185
            easing.type: Easing.InCubic
        }
        onFinished: {
            if (!root.wantVisible) {
                root.dismissAnimationFinished();
            }
        }
    }

    NumberAnimation {
        id: swipeBackAnim
        target: root
        property: "swipeX"
        to: 0.0
        duration: 160
        easing.type: Easing.OutCubic
    }

    onWantVisibleChanged: {
        if (wantVisible) {
            startCaptureSequence();
        } else {
            startExitSequence();
        }
    }

    onPreviewSeqChanged: {
        if (wantVisible && previewSeq > 0) {
            startCaptureSequence();
        }
    }

    Component.onCompleted: {
        if (wantVisible) {
            startCaptureSequence();
        } else {
            Qt.callLater(root.dismissAnimationFinished);
        }
    }

    // ── Shutter Flash Layer (strictly click-through) ────────────────────────
    Rectangle {
        id: fullFlash
        anchors.fill: parent
        visible: !root.isArea && root.flashAlpha > 0.005
        color: "#FFFFFF"
        opacity: root.flashAlpha
        Accessible.ignored: true
    }

    Rectangle {
        id: areaFlash
        visible: root.isArea && root.flashAlpha > 0.005
        x: root.resolvedCapX
        y: root.resolvedCapY
        width: root.resolvedCapW
        height: root.resolvedCapH
        radius: 6
        color: Qt.rgba(1, 1, 1, root.flashAlpha * 0.35)
        border.width: 2
        border.color: root.acc.primary
        opacity: Math.min(1.0, root.flashAlpha * 1.8)
        Accessible.ignored: true
    }

    // ── Mini Fluid Diffusion Flight Strips (strictly click-through) ─────────
    Item {
        id: flightLayer
        anchors.fill: parent
        visible: root.flightActive && root.flightProgress < 0.999 && root.previewUrl.length > 0
        Accessible.ignored: true

        readonly property real t: root.flightProgress
        readonly property real topLag: root.smoothstep((t - 0.16) / 0.84)
        readonly property real botLead: root.smoothstep(t / 0.80)
        readonly property real yTop: root.lerp(root.resolvedCapY, root.thumbY, topLag)
        readonly property real yBot: root.lerp(root.resolvedCapY + root.resolvedCapH, root.thumbY + root.thumbH, botLead)
        readonly property real totalH: Math.max(1.0, yBot - yTop)
        readonly property real pinchEnv: Math.sin(t * Math.PI)
        readonly property real fadeOut: t > 0.78 ? Math.max(0.0, 1.0 - (t - 0.78) / 0.22) : 1.0

        Repeater {
            model: root.stripCount

            Item {
                id: strip
                required property int index
                readonly property real u0: index / root.stripCount
                readonly property real u1: (index + 1) / root.stripCount
                readonly property real uMid: (u0 + u1) * 0.5
                readonly property real y0: flightLayer.yTop + u0 * flightLayer.totalH
                readonly property real y1: flightLayer.yTop + u1 * flightLayer.totalH

                // Funnel curve: top strips curve gently inward toward the target card arc as they pour down.
                readonly property real curveTop: root.smoothstep(1.0 - uMid) * flightLayer.pinchEnv
                readonly property real edgeT: Math.max(0.0, Math.min(1.0, flightLayer.t * (0.72 + 0.28 * uMid)))
                readonly property real baseLeft: root.lerp(root.resolvedCapX, root.thumbX, edgeT)
                readonly property real baseRight: root.lerp(root.resolvedCapX + root.resolvedCapW, root.thumbX + root.thumbW, edgeT)
                readonly property real targetMidX: root.thumbX + root.thumbW * 0.5
                readonly property real leftX: root.lerp(baseLeft, targetMidX - root.thumbW * 0.28, curveTop * 0.45)
                readonly property real rightX: root.lerp(baseRight, targetMidX + root.thumbW * 0.28, curveTop * 0.22)

                x: leftX
                y: y0
                width: Math.max(1.0, rightX - leftX)
                height: Math.max(1.0, (y1 - y0) + 0.75)
                clip: true
                opacity: flightLayer.fadeOut

                Image {
                    source: root.previewUrl
                    sourceSize: Qt.size(root.thumbW * 2, root.thumbH * 2)
                    x: 0
                    y: -(strip.y0 - flightLayer.yTop)
                    width: strip.width
                    height: flightLayer.totalH
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    smooth: true
                }
            }
        }
    }

    // ── Settled Floating JellyFluid Preview Card ────────────────────────────
    Item {
        id: cardItem
        objectName: "screenshotPreviewCard"
        x: root.cardX
        y: root.cardY
        width: root.cardWidth
        height: root.cardHeight
        visible: root.cardOpacity > 0.005 || root.wantVisible
        opacity: root.cardOpacity
        scale: root.cardScale
        transformOrigin: Item.BottomRight
        transform: Translate { x: root.exitSlideX + root.swipeX }

        HoverHandler {
            id: cardHover
            onHoveredChanged: {
                if (typeof bridge !== "undefined" && typeof bridge.setScreenshotPreviewHovered === "function") {
                    bridge.setScreenshotPreviewHovered(hovered);
                }
            }
        }

        // Press-and-drag anywhere on the card body starts a real Wayland image drag-and-drop.
        MouseArea {
            id: cardDragArea
            anchors.fill: parent
            z: -1
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            property real pressX: 0
            property real pressY: 0
            property bool dragLaunched: false
            onPressed: function(mouse) {
                pressX = mouse.x;
                pressY = mouse.y;
                dragLaunched = false;
            }
            onPositionChanged: function(mouse) {
                if (!pressed || dragLaunched || !root.wantVisible) return;
                const dx = mouse.x - pressX;
                const dy = mouse.y - pressY;
                if ((dx * dx + dy * dy) >= 64) { // 8 px drag threshold
                    dragLaunched = true;
                    // ShellBridge queues QDrag::exec() out of this signal handler.
                    if (typeof bridge !== "undefined" && typeof bridge.startScreenshotDrag === "function") {
                        bridge.startScreenshotDrag();
                    }
                }
            }
            onCanceled: {
                dragLaunched = false;
            }
        }

        JellyFluid {
            id: cardBg
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: root.wantVisible
            openEdge: "bottom"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: root.cardRadius
            traceLabel: "ScreenshotPreview"
        }

        // Rounded thumbnail frame (anti-aliased mask via MultiEffect)
        Item {
            id: thumbFrame
            x: root.thumbPad
            y: root.thumbPad
            width: root.thumbW
            height: root.thumbH

            Rectangle {
                id: thumbBg
                anchors.fill: parent
                radius: root.thumbRadius
                color: root.isDark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(0, 0, 0, 0.08)
            }

            readonly property bool useGpuMask: GraphicsInfo.api !== GraphicsInfo.Software
                                            && GraphicsInfo.api !== GraphicsInfo.Unknown

            Rectangle {
                id: thumbMask
                anchors.fill: parent
                radius: root.thumbRadius
                color: "#FFFFFF"
                visible: false
                layer.enabled: thumbFrame.useGpuMask
                layer.smooth: true
            }

            Image {
                id: thumbImg
                anchors.fill: parent
                source: root.previewUrl
                sourceSize: Qt.size(root.thumbW * 2, root.thumbH * 2)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true
                smooth: true
                layer.enabled: thumbFrame.useGpuMask
                layer.smooth: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: thumbMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 0.5
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: root.thumbRadius
                color: "transparent"
                border.width: 1
                border.color: root.pal.borderSubtle
            }

            MouseArea {
                id: thumbDragMouse
                objectName: "screenshotDragArea"
                anchors.fill: parent
                preventStealing: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Open or drag screenshot")
                property real pressX: 0
                property real pressY: 0
                property bool dragLaunched: false
                onPressed: function(mouse) {
                    pressX = mouse.x;
                    pressY = mouse.y;
                    dragLaunched = false;
                }
                onPositionChanged: function(mouse) {
                    if (!pressed || dragLaunched || !root.wantVisible) return;
                    const dx = mouse.x - pressX;
                    const dy = mouse.y - pressY;
                    if ((dx * dx + dy * dy) >= 64) { // 8 px drag threshold
                        dragLaunched = true;
                        // ShellBridge queues QDrag::exec() out of this signal handler.
                        if (typeof bridge !== "undefined" && typeof bridge.startScreenshotDrag === "function") {
                            bridge.startScreenshotDrag();
                        }
                    }
                }
                onCanceled: {
                    dragLaunched = false;
                }
                onClicked: {
                    if (!dragLaunched && typeof bridge !== "undefined" && typeof bridge.openScreenshot === "function") {
                        bridge.openScreenshot();
                    }
                }
            }

            // Status chip
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: 10
                height: 20
                width: statusLbl.implicitWidth + 14
                radius: 10
                color: root.copied ? root.acc.primary : Qt.rgba(0, 0, 0, 0.62)

                Text {
                    id: statusLbl
                    anchors.centerIn: parent
                    text: root.copied ? qsTr("Copied") : qsTr("Saved")
                    textFormat: Text.PlainText
                    color: root.copied ? "#FFFFFF" : "#F4F2ED"
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }
            }

            // Dismiss 'X' button
            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 10
                width: 22
                height: 22
                radius: 11
                color: dismissMouse.containsMouse ? Qt.rgba(0, 0, 0, 0.78) : Qt.rgba(0, 0, 0, 0.50)

                Text {
                    anchors.centerIn: parent
                    text: "✕"
                    color: "#FFFFFF"
                    font.pixelSize: 10
                    font.bold: true
                }

                MouseArea {
                    id: dismissMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Dismiss screenshot preview")
                    onClicked: {
                        if (typeof bridge !== "undefined" && typeof bridge.dismissScreenshotPreview === "function") {
                            bridge.dismissScreenshotPreview();
                        }
                    }
                }
            }
        }

        // Bottom quick-action bar
        Row {
            id: actionRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: root.thumbPad
            anchors.rightMargin: root.thumbPad
            anchors.bottomMargin: 12
            height: 30
            spacing: 6

            readonly property real btnW: (width - spacing * 3) / 4

            component ActionPill: Rectangle {
                id: pill
                required property string label
                property bool destructive: false
                signal triggered()

                width: actionRow.btnW
                height: 30
                radius: 10
                color: pillMouse.pressed
                    ? root.pal.pressedFill
                    : (pillMouse.containsMouse
                       ? (pill.destructive ? Qt.rgba(0.92, 0.28, 0.28, 0.22) : root.pal.hoverFill)
                       : (root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)))
                border.width: 1
                border.color: pillMouse.containsMouse
                    ? (pill.destructive ? Qt.rgba(0.92, 0.28, 0.28, 0.55) : root.pal.borderSubtle)
                    : root.pal.borderHairline

                Text {
                    anchors.centerIn: parent
                    text: pill.label
                    textFormat: Text.PlainText
                    color: pill.destructive && pillMouse.containsMouse
                        ? (root.isDark ? "#FF8A8A" : "#C62828")
                        : root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: pillMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: pill.label
                    onClicked: pill.triggered()
                }
            }

            ActionPill {
                label: qsTr("Open", "action: open screenshot")
                onTriggered: {
                    if (typeof bridge !== "undefined" && typeof bridge.openScreenshot === "function") {
                        bridge.openScreenshot();
                    }
                }
            }

            ActionPill {
                label: qsTr("Files")
                onTriggered: {
                    if (typeof bridge !== "undefined" && typeof bridge.showScreenshotInFiles === "function") {
                        bridge.showScreenshotInFiles();
                    }
                }
            }

            ActionPill {
                label: qsTr("Copy")
                onTriggered: {
                    if (typeof bridge !== "undefined" && typeof bridge.copyScreenshot === "function") {
                        bridge.copyScreenshot();
                    }
                }
            }

            ActionPill {
                label: qsTr("Delete")
                destructive: true
                onTriggered: {
                    if (typeof bridge !== "undefined" && typeof bridge.deleteScreenshot === "function") {
                        bridge.deleteScreenshot();
                    }
                }
            }
        }
    }
}
